#include "output_panel_widget.h"

#include "scroll_fade_overlay.h"
#include "svg_preview_canvas.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QLabel>
#include <QMap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace qucsse::app {

OutputPanelWidget::OutputPanelWidget(QWidget *parent) : QWidget(parent) {
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(4);

    const QFont monoFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);

    m_statusBanner = new QLabel(tr("NGSpice — Ready. Press F5 to run simulation."), this);
    m_statusBanner->setWordWrap(true);
    m_statusBanner->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
    m_statusBanner->setMinimumWidth(0);
    m_statusBanner->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(m_statusBanner);

    m_stack = new QStackedWidget(this);
    layout->addWidget(m_stack, 1);

    // =========================================================================
    // Page 0: SPICE CLI Output (NGSpice, Xyce, SpiceOpus)
    // =========================================================================
    m_spiceTabs = new QTabWidget(m_stack);

    m_spiceLogView = new QPlainTextEdit(m_spiceTabs);
    m_spiceLogView->setReadOnly(true);
    m_spiceLogView->setFont(monoFont);
    ScrollFadeOverlay::attach(m_spiceLogView);
    m_spiceTabs->addTab(m_spiceLogView, tr("Simulation Log"));

    m_spiceVectorsTree = new QTreeWidget(m_spiceTabs);
    m_spiceVectorsTree->setHeaderLabels(
        {tr("Plot / Vector"), tr("Type"), tr("Points"), tr("Min |val|"), tr("Max |val|")});
    m_spiceVectorsTree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    ScrollFadeOverlay::attach(m_spiceVectorsTree);
    m_spiceTabs->addTab(m_spiceVectorsTree, tr("Parsed Vectors (.raw)"));

    m_stack->addWidget(m_spiceTabs);

    // =========================================================================
    // Page 1: Lcapy Symbolic Output (Results + Python Variables)
    // =========================================================================
    m_lcapyTabs = new QTabWidget(m_stack);

    auto *resTab = new QWidget(m_lcapyTabs);
    auto *resLayout = new QVBoxLayout(resTab);
    resLayout->setContentsMargins(4, 4, 4, 4);
    resLayout->setSpacing(4);

    auto *splitter = new QSplitter(Qt::Vertical, resTab);
    m_lcapySvgScroll = new QScrollArea(splitter);
    m_lcapySvgScroll->setWidgetResizable(false);
    m_lcapySvgScroll->setAlignment(Qt::AlignCenter);
    m_lcapySvgView = new SvgPreviewCanvas(m_lcapySvgScroll);
    m_lcapySvgView->setPlaceholder(
        tr("Place a Lcapy box on the schematic and press F5 to compute symbolic results."));
    m_lcapySvgScroll->setWidget(m_lcapySvgView);
    ScrollFadeOverlay::attach(m_lcapySvgScroll);

    m_lcapyOutputView = new QPlainTextEdit(splitter);
    m_lcapyOutputView->setReadOnly(true);
    m_lcapyOutputView->setFont(monoFont);
    m_lcapyOutputView->setPlaceholderText(
        tr("Symbolic equations, LaTeX, stdout, and errors will appear here after pressing F5..."));
    ScrollFadeOverlay::attach(m_lcapyOutputView);

    splitter->addWidget(m_lcapySvgScroll);
    splitter->addWidget(m_lcapyOutputView);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 1);
    resLayout->addWidget(splitter, 1);

    auto *actionRow = new QHBoxLayout();
    auto *copyTextBtn = new QPushButton(tr("Copy Result"), resTab);
    connect(copyTextBtn, &QPushButton::clicked, this, [this]() {
        if (!m_lastLcapyText.isEmpty()) {
            QApplication::clipboard()->setText(m_lastLcapyText);
            emit statusMessageRequested(tr("Copied symbolic result to clipboard."));
        }
    });
    auto *copyLatexBtn = new QPushButton(tr("Copy LaTeX"), resTab);
    connect(copyLatexBtn, &QPushButton::clicked, this, [this]() {
        if (!m_lastLcapyLatex.isEmpty()) {
            QApplication::clipboard()->setText(m_lastLcapyLatex);
            emit statusMessageRequested(tr("Copied LaTeX equation to clipboard."));
        }
    });
    m_embedSymbolicBtn = new QPushButton(tr("Embed on Schematic"), resTab);
    m_embedSymbolicBtn->setEnabled(false);
    m_embedSymbolicBtn->setToolTip(
        tr("Place the latest Lcapy result as a rendered card on the schematic."));
    connect(m_embedSymbolicBtn, &QPushButton::clicked, this, [this]() {
        if (m_lastLcapyText.isEmpty()) {
            return;
        }
        core::SymbolicCardInstance card;
        card.id = core::SchematicDocument::generateId(QStringLiteral("sym"));
        card.title = m_lastLcapyTitle.isEmpty() ? tr("Lcapy Result") : m_lastLcapyTitle;
        card.analysisType = QStringLiteral("script");
        card.summaryText = m_lastLcapyText;
        card.latex = m_lastLcapyLatex;
        card.cachedSvg = m_lastLcapySvg;
        emit embedSymbolicCardRequested(card);
    });

    actionRow->addWidget(copyTextBtn);
    actionRow->addWidget(copyLatexBtn);
    actionRow->addStretch(1);
    actionRow->addWidget(m_embedSymbolicBtn);
    resLayout->addLayout(actionRow);

    m_lcapyTabs->addTab(resTab, tr("Symbolic Results"));

    // Tab 2: Circuit Diagrams (draw() / s_model() / thevenin() / norton() / kill())
    auto *diagTab = new QWidget(m_lcapyTabs);
    auto *diagLayout = new QVBoxLayout(diagTab);
    diagLayout->setContentsMargins(4, 4, 4, 4);
    diagLayout->setSpacing(4);

    auto *diagTop = new QHBoxLayout();
    diagTop->addWidget(new QLabel(tr("Diagram:"), diagTab));
    m_diagramCombo = new QComboBox(diagTab);
    m_diagramCombo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    connect(m_diagramCombo, qOverload<int>(&QComboBox::currentIndexChanged), this,
            &OutputPanelWidget::showSelectedDiagram);
    diagTop->addWidget(m_diagramCombo, 1);

    m_copyDiagramLatexBtn = new QPushButton(tr("Copy LaTeX"), diagTab);
    m_copyDiagramLatexBtn->setEnabled(false);
    connect(m_copyDiagramLatexBtn, &QPushButton::clicked, this, [this]() {
        const int idx = m_diagramCombo->currentIndex();
        if (idx >= 0 && idx < m_diagrams.size() && !m_diagrams.at(idx).latex.isEmpty()) {
            QApplication::clipboard()->setText(m_diagrams.at(idx).latex);
            emit statusMessageRequested(tr("Copied diagram CircuiTikZ LaTeX to clipboard."));
        }
    });

    m_exportDiagramTexBtn = new QPushButton(tr("Export .tex..."), diagTab);
    m_exportDiagramTexBtn->setEnabled(false);
    connect(m_exportDiagramTexBtn, &QPushButton::clicked, this,
            &OutputPanelWidget::exportCurrentDiagramTex);

    m_embedDiagramBtn = new QPushButton(tr("Embed on Schematic"), diagTab);
    m_embedDiagramBtn->setEnabled(false);
    m_embedDiagramBtn->setToolTip(
        tr("Embed this rendered Lcapy circuit diagram directly onto the schematic canvas."));
    connect(m_embedDiagramBtn, &QPushButton::clicked, this, [this]() {
        const int idx = m_diagramCombo->currentIndex();
        if (idx < 0 || idx >= m_diagrams.size()) {
            return;
        }
        const auto &d = m_diagrams.at(idx);
        if (d.svg.isEmpty() && d.latex.isEmpty()) {
            return;
        }
        core::SymbolicCardInstance card;
        card.id = core::SchematicDocument::generateId(QStringLiteral("sym"));
        card.title = d.title.isEmpty() ? tr("Lcapy Diagram") : d.title;
        card.analysisType = QStringLiteral("diagram");
        card.summaryText = d.title;
        card.latex = d.latex;
        card.cachedSvg = d.svg;
        emit embedSymbolicCardRequested(card);
    });

    diagTop->addWidget(m_copyDiagramLatexBtn);
    diagTop->addWidget(m_exportDiagramTexBtn);
    diagTop->addWidget(m_embedDiagramBtn);
    diagLayout->addLayout(diagTop);

    m_diagramSvgScroll = new QScrollArea(diagTab);
    m_diagramSvgScroll->setWidgetResizable(false);
    m_diagramSvgScroll->setAlignment(Qt::AlignCenter);
    m_diagramSvgView = new SvgPreviewCanvas(m_diagramSvgScroll);
    m_diagramSvgView->setFitToWidth(true);
    m_diagramSvgView->setPlaceholder(
        tr("Call draw(cct_sym.s_model()) or cct_sym.s_model().draw() in a Lcapy box and press F5."));
    m_diagramSvgScroll->setWidget(m_diagramSvgView);
    m_diagramSvgScroll->viewport()->installEventFilter(this);
    ScrollFadeOverlay::attach(m_diagramSvgScroll);
    diagLayout->addWidget(m_diagramSvgScroll, 1);

    m_lcapyTabs->addTab(diagTab, tr("Diagrams"));

    m_lcapyVarsTree = new QTreeWidget(m_lcapyTabs);
    m_lcapyVarsTree->setHeaderLabels({tr("Variable"), tr("Type"), tr("Value / Usage")});
    m_lcapyVarsTree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_lcapyVarsTree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_lcapyVarsTree->header()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_lcapyVarsTree->setToolTip(tr("Double-click a variable name to copy it to the clipboard."));
    ScrollFadeOverlay::attach(m_lcapyVarsTree);
    connect(m_lcapyVarsTree, &QTreeWidget::itemDoubleClicked, this,
            [this](QTreeWidgetItem *item, int) {
                if (item && item->parent()) {
                    const QString name = item->text(0);
                    QApplication::clipboard()->setText(name);
                    emit statusMessageRequested(
                        tr("Copied Python variable '%1' to clipboard.").arg(name));
                }
            });
    m_lcapyTabs->addTab(m_lcapyVarsTree, tr("Python Variables"));

    m_stack->addWidget(m_lcapyTabs);
    populateDefaultLcapyVariables();
}

