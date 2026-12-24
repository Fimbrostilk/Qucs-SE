#include "lcapy_panel_widget.h"

#include "scroll_fade_overlay.h"

#include "qucsse/core/netlist_generator.h"
#include "qucsse/core/schematic_serializer.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSet>
#include <QSplitter>
#include <QTabWidget>
#include <QVBoxLayout>

#include <algorithm>

#ifdef QUCSSE_HAVE_QT_SVG
#include <QSvgRenderer>
#endif

namespace qucsse::app {

class SvgPreviewCanvas : public QWidget {
public:
    explicit SvgPreviewCanvas(QWidget *parent = nullptr) : QWidget(parent) {
        setSizePolicy(QSizePolicy::MinimumExpanding, QSizePolicy::MinimumExpanding);
    }

    void setFitToWidth(bool fit) {
        m_fitToWidth = fit;
        recomputeLayoutSize();
    }

    void setTargetViewportWidth(int viewportWidth) {
        if (viewportWidth <= 0 || viewportWidth == m_targetViewportWidth) {
            return;
        }
        m_targetViewportWidth = viewportWidth;
        recomputeLayoutSize();
    }

    void setSvgData(const QByteArray &svgBytes, double scale = 1.35) {
        m_errorMessage.clear();
        m_baseScale = scale;
#ifdef QUCSSE_HAVE_QT_SVG
        m_valid = !svgBytes.isEmpty() && m_renderer.load(svgBytes);
#else
        Q_UNUSED(svgBytes);
        m_valid = false;
        m_errorMessage = tr("Qt6::Svg was not enabled at build time.");
#endif
        recomputeLayoutSize();
    }

    void setPlaceholder(const QString &message) {
        m_valid = false;
        m_errorMessage = message;
        recomputeLayoutSize();
    }

    bool hasSvg() const { return m_valid; }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.fillRect(rect(), palette().base());

#ifdef QUCSSE_HAVE_QT_SVG
        if (m_valid && m_renderer.isValid()) {
            const QSizeF defSize = m_renderer.defaultSize();
            const QSizeF targetSize = defSize * m_effectiveScale;
            const QPointF topLeft((width() - targetSize.width()) * 0.5,
                                  (height() - targetSize.height()) * 0.5);
            m_renderer.render(&p, QRectF(topLeft, targetSize));
            return;
        }
#endif
        p.setPen(palette().color(QPalette::PlaceholderText));
        p.drawText(rect().adjusted(10, 8, -10, -8), Qt::AlignCenter | Qt::TextWordWrap,
                   m_errorMessage.isEmpty() ? tr("No SVG preview rendered yet.") : m_errorMessage);
    }

private:
    void recomputeLayoutSize() {
        const int pad = 20;
#ifdef QUCSSE_HAVE_QT_SVG
        if (m_valid && m_renderer.isValid()) {
            const QSizeF defSize = m_renderer.defaultSize();
            if (m_fitToWidth && m_targetViewportWidth > 40 && defSize.width() > 1.0) {
                const double availW = static_cast<double>(std::max(80, m_targetViewportWidth - pad));
                m_effectiveScale = std::clamp(availW / defSize.width(), 0.20, 3.5);
                const int w = std::max(m_targetViewportWidth,
                                       static_cast<int>(std::ceil(defSize.width() * m_effectiveScale)) + pad);
                const int h = std::max(72, static_cast<int>(std::ceil(defSize.height() * m_effectiveScale)) + pad);
                setFixedSize(w, h);
            } else {
                m_effectiveScale = m_baseScale;
                const int w = std::max(120, static_cast<int>(std::ceil(defSize.width() * m_effectiveScale)) + pad);
                const int h = std::max(60, static_cast<int>(std::ceil(defSize.height() * m_effectiveScale)) + pad);
                setFixedSize(w, h);
            }
            update();
            return;
        }
#endif
        m_effectiveScale = m_baseScale;
        const int w = (m_fitToWidth && m_targetViewportWidth > 80) ? m_targetViewportWidth : 320;
        setFixedSize(w, 72);
        update();
    }

#ifdef QUCSSE_HAVE_QT_SVG
    QSvgRenderer m_renderer;
#endif
    bool m_valid = false;
    bool m_fitToWidth = false;
    int m_targetViewportWidth = 0;
    double m_baseScale = 1.35;
    double m_effectiveScale = 1.35;
    QString m_errorMessage;
};

namespace {

void setComboPreservingValue(QComboBox *combo, const QStringList &items, const QString &fallback) {
    const QString prev = combo->currentText();
    combo->blockSignals(true);
    combo->clear();
    combo->addItems(items);
    int idx = combo->findText(prev);
    if (idx < 0 && !fallback.isEmpty()) {
        idx = combo->findText(fallback);
    }
    if (idx >= 0) {
        combo->setCurrentIndex(idx);
    } else if (combo->count() > 0) {
        combo->setCurrentIndex(0);
    }
    combo->blockSignals(false);
}

} // namespace

