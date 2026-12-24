#include "circuitikz_export_dialog.h"

#include "scroll_fade_overlay.h"
#include "svg_preview_canvas.h"

#include "qucsse/core/schematic_serializer.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QVBoxLayout>

namespace qucsse::app {

CircuitikzExportDialog::CircuitikzExportDialog(integrations::PythonBridge *bridge,
                                               const core::SchematicDocument &doc,
                                               const QStringList &symbolSearchPaths,
                                               bool showScrollBars,
                                               QWidget *parent)
    : QDialog(parent),
      m_bridge(bridge),
      m_schematicJson(core::SchematicSerializer::toJsonObject(doc)),
      m_symbolPaths(symbolSearchPaths) {
    setWindowTitle(tr("Export LaTeX / CircuiTikZ — %1").arg(doc.title()));
    resize(920, 560);

    const Qt::ScrollBarPolicy sbPol =
        showScrollBars ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff;

    auto *root = new QVBoxLayout(this);
    root->setSpacing(8);

    auto *bar = new QHBoxLayout();
    m_standaloneCheck = new QCheckBox(tr("Standalone .tex"), this);
    m_standaloneCheck->setChecked(false);
    connect(m_standaloneCheck, &QCheckBox::toggled, this, &CircuitikzExportDialog::requestExport);

    m_symbolicLabelsCheck = new QCheckBox(tr("Symbolic labels only (R1, C1)"), this);
    m_symbolicLabelsCheck->setChecked(false);
    connect(m_symbolicLabelsCheck, &QCheckBox::toggled, this,
            &CircuitikzExportDialog::requestExport);

    auto *renderBtn = new QPushButton(tr("Render SVG Preview"), this);
    connect(renderBtn, &QPushButton::clicked, this, &CircuitikzExportDialog::renderSvgPreview);

    auto *copyBtn = new QPushButton(tr("Copy LaTeX"), this);
    connect(copyBtn, &QPushButton::clicked, this, [this]() {
        QApplication::clipboard()->setText(m_latexEdit->toPlainText());
        m_statusLabel->setText(tr("Copied CircuiTikZ LaTeX to clipboard."));
    });

    auto *openEdBtn = new QPushButton(tr("Open in Editor"), this);
    connect(openEdBtn, &QPushButton::clicked, this, [this]() {
        emit openTextInEditorRequested(m_latexEdit->toPlainText(), QStringLiteral("LaTeX"));
        accept();
    });

    auto *saveBtn = new QPushButton(tr("Export .tex..."), this);
    connect(saveBtn, &QPushButton::clicked, this, &CircuitikzExportDialog::exportToFile);

    bar->addWidget(m_standaloneCheck);
    bar->addWidget(m_symbolicLabelsCheck);
    bar->addStretch(1);
    bar->addWidget(renderBtn);
    bar->addWidget(copyBtn);
    bar->addWidget(openEdBtn);
    bar->addWidget(saveBtn);
    root->addLayout(bar);

    auto *splitter = new QSplitter(Qt::Horizontal, this);

    m_latexEdit = new QPlainTextEdit(splitter);
    m_latexEdit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_latexEdit->setHorizontalScrollBarPolicy(sbPol);
    m_latexEdit->setVerticalScrollBarPolicy(sbPol);
    ScrollFadeOverlay::attach(m_latexEdit);

    m_svgScroll = new QScrollArea(splitter);
    m_svgScroll->setWidgetResizable(false);
    m_svgScroll->setAlignment(Qt::AlignCenter);
    m_svgScroll->setHorizontalScrollBarPolicy(sbPol);
    m_svgScroll->setVerticalScrollBarPolicy(sbPol);
    m_svgView = new SvgPreviewCanvas(m_svgScroll);
    m_svgView->setFitToWidth(true);
    m_svgView->setPlaceholder(tr("Generating CircuiTikZ LaTeX..."));
    m_svgScroll->setWidget(m_svgView);
    m_svgScroll->viewport()->installEventFilter(this);
    ScrollFadeOverlay::attach(m_svgScroll);

    splitter->addWidget(m_latexEdit);
    splitter->addWidget(m_svgScroll);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 1);
    root->addWidget(splitter, 1);