void OutputPanelWidget::setActiveEngine(const QString &engineId, const QString &engineDisplayName) {
    m_activeEngineId = engineId.trimmed().toLower();
    m_activeEngineName = engineDisplayName;

    const bool isLcapy = (m_activeEngineId == QStringLiteral("lcapy"));
    m_stack->setCurrentIndex(isLcapy ? 1 : 0);

    if (isLcapy) {
        m_statusBanner->setText(
            tr("%1 — Place a Lcapy box on the schematic and press F5 to evaluate.")
                .arg(m_activeEngineName));
    } else {
        m_statusBanner->setText(
            tr("%1 — Ready. Press F5 to run simulation.").arg(m_activeEngineName));
    }
}

void OutputPanelWidget::setScrollBarsVisible(bool visible) {
    const Qt::ScrollBarPolicy pol = visible ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff;
    for (QAbstractScrollArea *area :
         QList<QAbstractScrollArea *>{m_spiceLogView, m_spiceVectorsTree, m_lcapySvgScroll,
                                      m_lcapyOutputView, m_diagramSvgScroll, m_lcapyVarsTree}) {
        if (area) {
            area->setHorizontalScrollBarPolicy(pol);
            area->setVerticalScrollBarPolicy(pol);
        }
    }
}

void OutputPanelWidget::resetForNewSpiceRun(const QString &engineDisplayName) {
    m_stack->setCurrentIndex(0);
    m_statusBanner->setText(tr("Running %1...").arg(engineDisplayName));
    m_spiceLogView->clear();
    m_spiceVectorsTree->clear();
    m_spiceTabs->setCurrentWidget(m_spiceLogView);
}