LcapyPanelWidget::LcapyPanelWidget(integrations::PythonBridge *bridge, QWidget *parent)
    : QWidget(parent), m_bridge(bridge) {
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(6, 6, 6, 6);
    root->setSpacing(6);

    const QFont monoFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);

    // Top controls & environment status
    auto *topRow = new QHBoxLayout();
    auto *refreshBtn = new QPushButton(tr("Refresh"), this);
    refreshBtn->setToolTip(tr("Sync active schematic to Lcapy netlist & CircuiTikZ LaTeX"));
    connect(refreshBtn, &QPushButton::clicked, this, &LcapyPanelWidget::refreshExports);

    m_valueModeCombo = new QComboBox(this);
    m_valueModeCombo->addItem(tr("Symbolic (R1, C1)"), true);
    m_valueModeCombo->addItem(tr("Numeric (1k, 100n)"), false);
    connect(m_valueModeCombo, qOverload<int>(&QComboBox::currentIndexChanged), this,
            &LcapyPanelWidget::refreshExports);

    m_envStatusLabel = new QLabel(tr("Checking Python environment..."), this);
    m_envStatusLabel->setWordWrap(true);
    m_envStatusLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);

    auto *cfgBtn = new QPushButton(tr("Python..."), this);
    cfgBtn->setToolTip(tr("Configure Python interpreter / virtualenv in Preferences"));
    connect(cfgBtn, &QPushButton::clicked, this, &LcapyPanelWidget::configurePythonRequested);

    topRow->addWidget(refreshBtn);
    topRow->addWidget(new QLabel(tr("Mode:"), this));
    topRow->addWidget(m_valueModeCombo);
    topRow->addWidget(m_envStatusLabel, 1);
    topRow->addWidget(cfgBtn);
    root->addLayout(topRow);

    m_tabs = new QTabWidget(this);
    root->addWidget(m_tabs, 1);

    // =========================================================================
    // Tab 1: Symbolic Analysis
    // =========================================================================
    auto *symTab = new QWidget(m_tabs);
    auto *symLayout = new QVBoxLayout(symTab);
    symLayout->setContentsMargins(6, 6, 6, 6);
    symLayout->setSpacing(6);

    auto *queryRow1 = new QHBoxLayout();
    m_analysisTypeCombo = new QComboBox(symTab);
    m_analysisTypeCombo->addItem(tr("Impedance Z(s) / Z(jω)"), QStringLiteral("impedance"));
    m_analysisTypeCombo->addItem(tr("Transfer Function H(s)"), QStringLiteral("transfer"));
    m_analysisTypeCombo->addItem(tr("Node Voltage V(s)"), QStringLiteral("node_voltage"));
    m_analysisTypeCombo->addItem(tr("Thevenin Equivalent"), QStringLiteral("thevenin"));
    m_analysisTypeCombo->addItem(tr("Norton Equivalent"), QStringLiteral("norton"));
    m_analysisTypeCombo->addItem(tr("Nodal Equations"), QStringLiteral("nodal_equations"));
    connect(m_analysisTypeCombo, qOverload<int>(&QComboBox::currentIndexChanged), this,
            &LcapyPanelWidget::onAnalysisTypeChanged);

    m_computeBtn = new QPushButton(tr("Compute"), symTab);
    connect(m_computeBtn, &QPushButton::clicked, this, &LcapyPanelWidget::runSymbolicAnalysis);

    m_renderMathSvgCheck = new QCheckBox(tr("Render LaTeX SVG"), symTab);
    m_renderMathSvgCheck->setChecked(true);

    queryRow1->addWidget(new QLabel(tr("Analysis:"), symTab));
    queryRow1->addWidget(m_analysisTypeCombo, 1);
    queryRow1->addWidget(m_renderMathSvgCheck);
    queryRow1->addWidget(m_computeBtn);
    symLayout->addLayout(queryRow1);

    auto *queryRow2 = new QHBoxLayout();
    m_nodePosLabel = new QLabel(tr("Node +:"), symTab);
    m_nodePosCombo = new QComboBox(symTab);
    m_nodePosCombo->setEditable(true);
    m_nodeNegLabel = new QLabel(tr("Node -:"), symTab);
    m_nodeNegCombo = new QComboBox(symTab);
    m_nodeNegCombo->setEditable(true);

    m_inPosLabel = new QLabel(tr("In +:"), symTab);
    m_inPosCombo = new QComboBox(symTab);
    m_inPosCombo->setEditable(true);
    m_inNegLabel = new QLabel(tr("In -:"), symTab);
    m_inNegCombo = new QComboBox(symTab);
    m_inNegCombo->setEditable(true);

    m_removePortSourcesCheck = new QCheckBox(tr("Ignore source across port"), symTab);
    m_removePortSourcesCheck->setChecked(true);
    m_removePortSourcesCheck->setToolTip(
        tr("Automatically ignore an independent voltage/current source directly across the "
           "selected port so Z_in sees the passive network instead of 0 Ω."));

    m_omegaUnitCombo = new QComboBox(symTab);
    m_omegaUnitCombo->addItem(tr("ω (rad/s)"), QStringLiteral("rad/s"));
    m_omegaUnitCombo->addItem(tr("f (Hz)"), QStringLiteral("Hz"));
    m_omegaUnitCombo->setToolTip(tr("Choose angular frequency ω (rad/s) or frequency f (Hz)"));

    m_omegaEdit = new QLineEdit(symTab);
    m_omegaEdit->setPlaceholderText(tr("optional, e.g. 5k"));
    m_omegaEdit->setMaximumWidth(130);
    m_omegaEdit->setClearButtonEnabled(true);
    m_omegaEdit->setToolTip(
        tr("Evaluate the symbolic result numerically at this ω or f using component values "
           "(supports SI suffixes like 5k, 1Meg, or expressions like 2*pi*5k)."));
    connect(m_omegaEdit, &QLineEdit::returnPressed, this, &LcapyPanelWidget::runSymbolicAnalysis);

    queryRow2->addWidget(m_inPosLabel);
    queryRow2->addWidget(m_inPosCombo);
    queryRow2->addWidget(m_inNegLabel);
    queryRow2->addWidget(m_inNegCombo);
    queryRow2->addWidget(m_nodePosLabel);
    queryRow2->addWidget(m_nodePosCombo);
    queryRow2->addWidget(m_nodeNegLabel);
    queryRow2->addWidget(m_nodeNegCombo);
    queryRow2->addWidget(m_removePortSourcesCheck);
    queryRow2->addSpacing(8);
    queryRow2->addWidget(new QLabel(tr("Eval:"), symTab));
    queryRow2->addWidget(m_omegaUnitCombo);
    queryRow2->addWidget(m_omegaEdit);
    queryRow2->addStretch(1);
    symLayout->addLayout(queryRow2);

    auto *symSplitter = new QSplitter(Qt::Vertical, symTab);
    m_mathSvgScroll = new QScrollArea(symSplitter);
    m_mathSvgScroll->setWidgetResizable(false);
    m_mathSvgScroll->setAlignment(Qt::AlignCenter);
    m_mathSvgView = new SvgPreviewCanvas(m_mathSvgScroll);
    m_mathSvgView->setPlaceholder(tr("Click Compute to run Lcapy symbolic analysis."));
    m_mathSvgScroll->setWidget(m_mathSvgView);
    ScrollFadeOverlay::attach(m_mathSvgScroll);

    m_symbolicOutputEdit = new QPlainTextEdit(symSplitter);
    m_symbolicOutputEdit->setReadOnly(true);
    m_symbolicOutputEdit->setFont(monoFont);
    m_symbolicOutputEdit->setPlaceholderText(
        tr("Symbolic equations and LaTeX output will appear here..."));
    ScrollFadeOverlay::attach(m_symbolicOutputEdit);

    symSplitter->addWidget(m_mathSvgScroll);
    symSplitter->addWidget(m_symbolicOutputEdit);
    symSplitter->setStretchFactor(0, 1);
    symSplitter->setStretchFactor(1, 1);
    symLayout->addWidget(symSplitter, 1);

    auto *symBtns = new QHBoxLayout();
    auto *copySymTextBtn = new QPushButton(tr("Copy Result"), symTab);
    connect(copySymTextBtn, &QPushButton::clicked, this, [this]() {
        if (!m_lastSymbolicText.isEmpty()) {
            QApplication::clipboard()->setText(m_lastSymbolicText);
            emit statusMessageRequested(tr("Copied symbolic result to clipboard."));
        }
    });
    auto *copySymLatexBtn = new QPushButton(tr("Copy LaTeX"), symTab);
    connect(copySymLatexBtn, &QPushButton::clicked, this, [this]() {
        if (!m_lastSymbolicLatex.isEmpty()) {
            QApplication::clipboard()->setText(m_lastSymbolicLatex);
            emit statusMessageRequested(tr("Copied LaTeX equation to clipboard."));
        }
    });
    m_embedCardBtn = new QPushButton(tr("Embed on Schematic"), symTab);
    m_embedCardBtn->setEnabled(false);
    m_embedCardBtn->setToolTip(
        tr("Place this symbolic Lcapy result as a card directly on the schematic canvas."));
    connect(m_embedCardBtn, &QPushButton::clicked, this,
            [this]() { emitEmbedSymbolicCard(false); });

    m_updateCardBtn = new QPushButton(tr("Update Card on Schematic"), symTab);
    m_updateCardBtn->setVisible(false);
    m_updateCardBtn->setEnabled(false);
    connect(m_updateCardBtn, &QPushButton::clicked, this,
            [this]() { emitEmbedSymbolicCard(true); });

    symBtns->addWidget(copySymTextBtn);
    symBtns->addWidget(copySymLatexBtn);
    symBtns->addStretch(1);
    symBtns->addWidget(m_updateCardBtn);
    symBtns->addWidget(m_embedCardBtn);
    symLayout->addLayout(symBtns);

    m_tabs->addTab(symTab, tr("Symbolic Analysis"));

    // =========================================================================
    // Tab 2: Lcapy Netlist & Python Script
    // =========================================================================
    auto *lcTab = new QWidget(m_tabs);
    auto *lcLayout = new QVBoxLayout(lcTab);
    lcLayout->setContentsMargins(6, 6, 6, 6);
    lcLayout->setSpacing(6);

    auto *lcBar = new QHBoxLayout();
    m_fullScriptCheck = new QCheckBox(tr("Include runnable Python script wrapper"), lcTab);
    m_fullScriptCheck->setChecked(true);
    connect(m_fullScriptCheck, &QCheckBox::toggled, this, &LcapyPanelWidget::updateLcapyTextDisplay);

    auto *copyLcBtn = new QPushButton(tr("Copy"), lcTab);
    connect(copyLcBtn, &QPushButton::clicked, this, [this]() {
        QApplication::clipboard()->setText(m_lcapyEdit->toPlainText());
        emit statusMessageRequested(tr("Copied Lcapy code to clipboard."));
    });
    auto *openLcBtn = new QPushButton(tr("Open in Editor"), lcTab);
    connect(openLcBtn, &QPushButton::clicked, this, [this]() {
        emit openTextInEditorRequested(m_lcapyEdit->toPlainText(), QStringLiteral("Python"));
    });
    auto *saveLcBtn = new QPushButton(tr("Save .py..."), lcTab);
    connect(saveLcBtn, &QPushButton::clicked, this, &LcapyPanelWidget::saveLcapyScriptToFile);

    lcBar->addWidget(m_fullScriptCheck);
    lcBar->addStretch(1);
    lcBar->addWidget(copyLcBtn);
    lcBar->addWidget(openLcBtn);
    lcBar->addWidget(saveLcBtn);
    lcLayout->addLayout(lcBar);

    m_lcapyEdit = new QPlainTextEdit(lcTab);
    m_lcapyEdit->setFont(monoFont);
    m_lcapyEdit->setReadOnly(true);
    ScrollFadeOverlay::attach(m_lcapyEdit);
    lcLayout->addWidget(m_lcapyEdit, 1);

    m_tabs->addTab(lcTab, tr("Lcapy Netlist"));

    // =========================================================================
    // Tab 3: LaTeX / CircuiTikZ Export & Live SVG Preview
    // =========================================================================
    auto *texTab = new QWidget(m_tabs);
    auto *texLayout = new QVBoxLayout(texTab);
    texLayout->setContentsMargins(6, 6, 6, 6);
    texLayout->setSpacing(6);

    auto *texBar = new QHBoxLayout();
    m_standaloneTexCheck = new QCheckBox(tr("Standalone .tex"), texTab);
    m_standaloneTexCheck->setChecked(false);
    connect(m_standaloneTexCheck, &QCheckBox::toggled, this,
            &LcapyPanelWidget::requestCircuiTikzExport);

    auto *renderTexBtn = new QPushButton(tr("Render SVG Preview"), texTab);
    connect(renderTexBtn, &QPushButton::clicked, this, &LcapyPanelWidget::renderCircuiTikzSvg);

    auto *copyTexBtn = new QPushButton(tr("Copy LaTeX"), texTab);
    connect(copyTexBtn, &QPushButton::clicked, this, [this]() {
        QApplication::clipboard()->setText(m_circuitikzEdit->toPlainText());
        emit statusMessageRequested(tr("Copied CircuiTikZ LaTeX to clipboard."));
    });
    auto *openTexBtn = new QPushButton(tr("Open in Editor"), texTab);
    connect(openTexBtn, &QPushButton::clicked, this, [this]() {
        emit openTextInEditorRequested(m_circuitikzEdit->toPlainText(), QStringLiteral("LaTeX"));
    });
    auto *exportTexBtn = new QPushButton(tr("Export .tex..."), texTab);
    connect(exportTexBtn, &QPushButton::clicked, this, &LcapyPanelWidget::exportCircuiTikzToFile);

    texBar->addWidget(m_standaloneTexCheck);
    texBar->addStretch(1);
    texBar->addWidget(renderTexBtn);
    texBar->addWidget(copyTexBtn);
    texBar->addWidget(openTexBtn);
    texBar->addWidget(exportTexBtn);
    texLayout->addLayout(texBar);

    auto *texSplitter = new QSplitter(Qt::Horizontal, texTab);
    m_circuitikzEdit = new QPlainTextEdit(texSplitter);
    m_circuitikzEdit->setFont(monoFont);
    m_circuitikzEdit->setPlaceholderText(tr("CircuiTikZ LaTeX code will appear here..."));
    ScrollFadeOverlay::attach(m_circuitikzEdit);

    m_circuitikzSvgScroll = new QScrollArea(texSplitter);
    m_circuitikzSvgScroll->setWidgetResizable(false);
    m_circuitikzSvgScroll->setAlignment(Qt::AlignCenter);
    m_circuitikzSvgView = new SvgPreviewCanvas(m_circuitikzSvgScroll);
    m_circuitikzSvgView->setFitToWidth(true);
    m_circuitikzSvgView->setPlaceholder(tr("Click 'Render SVG Preview' to compile CircuiTikZ."));
    m_circuitikzSvgScroll->setWidget(m_circuitikzSvgView);
    m_circuitikzSvgScroll->viewport()->installEventFilter(this);
    ScrollFadeOverlay::attach(m_circuitikzSvgScroll);

    texSplitter->addWidget(m_circuitikzEdit);
    texSplitter->addWidget(m_circuitikzSvgScroll);
    texSplitter->setStretchFactor(0, 1);
    texSplitter->setStretchFactor(1, 1);
    texLayout->addWidget(texSplitter, 1);

    m_circuitikzStatusLabel = new QLabel(this);
    m_circuitikzStatusLabel->setWordWrap(true);
    m_circuitikzStatusLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    texLayout->addWidget(m_circuitikzStatusLabel);

    m_tabs->addTab(texTab, tr("LaTeX / CircuiTikZ"));

    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int idx) {
        if (idx == 1 && m_lcapyEdit->toPlainText().isEmpty()) {
            requestLcapyExport();
        } else if (idx == 2 && m_circuitikzEdit->toPlainText().isEmpty()) {
            requestCircuiTikzExport();
        }
    });

    if (m_bridge) {
        connect(m_bridge, &integrations::PythonBridge::environmentReady, this,
                &LcapyPanelWidget::onEnvironmentReady);
        connect(m_bridge, &integrations::PythonBridge::responseReceived, this,
                &LcapyPanelWidget::onBridgeResponse);
    }

    onAnalysisTypeChanged();
}