    m_statusLabel = new QLabel(tr("Generating CircuiTikZ LaTeX..."), this);
    m_statusLabel->setWordWrap(true);
    m_statusLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    root->addWidget(m_statusLabel);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);

    if (m_bridge) {
        connect(m_bridge, &integrations::PythonBridge::responseReceived, this,
                &CircuitikzExportDialog::onBridgeResponse);
        requestExport();
    } else {
        m_statusLabel->setText(tr("Python bridge is not available."));
    }
}

bool CircuitikzExportDialog::eventFilter(QObject *watched, QEvent *event) {
    if (m_svgScroll && watched == m_svgScroll->viewport() &&
        (event->type() == QEvent::Resize || event->type() == QEvent::Show)) {
        if (m_svgView) {
            m_svgView->setTargetViewportWidth(m_svgScroll->viewport()->width());
        }
    }
    return QDialog::eventFilter(watched, event);
}

void CircuitikzExportDialog::requestExport() {
    if (!m_bridge) {
        return;
    }
    QJsonObject params;
    params.insert(QStringLiteral("schematic"), m_schematicJson);
    QJsonArray symPaths;
    for (const QString &p : m_symbolPaths) {
        symPaths.append(p);
    }
    params.insert(QStringLiteral("symbol_paths"), symPaths);
    params.insert(QStringLiteral("standalone"), m_standaloneCheck->isChecked());
    params.insert(QStringLiteral("symbolic"), m_symbolicLabelsCheck->isChecked());

    m_statusLabel->setText(tr("Generating CircuiTikZ code..."));
    m_pendingExportId = m_bridge->sendRequest(QStringLiteral("export_circuitikz"), params);
}

void CircuitikzExportDialog::renderSvgPreview() {
    if (!m_bridge) {
        return;
    }
    const QString tex = m_latexEdit->toPlainText().trimmed();
    if (tex.isEmpty()) {
        return;
    }
    m_statusLabel->setText(tr("Compiling CircuiTikZ SVG via latex + dvisvgm..."));
    QJsonObject params;
    params.insert(QStringLiteral("tex"), tex);
    params.insert(QStringLiteral("is_math"), false);
    params.insert(QStringLiteral("fg_hex"), palette().color(QPalette::Text).name(QColor::HexRgb));
    m_pendingSvgId = m_bridge->sendRequest(QStringLiteral("render_svg"), params);
}

void CircuitikzExportDialog::onBridgeResponse(quint64 requestId,
                                              const QJsonObject &result,
                                              const QString &error) {
    if (requestId == m_pendingExportId) {
        m_pendingExportId = 0;
        if (!error.isEmpty()) {
            m_statusLabel->setText(tr("Export error: %1").arg(error));
            return;
        }
        m_latexEdit->setPlainText(result.value(QStringLiteral("latex")).toString());
        m_statusLabel->setText(tr("CircuiTikZ generated. Rendering preview..."));
        renderSvgPreview();
        return;
    }

    if (requestId == m_pendingSvgId) {
        m_pendingSvgId = 0;
        if (!error.isEmpty()) {
            m_statusLabel->setText(tr("Render error: %1").arg(error));
            m_svgView->setPlaceholder(error);
            return;
        }
        if (result.value(QStringLiteral("ok")).toBool(false)) {
            m_svgView->setTargetViewportWidth(m_svgScroll->viewport()->width());
            m_svgView->setSvgData(result.value(QStringLiteral("svg")).toString().toUtf8(), 1.15);
            m_statusLabel->setText(tr("CircuiTikZ SVG preview ready."));
        } else {
            const QString err = result.value(QStringLiteral("error")).toString();
            m_statusLabel->setText(err);
            m_svgView->setPlaceholder(err);
        }
    }
}

void CircuitikzExportDialog::exportToFile() {
    const QString suggested = QDir::current().filePath(QStringLiteral("schematic.tex"));
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Export CircuiTikZ LaTeX"), suggested, tr("LaTeX Files (*.tex);;All Files (*)"));
    if (path.isEmpty()) {
        return;
    }
    QFile file(path);
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        file.write(m_latexEdit->toPlainText().toUtf8());
        m_statusLabel->setText(tr("Saved CircuiTikZ LaTeX to %1").arg(path));
    }
}

} // namespace qucsse::app