void OutputPanelWidget::appendSpiceLog(const QString &chunk) {
    m_spiceLogView->appendPlainText(chunk.trimmed());
}

void OutputPanelWidget::showSpiceResult(const simulation::SimulationRunResult &result) {
    m_spiceVectorsTree->clear();

    if (!result.success) {
        m_statusBanner->setText(tr("Simulation failed: %1").arg(result.errorMessage));
        return;
    }

    if (result.dataset.isEmpty()) {
        m_statusBanner->setText(result.errorMessage.isEmpty()
                                    ? tr("%1 completed (no plots produced).").arg(m_activeEngineName)
                                    : result.errorMessage);
        return;
    }

    int totalVectors = 0;
    for (const auto &plot : result.dataset.plots) {
        auto *plotItem = new QTreeWidgetItem(
            m_spiceVectorsTree,
            {plot.plotName.isEmpty() ? plot.title : plot.plotName,
             plot.isComplex ? tr("complex") : tr("real"),
             plot.vectors.isEmpty() ? QStringLiteral("0")
                                    : QString::number(plot.vectors.first().pointCount()),
             QString(), QString()});
        QFont f = plotItem->font(0);
        f.setBold(true);
        plotItem->setFont(0, f);

        for (const auto &vec : plot.vectors) {
            ++totalVectors;
            new QTreeWidgetItem(plotItem, {vec.name, vec.type, QString::number(vec.pointCount()),
                                           QString::number(vec.minMagnitude(), 'g', 5),
                                           QString::number(vec.maxMagnitude(), 'g', 5)});
        }
        plotItem->setExpanded(true);
    }

    const QString shortFile = QFileInfo(result.rawFilePath).fileName();
    m_statusBanner->setText(tr("%1 succeeded — %2 plot(s), %3 vector(s) loaded from %4")
                                .arg(m_activeEngineName)
                                .arg(result.dataset.plots.size())
                                .arg(totalVectors)
                                .arg(shortFile));
    m_spiceTabs->setCurrentWidget(m_spiceVectorsTree);
}