void LcapyPanelWidget::setSchematicContext(const core::SchematicDocument &doc,
                                           const core::SymbolLibrary &library,
                                           const QStringList &symbolSearchPaths) {
    m_cachedSchematicJson = core::SchematicSerializer::toJsonObject(doc);
    m_symbolPaths = symbolSearchPaths;
    m_documentTitle = doc.title();

    // Populate node selectors immediately from C++ NetlistGenerator (zero latency)
    const core::NetlistResult netRes = core::NetlistGenerator::generate(doc, library);
    QSet<QString> netSet;
    for (const auto &pinMap : netRes.componentPinNets) {
        for (const QString &n : pinMap) {
            if (!n.isEmpty() && n != QStringLiteral("NC")) {
                netSet.insert(n);
            }
        }
    }
    for (const QString &n : netRes.labelNets) {
        if (!n.isEmpty() && n != QStringLiteral("NC")) {
            netSet.insert(n);
        }
    }
    QStringList named;
    QStringList autoNets;
    bool hasGnd = false;
    static const QRegularExpression autoRe(QStringLiteral("^N\\d{3,}$"));
    for (const QString &n : netSet) {
        if (n == QStringLiteral("0")) {
            hasGnd = true;
        } else if (autoRe.match(n).hasMatch()) {
            autoNets << n;
        } else {
            named << n;
        }
    }
    std::sort(named.begin(), named.end());
    std::sort(autoNets.begin(), autoNets.end());
    QStringList ordered = named + autoNets;
    if (hasGnd) {
        ordered << QStringLiteral("0");
    }
    updateNodeSelectors(ordered);

    if (isVisible()) {
        refreshExports();
    }
}

void LcapyPanelWidget::setScrollBarsVisible(bool visible) {
    const Qt::ScrollBarPolicy pol = visible ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff;
    for (QScrollArea *sa : {m_mathSvgScroll, m_circuitikzSvgScroll}) {
        if (sa) {
            sa->setHorizontalScrollBarPolicy(pol);
            sa->setVerticalScrollBarPolicy(pol);
        }
    }
    for (QPlainTextEdit *ed : {m_symbolicOutputEdit, m_lcapyEdit, m_circuitikzEdit}) {
        if (ed) {
            ed->setHorizontalScrollBarPolicy(pol);
            ed->setVerticalScrollBarPolicy(pol);
        }
    }
}

void LcapyPanelWidget::refreshExports() {
    if (!m_bridge || m_cachedSchematicJson.isEmpty()) {
        return;
    }
    requestLcapyExport();
    requestCircuiTikzExport();
}

void LcapyPanelWidget::showCircuiTikzTab() {
    m_tabs->setCurrentIndex(2);
    requestCircuiTikzExport();
}

void LcapyPanelWidget::loadSymbolicCardForEdit(const core::SymbolicCardInstance &card) {
    m_tabs->setCurrentIndex(0);
    m_editingCardId = card.id;
    m_editingCardPos = card.position;

    const int valIdx = m_valueModeCombo->findData(card.symbolicValues);
    if (valIdx >= 0) {
        m_valueModeCombo->blockSignals(true);
        m_valueModeCombo->setCurrentIndex(valIdx);
        m_valueModeCombo->blockSignals(false);
    }

    const int typeIdx = m_analysisTypeCombo->findData(card.analysisType);
    if (typeIdx >= 0) {
        m_analysisTypeCombo->setCurrentIndex(typeIdx);
    }
    if (!card.nodePos.isEmpty()) {
        m_nodePosCombo->setCurrentText(card.nodePos);
    }
    if (!card.nodeNeg.isEmpty()) {
        m_nodeNegCombo->setCurrentText(card.nodeNeg);
    }
    if (!card.inPos.isEmpty()) {
        m_inPosCombo->setCurrentText(card.inPos);
    }
    if (!card.inNeg.isEmpty()) {
        m_inNegCombo->setCurrentText(card.inNeg);
    }
    m_removePortSourcesCheck->setChecked(card.removePortSources);
    m_omegaEdit->setText(card.omegaValue);
    const int unitIdx = m_omegaUnitCombo->findData(card.omegaUnit);
    if (unitIdx >= 0) {
        m_omegaUnitCombo->setCurrentIndex(unitIdx);
    }

    m_updateCardBtn->setVisible(true);
    runSymbolicAnalysis();
}