void OutputPanelWidget::resetForNewLcapyRun() {
    m_stack->setCurrentIndex(1);
    m_statusBanner->setText(tr("Running Lcapy symbolic script..."));
    m_lcapyOutputView->setPlainText(tr("Evaluating Lcapy script..."));
    m_embedSymbolicBtn->setEnabled(false);
    m_diagrams.clear();
    m_diagramCombo->clear();
    m_copyDiagramLatexBtn->setEnabled(false);
    m_exportDiagramTexBtn->setEnabled(false);
    m_embedDiagramBtn->setEnabled(false);
}

bool OutputPanelWidget::eventFilter(QObject *watched, QEvent *event) {
    if (m_diagramSvgScroll && watched == m_diagramSvgScroll->viewport() &&
        (event->type() == QEvent::Resize || event->type() == QEvent::Show)) {
        if (m_diagramSvgView) {
            m_diagramSvgView->setTargetViewportWidth(m_diagramSvgScroll->viewport()->width());
        }
    }
    return QWidget::eventFilter(watched, event);
}

void OutputPanelWidget::showSelectedDiagram(int index) {
    if (index < 0 || index >= m_diagrams.size()) {
        m_diagramSvgView->setPlaceholder(
            tr("Call draw(cct_sym.s_model()) or cct_sym.s_model().draw() in a Lcapy box and press F5."));
        m_copyDiagramLatexBtn->setEnabled(false);
        m_exportDiagramTexBtn->setEnabled(false);
        m_embedDiagramBtn->setEnabled(false);
        return;
    }
    const auto &d = m_diagrams.at(index);
    m_copyDiagramLatexBtn->setEnabled(!d.latex.isEmpty());
    m_exportDiagramTexBtn->setEnabled(!d.latex.isEmpty());
    m_embedDiagramBtn->setEnabled(d.ok && (!d.svg.isEmpty() || !d.latex.isEmpty()));
    if (d.ok && !d.svg.isEmpty()) {
        m_diagramSvgView->setTargetViewportWidth(m_diagramSvgScroll->viewport()->width());
        m_diagramSvgView->setSvgData(d.svg.toUtf8(), 1.15);
    } else {
        m_diagramSvgView->setPlaceholder(
            d.error.isEmpty() ? tr("Diagram did not produce an SVG.") : d.error);
    }
}

void OutputPanelWidget::exportCurrentDiagramTex() {
    const int idx = m_diagramCombo->currentIndex();
    if (idx < 0 || idx >= m_diagrams.size() || m_diagrams.at(idx).latex.isEmpty()) {
        return;
    }
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Export Diagram CircuiTikZ"), QDir::current().filePath(QStringLiteral("diagram.tex")),
        tr("LaTeX Files (*.tex);;All Files (*)"));
    if (path.isEmpty()) {
        return;
    }
    QFile file(path);
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        file.write(m_diagrams.at(idx).latex.toUtf8());
        emit statusMessageRequested(tr("Exported diagram LaTeX to %1").arg(path));
    }
}