void LcapyPanelWidget::rehydrateCardSvgs(const QList<core::SymbolicCardInstance> &cards) {
    if (!m_bridge) {
        return;
    }
    for (const auto &card : cards) {
        if (!card.cachedSvg.isEmpty() || card.latex.trimmed().isEmpty()) {
            continue;
        }
        QJsonObject params;
        params.insert(QStringLiteral("tex"), card.latex);
        params.insert(QStringLiteral("is_math"), true);
        params.insert(QStringLiteral("fg_hex"), currentThemeForegroundHex());
        const quint64 reqId = m_bridge->sendRequest(QStringLiteral("render_svg"), params);
        m_pendingCardSvgIds.insert(reqId, card.id);
    }
}

core::SymbolicCardInstance LcapyPanelWidget::buildCurrentSymbolicCard(const QString &existingId) const {
    core::SymbolicCardInstance card;
    card.id = existingId.isEmpty() ? core::SchematicDocument::generateId(QStringLiteral("sym"))
                                   : existingId;
    const QString kind = m_analysisTypeCombo->currentData().toString();
    const QString np = m_nodePosCombo->currentText().trimmed();
    const QString nn = m_nodeNegCombo->currentText().trimmed();
    const QString ip = m_inPosCombo->currentText().trimmed();
    const QString in = m_inNegCombo->currentText().trimmed();

    if (kind == QStringLiteral("impedance")) {
        card.title = tr("Impedance Z(%1, %2)").arg(np, nn);
    } else if (kind == QStringLiteral("transfer")) {
        card.title = tr("Transfer H(%1,%2 → %3,%4)").arg(ip, in, np, nn);
    } else if (kind == QStringLiteral("node_voltage")) {
        card.title = (nn == QStringLiteral("0")) ? tr("Node Voltage V(%1)").arg(np)
                                                 : tr("Voltage V(%1, %2)").arg(np, nn);
    } else if (kind == QStringLiteral("thevenin")) {
        card.title = tr("Thevenin (%1, %2)").arg(np, nn);
    } else if (kind == QStringLiteral("norton")) {
        card.title = tr("Norton (%1, %2)").arg(np, nn);
    } else if (kind == QStringLiteral("nodal_equations")) {
        card.title = tr("Nodal Equations");
    } else {
        card.title = tr("Symbolic Result");
    }

    card.analysisType = kind;
    card.nodePos = np;
    card.nodeNeg = nn;
    card.inPos = ip;
    card.inNeg = in;
    card.symbolicValues = m_valueModeCombo->currentData().toBool();
    card.removePortSources = m_removePortSourcesCheck->isChecked();
    card.omegaValue = m_omegaEdit->text().trimmed();
    card.omegaUnit = m_omegaUnitCombo->currentData().toString();
    card.summaryText = m_lastSymbolicText;
    card.latex = m_lastSymbolicLatex;
    card.cachedSvg = m_lastSymbolicSvg;
    if (!existingId.isEmpty()) {
        card.position = m_editingCardPos;
    }
    return card;
}

void LcapyPanelWidget::emitEmbedSymbolicCard(bool updateExisting) {
    if (m_lastSymbolicText.isEmpty()) {
        return;
    }
    if (updateExisting && !m_editingCardId.isEmpty()) {
        emit updateSymbolicCardRequested(buildCurrentSymbolicCard(m_editingCardId));
    } else {
        emit embedSymbolicCardRequested(buildCurrentSymbolicCard());
    }
}

bool LcapyPanelWidget::eventFilter(QObject *watched, QEvent *event) {
    if (m_circuitikzSvgScroll && watched == m_circuitikzSvgScroll->viewport() &&
        (event->type() == QEvent::Resize || event->type() == QEvent::Show)) {
        if (m_circuitikzSvgView) {
            m_circuitikzSvgView->setTargetViewportWidth(m_circuitikzSvgScroll->viewport()->width());
        }
    }
    return QWidget::eventFilter(watched, event);
}

void LcapyPanelWidget::onEnvironmentReady(const integrations::PythonEnvironmentInfo &info) {
    m_envStatusLabel->setText(info.summaryString());
    m_hasLatexSvgSupport = info.hasLatex && info.hasDvisvgm;
    m_renderMathSvgCheck->setEnabled(m_hasLatexSvgSupport);
    if (!m_hasLatexSvgSupport) {
        m_renderMathSvgCheck->setChecked(false);
    }
}

void LcapyPanelWidget::onAnalysisTypeChanged() {
    const QString kind = m_analysisTypeCombo->currentData().toString();
    const bool isTransfer = (kind == QStringLiteral("transfer"));
    const bool isNodal = (kind == QStringLiteral("nodal_equations"));
    const bool isImpedance = (kind == QStringLiteral("impedance"));

    m_nodePosLabel->setText(isTransfer ? tr("Out +:") : tr("Node +:"));
    m_nodeNegLabel->setText(isTransfer ? tr("Out -:") : tr("Node -:"));

    m_nodePosLabel->setVisible(!isNodal);
    m_nodePosCombo->setVisible(!isNodal);
    m_nodeNegLabel->setVisible(!isNodal);
    m_nodeNegCombo->setVisible(!isNodal);

    m_inPosLabel->setVisible(isTransfer);
    m_inPosCombo->setVisible(isTransfer);
    m_inNegLabel->setVisible(isTransfer);
    m_inNegCombo->setVisible(isTransfer);

    m_removePortSourcesCheck->setVisible(isImpedance);
}

QJsonObject LcapyPanelWidget::baseRequestParams() const {
    QJsonObject params;
    params.insert(QStringLiteral("schematic"), m_cachedSchematicJson);
    QJsonArray symPaths;
    for (const QString &p : m_symbolPaths) {
        symPaths.append(p);
    }
    params.insert(QStringLiteral("symbol_paths"), symPaths);
    params.insert(QStringLiteral("symbolic"), m_valueModeCombo->currentData().toBool());
    return params;
}