void OutputPanelWidget::showLcapyResult(const QJsonObject &result,
                                        const QString &bridgeError,
                                        const QString &docTitle) {
    m_stack->setCurrentIndex(1);
    m_lastLcapyTitle = docTitle;
    m_lastLcapyText.clear();
    m_lastLcapyLatex.clear();
    m_lastLcapySvg.clear();
    m_embedSymbolicBtn->setEnabled(false);

    if (!bridgeError.isEmpty()) {
        m_statusBanner->setText(tr("Lcapy bridge error: %1").arg(bridgeError));
        m_lcapyOutputView->setPlainText(bridgeError);
        m_lcapySvgView->setPlaceholder(bridgeError);
        return;
    }

    // Populate Python Variables tab regardless of partial errors
    const QJsonArray vars = result.value(QStringLiteral("variables")).toArray();
    if (!vars.isEmpty()) {
        m_lcapyVarsTree->clear();
        QMap<QString, QTreeWidgetItem *> groups;
        for (const QJsonValue &v : vars) {
            const QJsonObject vo = v.toObject();
            const QString grpName = vo.value(QStringLiteral("group")).toString(QStringLiteral("Other"));
            QTreeWidgetItem *grpItem = groups.value(grpName, nullptr);
            if (!grpItem) {
                grpItem = new QTreeWidgetItem(m_lcapyVarsTree, {grpName, QString(), QString()});
                grpItem->setFlags(Qt::ItemIsEnabled);
                QFont f = grpItem->font(0);
                f.setBold(true);
                grpItem->setFont(0, f);
                groups.insert(grpName, grpItem);
            }
            new QTreeWidgetItem(grpItem, {vo.value(QStringLiteral("name")).toString(),
                                          vo.value(QStringLiteral("type")).toString(),
                                          vo.value(QStringLiteral("preview")).toString()});
            grpItem->setExpanded(true);
        }
    }

    const bool ok = result.value(QStringLiteral("ok")).toBool(false);
    const QString err = result.value(QStringLiteral("error")).toString().trimmed();
    const QString stdoutTxt = result.value(QStringLiteral("stdout")).toString().trimmed();
    const QString stderrTxt = result.value(QStringLiteral("stderr")).toString().trimmed();

    m_lastLcapyText = result.value(QStringLiteral("summary_text")).toString().trimmed();
    m_lastLcapyLatex = result.value(QStringLiteral("latex")).toString().trimmed();
    m_lastLcapySvg = result.value(QStringLiteral("svg")).toString();

    QStringList blocks;
    if (!m_lastLcapyText.isEmpty()) {
        blocks << m_lastLcapyText;
    }
    if (!stdoutTxt.isEmpty()) {
        blocks << tr("--- stdout ---\n%1").arg(stdoutTxt);
    }
    if (!m_lastLcapyLatex.isEmpty()) {
        blocks << tr("% LaTeX:\n%1").arg(m_lastLcapyLatex);
    }
    if (!stderrTxt.isEmpty()) {
        blocks << tr("--- stderr ---\n%1").arg(stderrTxt);
    }
    if (!err.isEmpty()) {
        blocks << tr("--- Error ---\n%1").arg(err);
    }
    if (blocks.isEmpty()) {
        blocks << tr("Lcapy script finished with no displayed output.\n"
                     "Use show('Z(s)', expr), eval_at('Z', expr, omega=4), or print(...) in a Lcapy box.");
    }
    m_lcapyOutputView->setPlainText(blocks.join(QStringLiteral("\n\n")));

    if (!m_lastLcapySvg.isEmpty()) {
        m_lcapySvgView->setSvgData(m_lastLcapySvg.toUtf8(), 1.3);
    } else if (!ok) {
        m_lcapySvgView->setPlaceholder(tr("Lcapy execution failed — see output log below."));
    } else {
        const QString svgErr = result.value(QStringLiteral("svg_error")).toString();
        m_lcapySvgView->setPlaceholder(
            svgErr.isEmpty() ? tr("No LaTeX expressions recorded (call show(...) in a Lcapy box).")
                             : svgErr);
    }

    // Populate Diagrams tab from draw() calls
    m_diagrams.clear();
    m_diagramCombo->blockSignals(true);
    m_diagramCombo->clear();
    const QJsonArray diags = result.value(QStringLiteral("diagrams")).toArray();
    for (const QJsonValue &dv : diags) {
        const QJsonObject dobj = dv.toObject();
        LcapyDiagramEntry entry;
        entry.title = dobj.value(QStringLiteral("title")).toString(tr("Diagram"));
        entry.latex = dobj.value(QStringLiteral("latex")).toString();
        entry.svg = dobj.value(QStringLiteral("svg")).toString();
        entry.error = dobj.value(QStringLiteral("error")).toString();
        entry.ok = dobj.value(QStringLiteral("ok")).toBool(false);
        m_diagrams.push_back(entry);
        m_diagramCombo->addItem(entry.title);
    }
    m_diagramCombo->blockSignals(false);
    if (!m_diagrams.isEmpty()) {
        m_diagramCombo->setCurrentIndex(0);
        showSelectedDiagram(0);
    } else {
        showSelectedDiagram(-1);
    }

    const int exprCount = result.value(QStringLiteral("expressions")).toArray().size();
    if (ok) {
        m_statusBanner->setText(tr("Lcapy succeeded — %1 expression(s), %2 diagram(s), %3 variable(s).")
                                    .arg(exprCount)
                                    .arg(m_diagrams.size())
                                    .arg(vars.size()));
        m_embedSymbolicBtn->setEnabled(!m_lastLcapyText.isEmpty());
        if (exprCount == 0 && !m_diagrams.isEmpty()) {
            m_lcapyTabs->setCurrentIndex(1); // Focus Diagrams tab automatically
        }
    } else {
        m_statusBanner->setText(tr("Lcapy failed — check error details below."));
    }
}