QString LcapyPanelWidget::currentThemeForegroundHex() const {
    return palette().color(QPalette::Text).name(QColor::HexRgb);
}

void LcapyPanelWidget::updateNodeSelectors(const QStringList &nets) {
    QStringList nonGnd;
    for (const QString &n : nets) {
        if (n != QStringLiteral("0")) {
            nonGnd << n;
        }
    }
    const QString firstNet = nonGnd.isEmpty() ? QStringLiteral("0") : nonGnd.first();
    const QString secondNet = nonGnd.size() > 1 ? nonGnd.at(1) : firstNet;

    setComboPreservingValue(m_inPosCombo, nets, firstNet);
    setComboPreservingValue(m_inNegCombo, nets, QStringLiteral("0"));
    setComboPreservingValue(m_nodePosCombo, nets,
                            m_analysisTypeCombo->currentData().toString() == QStringLiteral("transfer")
                                ? secondNet
                                : firstNet);
    setComboPreservingValue(m_nodeNegCombo, nets, QStringLiteral("0"));
}

void LcapyPanelWidget::runSymbolicAnalysis() {
    if (!m_bridge) {
        return;
    }
    QJsonObject params = baseRequestParams();
    params.insert(QStringLiteral("analysis_type"), m_analysisTypeCombo->currentData().toString());
    params.insert(QStringLiteral("node_pos"), m_nodePosCombo->currentText().trimmed());
    params.insert(QStringLiteral("node_neg"), m_nodeNegCombo->currentText().trimmed());
    params.insert(QStringLiteral("in_pos"), m_inPosCombo->currentText().trimmed());
    params.insert(QStringLiteral("in_neg"), m_inNegCombo->currentText().trimmed());
    params.insert(QStringLiteral("remove_port_sources"), m_removePortSourcesCheck->isChecked());
    params.insert(QStringLiteral("omega_value"), m_omegaEdit->text().trimmed());
    params.insert(QStringLiteral("omega_unit"), m_omegaUnitCombo->currentData().toString());
    params.insert(QStringLiteral("render_svg"),
                  m_renderMathSvgCheck->isEnabled() && m_renderMathSvgCheck->isChecked());
    params.insert(QStringLiteral("fg_hex"), currentThemeForegroundHex());

    m_computeBtn->setEnabled(false);
    m_symbolicOutputEdit->setPlainText(tr("Running Lcapy symbolic analysis..."));
    m_pendingAnalysisId = m_bridge->sendRequest(QStringLiteral("symbolic_analysis"), params);
}

void LcapyPanelWidget::requestLcapyExport() {
    if (!m_bridge || m_cachedSchematicJson.isEmpty()) {
        return;
    }
    m_pendingLcapyId = m_bridge->sendRequest(QStringLiteral("export_lcapy"), baseRequestParams());
}

void LcapyPanelWidget::requestCircuiTikzExport() {
    if (!m_bridge || m_cachedSchematicJson.isEmpty()) {
        return;
    }
    QJsonObject params = baseRequestParams();
    params.insert(QStringLiteral("standalone"), m_standaloneTexCheck->isChecked());
    m_pendingCircuitikzId =
        m_bridge->sendRequest(QStringLiteral("export_circuitikz"), params);
}

void LcapyPanelWidget::renderCircuiTikzSvg() {
    if (!m_bridge) {
        return;
    }
    const QString tex = m_circuitikzEdit->toPlainText().trimmed();
    if (tex.isEmpty()) {
        return;
    }
    m_circuitikzStatusLabel->setText(tr("Compiling CircuiTikZ preview via latex + dvisvgm..."));
    QJsonObject params;
    params.insert(QStringLiteral("tex"), tex);
    params.insert(QStringLiteral("is_math"), false);
    params.insert(QStringLiteral("fg_hex"), currentThemeForegroundHex());
    m_pendingSvgId = m_bridge->sendRequest(QStringLiteral("render_svg"), params);
}

void LcapyPanelWidget::onBridgeResponse(quint64 requestId,
                                        const QJsonObject &result,
                                        const QString &error) {
    if (requestId == m_pendingAnalysisId) {
        m_pendingAnalysisId = 0;
        m_computeBtn->setEnabled(true);
        if (!error.isEmpty()) {
            m_symbolicOutputEdit->setPlainText(tr("Bridge error:\n%1").arg(error));
            m_mathSvgView->setPlaceholder(error);
            return;
        }
        const bool ok = result.value(QStringLiteral("ok")).toBool(false);
        QStringList outLines;
        const QJsonArray warns = result.value(QStringLiteral("warnings")).toArray();
        for (const QJsonValue &w : warns) {
            outLines << tr("Note: %1").arg(w.toString());
        }
        if (!ok) {
            outLines << tr("Error: %1").arg(result.value(QStringLiteral("error")).toString());
            m_symbolicOutputEdit->setPlainText(outLines.join(QLatin1Char('\n')));
            m_mathSvgView->setPlaceholder(result.value(QStringLiteral("error")).toString());
            m_embedCardBtn->setEnabled(false);
            m_updateCardBtn->setEnabled(false);
            return;
        }

        m_lastSymbolicText = result.value(QStringLiteral("summary_text")).toString();
        m_lastSymbolicLatex = result.value(QStringLiteral("latex")).toString();
        m_lastSymbolicSvg = result.value(QStringLiteral("svg")).toString();
        m_embedCardBtn->setEnabled(!m_lastSymbolicText.isEmpty());
        m_updateCardBtn->setEnabled(!m_lastSymbolicText.isEmpty() && !m_editingCardId.isEmpty());

        if (!outLines.isEmpty()) {
            outLines << QString();
        }
        outLines << m_lastSymbolicText;
        outLines << QString();
        outLines << QStringLiteral("% LaTeX:");
        outLines << m_lastSymbolicLatex;
        m_symbolicOutputEdit->setPlainText(outLines.join(QLatin1Char('\n')));

        if (!m_lastSymbolicSvg.isEmpty()) {
            m_mathSvgView->setSvgData(m_lastSymbolicSvg.toUtf8(), 1.35);
        } else {
            const QString svgErr = result.value(QStringLiteral("svg_error")).toString();
            m_mathSvgView->setPlaceholder(
                svgErr.isEmpty() ? tr("SVG math preview disabled.") : svgErr);
        }
        return;
    }

    if (m_pendingCardSvgIds.contains(requestId)) {
        const QString cardId = m_pendingCardSvgIds.take(requestId);
        if (error.isEmpty() && result.value(QStringLiteral("ok")).toBool(false)) {
            const QString svg = result.value(QStringLiteral("svg")).toString();
            if (!svg.isEmpty()) {
                emit symbolicCardSvgRendered(cardId, svg);
            }
        }
        return;
    }

    if (requestId == m_pendingLcapyId) {
        m_pendingLcapyId = 0;
        if (!error.isEmpty()) {
            m_lcapyEdit->setPlainText(tr("# Error generating Lcapy netlist:\n# %1").arg(error));
            return;
        }
        m_lastLcapyNetlist = result.value(QStringLiteral("netlist")).toString();
        m_lastLcapyScript = result.value(QStringLiteral("python_script")).toString();
        updateLcapyTextDisplay();
        return;
    }

    if (requestId == m_pendingCircuitikzId) {
        m_pendingCircuitikzId = 0;
        if (!error.isEmpty()) {
            m_circuitikzStatusLabel->setText(tr("CircuiTikZ export error: %1").arg(error));
            return;
        }
        m_circuitikzEdit->setPlainText(result.value(QStringLiteral("latex")).toString());
        const QJsonArray warns = result.value(QStringLiteral("warnings")).toArray();
        if (!warns.isEmpty()) {
            QStringList ws;
            for (const QJsonValue &w : warns) {
                ws << w.toString();
            }
            m_circuitikzStatusLabel->setText(ws.join(QStringLiteral(" | ")));
        } else {
            m_circuitikzStatusLabel->setText(
                tr("Exact-coordinate CircuiTikZ generated. Click 'Render SVG Preview' to compile."));
        }
        return;
    }

    if (requestId == m_pendingSvgId) {
        m_pendingSvgId = 0;
        if (!error.isEmpty()) {
            m_circuitikzStatusLabel->setText(tr("Render error: %1").arg(error));
            m_circuitikzSvgView->setPlaceholder(error);
            return;
        }
        if (result.value(QStringLiteral("ok")).toBool(false)) {
            const QString svg = result.value(QStringLiteral("svg")).toString();
            m_circuitikzSvgView->setTargetViewportWidth(m_circuitikzSvgScroll->viewport()->width());
            m_circuitikzSvgView->setSvgData(svg.toUtf8(), 1.15);
            m_circuitikzStatusLabel->setText(tr("CircuiTikZ SVG preview rendered."));
        } else {
            const QString err = result.value(QStringLiteral("error")).toString();
            m_circuitikzStatusLabel->setText(err);
            m_circuitikzSvgView->setPlaceholder(err);
        }
    }
}

void LcapyPanelWidget::updateLcapyTextDisplay() {
    m_lcapyEdit->setPlainText(m_fullScriptCheck->isChecked() ? m_lastLcapyScript
                                                             : m_lastLcapyNetlist);
}

void LcapyPanelWidget::exportCircuiTikzToFile() {
    const QString suggested = QDir::current().filePath(QStringLiteral("schematic.tex"));
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Export CircuiTikZ LaTeX"), suggested, tr("LaTeX Files (*.tex);;All Files (*)"));
    if (path.isEmpty()) {
        return;
    }
    QFile file(path);
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        file.write(m_circuitikzEdit->toPlainText().toUtf8());
        emit statusMessageRequested(tr("Exported CircuiTikZ LaTeX to %1").arg(path));
    }
}

void LcapyPanelWidget::saveLcapyScriptToFile() {
    const QString suggested = QDir::current().filePath(QStringLiteral("analysis_lcapy.py"));
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Save Lcapy Python Script"), suggested, tr("Python Files (*.py);;All Files (*)"));
    if (path.isEmpty()) {
        return;
    }
    QFile file(path);
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        const QString content =
            m_lastLcapyScript.isEmpty() ? m_lcapyEdit->toPlainText() : m_lastLcapyScript;
        file.write(content.toUtf8());
        emit statusMessageRequested(tr("Saved Lcapy script to %1").arg(path));
    }
}

} // namespace qucsse::app