void OutputPanelWidget::populateDefaultLcapyVariables() {
    m_lcapyVarsTree->clear();
    auto addGroup = [this](const QString &title,
                           const QList<std::tuple<QString, QString, QString>> &rows) {
        auto *grp = new QTreeWidgetItem(m_lcapyVarsTree, {title, QString(), QString()});
        grp->setFlags(Qt::ItemIsEnabled);
        QFont f = grp->font(0);
        f.setBold(true);
        grp->setFont(0, f);
        for (const auto &[name, type, desc] : rows) {
            new QTreeWidgetItem(grp, {name, type, desc});
        }
        grp->setExpanded(true);
    };

    addGroup(tr("Circuit"), {
                                {QStringLiteral("cct"), QStringLiteral("Circuit"),
                                 tr("Circuit with exact component values & fractions")},
                                {QStringLiteral("cct_sym"), QStringLiteral("Circuit"),
                                 tr("Purely symbolic circuit (R1, C1, L1...)")},
                                {QStringLiteral("NETLIST"), QStringLiteral("str"),
                                 tr("Generated Lcapy netlist (numeric / exact)")},
                                {QStringLiteral("NETLIST_SYM"), QStringLiteral("str"),
                                 tr("Generated Lcapy netlist (symbolic)")},
                            });
    addGroup(tr("Built-in"), {
                                 {QStringLiteral("s, j, omega, t, f, pi"), QStringLiteral("Symbol"),
                                  tr("Standard Lcapy / SymPy domain variables")},
                                 {QStringLiteral("show"), QStringLiteral("helper"),
                                  tr("show(label, expr) -> record expression in Output")},
                                 {QStringLiteral("draw"), QStringLiteral("helper"),
                                  tr("draw(obj) / obj.draw() -> render s_model/thevenin/norton in Diagrams")},
                                 {QStringLiteral("cct_z"), QStringLiteral("helper"),
                                  tr("cct_z(n1, n2=0, symbolic=False) -> port impedance")},
                                 {QStringLiteral("eval_at"), QStringLiteral("helper"),
                                  tr("eval_at(label, expr, omega=...|f=..., unit='Z'|'H'|'V')")},
                                 {QStringLiteral("show_nodal"), QStringLiteral("helper"),
                                  tr("show_nodal(circuit=cct) -> display all nodal equations")},
                             });
}

} // namespace qucsse::app
