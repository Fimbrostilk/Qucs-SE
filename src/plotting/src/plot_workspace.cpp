#include "qucsse/plotting/plot_workspace.h"

#include "qucsse/plotting/plot_exporter.h"
#include "qucsse/plotting/plot_serializer.h"
#include "qucsse/plotting/si_formatter.h"

#include <QAction>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSplitter>
#include <QTabWidget>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace qucsse::plotting {

namespace {

QString traceColorButtonStyle(const QColor &color) {
    const QString fg = (color.lightnessF() > 0.55) ? QStringLiteral("#111111")
                                                   : QStringLiteral("#ffffff");
    return QStringLiteral("background-color: %1; color: %2;").arg(color.name(), fg);
}

QString analysisAliasForPlot(const simulation::SimulationPlot &plot) {
    const QString low = plot.plotName.trimmed().toLower();
    if (low.contains(QStringLiteral("tran"))) {
        return QStringLiteral("tran");
    }
    if (low.contains(QStringLiteral("operating")) || low == QStringLiteral("op")) {
        return QStringLiteral("op");
    }
    if (low.contains(QStringLiteral("dc"))) {
        return QStringLiteral("dc");
    }
    if (plot.isComplex || low.startsWith(QStringLiteral("ac")) ||
        low.contains(QStringLiteral(" ac ")) || low.contains(QStringLiteral("ac analysis"))) {
        return QStringLiteral("ac");
    }
    return {};
}

bool parseAxisNumber(const QString &raw, double &out) {
    const QString s = raw.trimmed();
    if (s.isEmpty()) {
        return false;
    }
    bool ok = false;
    const double plain = s.toDouble(&ok);
    if (ok && std::isfinite(plain)) {
        out = plain;
        return true;
    }
    // Support SPICE SI suffixes (T, G, Meg, k, m, M, u, µ, n, p, f)
    static const QRegularExpression re(
        QStringLiteral("^([-+]?(?:\\d+\\.?\\d*|\\.\\d+)(?:[eE][-+]?\\d+)?)\\s*([A-Za-zµμ]+)$"));
    const auto m = re.match(s);
    if (!m.hasMatch()) {
        return false;
    }
    const double num = m.captured(1).toDouble(&ok);
    if (!ok || !std::isfinite(num)) {
        return false;
    }
    const QString suf = m.captured(2);
    const QString low = suf.toLower();
    double mul = 1.0;
    if (low == QStringLiteral("meg")) mul = 1e6;
    else if (low == QStringLiteral("t")) mul = 1e12;
    else if (low == QStringLiteral("g")) mul = 1e9;
    else if (low == QStringLiteral("k")) mul = 1e3;
    else if (low == QStringLiteral("m")) mul = 1e-3;
    else if (low == QStringLiteral("u") || suf == QStringLiteral("µ") || suf == QStringLiteral("μ")) mul = 1e-6;
    else if (low == QStringLiteral("n")) mul = 1e-9;
    else if (low == QStringLiteral("p")) mul = 1e-12;
    else if (low == QStringLiteral("f")) mul = 1e-15;
    else return false;
    out = num * mul;
    return std::isfinite(out);
}

QString formatAxisEditValue(double v) {
    if (!std::isfinite(v)) {
        return {};
    }
    return QString::number(v, 'g', 5);
}

} // namespace

PlotWorkspace::PlotWorkspace(QWidget *parent) : QWidget(parent) {
    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(4, 4, 4, 4);
    rootLayout->setSpacing(4);

    rootLayout->addWidget(buildToolbar());

    auto *splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setChildrenCollapsible(false);

    splitter->addWidget(buildSidebar());
    splitter->addWidget(buildReadoutArea());
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({320, 760});

    rootLayout->addWidget(splitter, 1);
    setMinimumHeight(140);
}

QWidget *PlotWorkspace::buildToolbar() {
    auto *toolbar = new QToolBar(this);
    toolbar->setIconSize(QSize(16, 16));
    toolbar->setMinimumWidth(0);
    toolbar->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);

    toolbar->addWidget(new QLabel(tr(" Analysis: "), this));
    m_analysisCombo = new QComboBox(this);
    m_analysisCombo->setMinimumWidth(140);
    connect(m_analysisCombo, qOverload<int>(&QComboBox::currentIndexChanged), this,
            &PlotWorkspace::onAnalysisSelectionChanged);
    toolbar->addWidget(m_analysisCombo);

    auto addThemedAction = [&](const QString &iconName, const QString &text, auto slot) {
        QAction *act = toolbar->addAction(QIcon::fromTheme(iconName), text, this, slot);
        act->setProperty("qucsse_icon_name", iconName);
        return act;
    };

    toolbar->addSeparator();
    m_newPlotTypeCombo = new QComboBox(this);
    m_newPlotTypeCombo->addItem(tr("Cartesian"), static_cast<int>(PlotType::Cartesian));
    m_newPlotTypeCombo->addItem(tr("Polar"), static_cast<int>(PlotType::Polar));
    m_newPlotTypeCombo->addItem(tr("Smith"), static_cast<int>(PlotType::Smith));
    m_newPlotTypeCombo->addItem(tr("FFT"), static_cast<int>(PlotType::Fft));
    m_newPlotTypeCombo->setToolTip(tr("Select the plot type to create with + Plot"));
    toolbar->addWidget(m_newPlotTypeCombo);

    addThemedAction(QStringLiteral("tab-new"), tr("+ Plot"), &PlotWorkspace::onNewPlotTab);
    addThemedAction(QStringLiteral("view-split-top-bottom"), tr("+ Pane"),
                    &PlotWorkspace::onAddStackedPane);
    addThemedAction(QStringLiteral("insert-image"), tr("Embed"), &PlotWorkspace::onEmbedActivePlot);
    addThemedAction(QStringLiteral("zoom-fit-best"), tr("Fit"), &PlotWorkspace::onFitView);

    toolbar->addSeparator();
    m_cursorsBtn = new QToolButton(this);
    m_cursorsBtn->setText(tr("Cursors"));
    m_cursorsBtn->setIcon(QIcon::fromTheme(QStringLiteral("crosshairs")));
    m_cursorsBtn->setProperty("qucsse_icon_name", QStringLiteral("crosshairs"));
    m_cursorsBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_cursorsBtn->setCheckable(true);
    connect(m_cursorsBtn, &QToolButton::toggled, this, &PlotWorkspace::onCursorsToggled);
    toolbar->addWidget(m_cursorsBtn);

    m_markerBtn = new QToolButton(this);
    m_markerBtn->setText(tr("+ Marker"));
    m_markerBtn->setIcon(QIcon::fromTheme(QStringLiteral("tag")));
    m_markerBtn->setProperty("qucsse_icon_name", QStringLiteral("tag"));
    m_markerBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_markerBtn->setCheckable(true);
    m_markerBtn->setToolTip(
        tr("Place a persistent Qucs-S marker on a curve (hold Shift to place multiple; right-click or Del to remove)"));
    connect(m_markerBtn, &QToolButton::toggled, this, &PlotWorkspace::onMarkerModeToggled);
    toolbar->addWidget(m_markerBtn);

    m_statsBtn = new QToolButton(this);
    m_statsBtn->setText(tr("Stats"));
    m_statsBtn->setIcon(QIcon::fromTheme(QStringLiteral("accessories-calculator")));
    m_statsBtn->setProperty("qucsse_icon_name", QStringLiteral("accessories-calculator"));
    m_statsBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_statsBtn->setCheckable(true);
    m_statsBtn->setChecked(false);
    m_statsBtn->setPopupMode(QToolButton::MenuButtonPopup);
    m_statsBtn->setToolTip(tr("Toggle optional statistics readout strip (choose metrics from dropdown)"));
    auto *statsMenu = new QMenu(m_statsBtn);
    auto makeStatMetric = [&](const QString &label, bool defChecked) {
        QAction *a = statsMenu->addAction(label);
        a->setCheckable(true);
        a->setChecked(defChecked);
        connect(a, &QAction::toggled, this, [this](bool) {
            if (auto *c = activeCanvas()) {
                const auto cr = c->currentCursorReadout();
                updateReadoutLabels(cr, c->currentActiveTraceStats(), cr.xUnit, cr.yUnit,
                                    cr.traceLabel);
            }
        });
        return a;
    };
    m_statMinAct = makeStatMetric(tr("Min"), true);
    m_statMaxAct = makeStatMetric(tr("Max"), true);
    m_statVppAct = makeStatMetric(tr("Vpp"), true);
    m_statMeanAct = makeStatMetric(tr("Mean"), true);
    m_statRmsAct = makeStatMetric(tr("RMS"), true);
    m_statCutoffAct = makeStatMetric(tr("f(-3 dB)"), false);
    m_statsBtn->setMenu(statsMenu);
    connect(m_statsBtn, &QToolButton::toggled, this, &PlotWorkspace::onStatsToggled);
    toolbar->addWidget(m_statsBtn);

    toolbar->addSeparator();
    toolbar->addWidget(new QLabel(tr(" Style: "), this));
    m_presetCombo = new QComboBox(this);
    m_presetCombo->addItem(tr("System Theme"), static_cast<int>(ThemePreset::SystemTheme));
    m_presetCombo->addItem(tr("Publication (LaTeX)"),
                           static_cast<int>(ThemePreset::PublicationLight));
    m_presetCombo->addItem(tr("Dark Oscilloscope"),
                           static_cast<int>(ThemePreset::DarkOscilloscope));
    connect(m_presetCombo, qOverload<int>(&QComboBox::currentIndexChanged), this,
            &PlotWorkspace::onPresetChanged);
    toolbar->addWidget(m_presetCombo);

    toolbar->addSeparator();
    addThemedAction(QStringLiteral("document-export"), tr("Export..."),
                    &PlotWorkspace::onExportClicked);

    return toolbar;
}

QWidget *PlotWorkspace::buildSidebar() {
    m_sidebarScroll = new QScrollArea(this);
    m_sidebarScroll->setWidgetResizable(true);
    m_sidebarScroll->setFrameShape(QFrame::NoFrame);
    m_sidebarScroll->setMinimumWidth(210);

    auto *sidebar = new QWidget(m_sidebarScroll);
    auto *sideLayout = new QVBoxLayout(sidebar);
    sideLayout->setContentsMargins(2, 2, 2, 2);
    sideLayout->setSpacing(6);

    // 1. Vectors & Expressions
    auto *vecGroup = new QGroupBox(tr("Vectors && Expressions"), sidebar);
    auto *vecLayout = new QVBoxLayout(vecGroup);
    vecLayout->setContentsMargins(6, 6, 6, 6);
    vecLayout->setSpacing(4);

    m_vectorsList = new QListWidget(vecGroup);
    m_vectorsList->setMaximumHeight(115);
    m_vectorsList->setContextMenuPolicy(Qt::CustomContextMenu);
    m_vectorsList->setToolTip(
        tr("Double-click a vector to plot it verbatim. Right-click for dB / phase / real / imag / X-axis shortcuts."));
    connect(m_vectorsList, &QListWidget::itemDoubleClicked, this,
            &PlotWorkspace::onVectorDoubleClicked);
    connect(m_vectorsList, &QListWidget::customContextMenuRequested, this,
            &PlotWorkspace::onVectorContextMenu);
    vecLayout->addWidget(m_vectorsList);

    auto *exprRow = new QHBoxLayout();
    m_expressionEdit = new QLineEdit(vecGroup);
    m_expressionEdit->setPlaceholderText(QStringLiteral("v(out), dB(v(out)/v(in)), v(in)-v(out)..."));
    connect(m_expressionEdit, &QLineEdit::returnPressed, this,
            &PlotWorkspace::onAddExpressionTrace);
    auto *addExprBtn = new QPushButton(tr("Add"), vecGroup);
    connect(addExprBtn, &QPushButton::clicked, this, &PlotWorkspace::onAddExpressionTrace);
    exprRow->addWidget(m_expressionEdit, 1);
    exprRow->addWidget(addExprBtn);
    vecLayout->addLayout(exprRow);

    sideLayout->addWidget(vecGroup);

    // 2. Active Pane Traces & Minimal Line Style (Color, Line Style, Width only)
    auto *tracesGroup = new QGroupBox(tr("Pane Traces && Line Style"), sidebar);
    auto *tracesLayout = new QVBoxLayout(tracesGroup);
    tracesLayout->setContentsMargins(6, 6, 6, 6);
    tracesLayout->setSpacing(4);

    auto *paneRow = new QHBoxLayout();
    m_paneSelectorCombo = new QComboBox(tracesGroup);
    m_paneSelectorCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_paneSelectorCombo->setMinimumContentsLength(8);
    connect(m_paneSelectorCombo, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int idx) {
                if (m_syncingUi) {
                    return;
                }
                if (auto *c = activeCanvas(); c && idx >= 0) {
                    c->setActiveTrace(idx, 0);
                    syncSidebarFromActiveCanvas();
                }
            });
    auto *remPaneBtn = new QPushButton(tr("-Pane"), tracesGroup);
    remPaneBtn->setToolTip(tr("Remove selected sub-pane"));
    connect(remPaneBtn, &QPushButton::clicked, this, &PlotWorkspace::onRemoveActivePane);
    paneRow->addWidget(new QLabel(tr("Pane:"), tracesGroup));
    paneRow->addWidget(m_paneSelectorCombo, 1);
    paneRow->addWidget(remPaneBtn);
    tracesLayout->addLayout(paneRow);

    m_tracesList = new QListWidget(tracesGroup);
    m_tracesList->setMaximumHeight(95);
    connect(m_tracesList, &QListWidget::currentRowChanged, this,
            &PlotWorkspace::onTraceSelectionChanged);
    connect(m_tracesList, &QListWidget::itemChanged, this, [this](QListWidgetItem *item) {
        if (m_syncingUi || !item) {
            return;
        }
        auto *canvas = activeCanvas();
        if (!canvas) {
            return;
        }
        const int p = canvas->activePaneIndex();
        const int t = m_tracesList->row(item);
        auto &cfg = canvas->mutableFigureConfig();
        if (p >= 0 && p < cfg.panes.size() && t >= 0 && t < cfg.panes.at(p).traces.size()) {
            cfg.panes[p].traces[t].visible = (item->checkState() == Qt::Checked);
            canvas->update();
        }
    });
    tracesLayout->addWidget(m_tracesList);

    auto *traceForm = new QFormLayout();
    traceForm->setSpacing(4);

    m_traceExprEdit = new QLineEdit(tracesGroup);
    m_traceExprEdit->setPlaceholderText(tr("Selected trace expression"));
    connect(m_traceExprEdit, &QLineEdit::editingFinished, this, &PlotWorkspace::onTraceMetaEdited);
    traceForm->addRow(tr("Expr:"), m_traceExprEdit);

    m_traceLabelEdit = new QLineEdit(tracesGroup);
    m_traceLabelEdit->setPlaceholderText(tr("Optional custom legend label"));
    connect(m_traceLabelEdit, &QLineEdit::editingFinished, this, &PlotWorkspace::onTraceMetaEdited);
    traceForm->addRow(tr("Label:"), m_traceLabelEdit);

    auto *lineRow = new QHBoxLayout();
    m_traceColorBtn = new QPushButton(tr("Color"), tracesGroup);
    connect(m_traceColorBtn, &QPushButton::clicked, this, &PlotWorkspace::onTraceColorClicked);

    m_traceLineStyleCombo = new QComboBox(tracesGroup);
    m_traceLineStyleCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_traceLineStyleCombo->setMinimumContentsLength(5);
    m_traceLineStyleCombo->addItem(tr("Solid"), static_cast<int>(LineStyle::Solid));
    m_traceLineStyleCombo->addItem(tr("Dash"), static_cast<int>(LineStyle::Dash));
    m_traceLineStyleCombo->addItem(tr("Dot"), static_cast<int>(LineStyle::Dot));
    m_traceLineStyleCombo->addItem(tr("DashDot"), static_cast<int>(LineStyle::DashDot));
    connect(m_traceLineStyleCombo, qOverload<int>(&QComboBox::currentIndexChanged), this,
            &PlotWorkspace::onTraceStyleEdited);

    m_traceWidthSpin = new QDoubleSpinBox(tracesGroup);
    m_traceWidthSpin->setRange(0.5, 6.0);
    m_traceWidthSpin->setSingleStep(0.5);
    m_traceWidthSpin->setValue(2.0);
    m_traceWidthSpin->setSuffix(QStringLiteral(" px"));
    connect(m_traceWidthSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            &PlotWorkspace::onTraceStyleEdited);

    auto *removeTraceBtn = new QPushButton(tr("Remove"), tracesGroup);
    connect(removeTraceBtn, &QPushButton::clicked, this, &PlotWorkspace::onRemoveSelectedTrace);

    lineRow->addWidget(m_traceColorBtn);
    lineRow->addWidget(m_traceLineStyleCombo, 1);
    lineRow->addWidget(m_traceWidthSpin);
    lineRow->addWidget(removeTraceBtn);
    traceForm->addRow(tr("Line:"), lineRow);

    tracesLayout->addLayout(traceForm);
    sideLayout->addWidget(tracesGroup);

    // 3. Manual Plot & Axes Controls
    auto *axesGroup = new QGroupBox(tr("Plot && Axes"), sidebar);
    auto *axesLayout = new QVBoxLayout(axesGroup);
    axesLayout->setContentsMargins(6, 6, 6, 6);
    axesLayout->setSpacing(4);

    auto *metaForm = new QFormLayout();
    metaForm->setSpacing(4);

    m_figureTitleEdit = new QLineEdit(axesGroup);
    m_figureTitleEdit->setPlaceholderText(tr("Tab title"));
    connect(m_figureTitleEdit, &QLineEdit::editingFinished, this,
            &PlotWorkspace::onFigureMetaEdited);
    metaForm->addRow(tr("Tab Title:"), m_figureTitleEdit);

    m_paneTitleEdit = new QLineEdit(axesGroup);
    m_paneTitleEdit->setPlaceholderText(tr("Active pane title"));
    connect(m_paneTitleEdit, &QLineEdit::editingFinished, this,
            &PlotWorkspace::onPaneTitleEdited);
    metaForm->addRow(tr("Pane Title:"), m_paneTitleEdit);

    m_tabAnalysisCombo = new QComboBox(axesGroup);
    m_tabAnalysisCombo->setToolTip(tr("Base simulation analysis for the active pane"));
    connect(m_tabAnalysisCombo, qOverload<int>(&QComboBox::currentIndexChanged), this,
            &PlotWorkspace::onTabSourceAnalysisChanged);
    metaForm->addRow(tr("Source:"), m_tabAnalysisCombo);

    m_xExprEdit = new QLineEdit(axesGroup);
    m_xExprEdit->setPlaceholderText(tr("Default sweep (or e.g. v(in))"));
    m_xExprEdit->setToolTip(
        tr("Leave empty to use the analysis sweep variable (time/frequency), or enter any vector/expression for X-Y plots."));
    connect(m_xExprEdit, &QLineEdit::editingFinished, this, &PlotWorkspace::onFigureMetaEdited);
    metaForm->addRow(tr("X Axis:"), m_xExprEdit);

    auto *labelsRow = new QHBoxLayout();
    m_xLabelEdit = new QLineEdit(axesGroup);
    m_xLabelEdit->setPlaceholderText(tr("X label"));
    connect(m_xLabelEdit, &QLineEdit::editingFinished, this, &PlotWorkspace::onFigureMetaEdited);
    m_yLabelEdit = new QLineEdit(axesGroup);
    m_yLabelEdit->setPlaceholderText(tr("Y label"));
    connect(m_yLabelEdit, &QLineEdit::editingFinished, this, &PlotWorkspace::onFigureMetaEdited);
    labelsRow->addWidget(m_xLabelEdit);
    labelsRow->addWidget(m_yLabelEdit);
    metaForm->addRow(tr("Labels:"), labelsRow);

    auto *xRangeRow = new QHBoxLayout();
    m_xAutoCheck = new QCheckBox(tr("Auto"), axesGroup);
    m_xAutoCheck->setChecked(true);
    m_xMinEdit = new QLineEdit(axesGroup);
    m_xMinEdit->setPlaceholderText(tr("min"));
    m_xMaxEdit = new QLineEdit(axesGroup);
    m_xMaxEdit->setPlaceholderText(tr("max"));
    connect(m_xAutoCheck, &QCheckBox::toggled, this, &PlotWorkspace::onAxisRangesEdited);
    connect(m_xMinEdit, &QLineEdit::editingFinished, this, &PlotWorkspace::onAxisRangesEdited);
    connect(m_xMaxEdit, &QLineEdit::editingFinished, this, &PlotWorkspace::onAxisRangesEdited);
    xRangeRow->addWidget(m_xAutoCheck);
    xRangeRow->addWidget(m_xMinEdit, 1);
    xRangeRow->addWidget(m_xMaxEdit, 1);
    metaForm->addRow(tr("X Range:"), xRangeRow);

    auto *yRangeRow = new QHBoxLayout();
    m_yAutoCheck = new QCheckBox(tr("Auto"), axesGroup);
    m_yAutoCheck->setChecked(true);
    m_yMinEdit = new QLineEdit(axesGroup);
    m_yMinEdit->setPlaceholderText(tr("min"));
    m_yMaxEdit = new QLineEdit(axesGroup);
    m_yMaxEdit->setPlaceholderText(tr("max"));
    connect(m_yAutoCheck, &QCheckBox::toggled, this, &PlotWorkspace::onAxisRangesEdited);
    connect(m_yMinEdit, &QLineEdit::editingFinished, this, &PlotWorkspace::onAxisRangesEdited);
    connect(m_yMaxEdit, &QLineEdit::editingFinished, this, &PlotWorkspace::onAxisRangesEdited);
    yRangeRow->addWidget(m_yAutoCheck);
    yRangeRow->addWidget(m_yMinEdit, 1);
    yRangeRow->addWidget(m_yMaxEdit, 1);
    metaForm->addRow(tr("Y Range:"), yRangeRow);

    axesLayout->addLayout(metaForm);

    auto *axisRow1 = new QHBoxLayout();
    m_logXCheck = new QCheckBox(tr("Log X"), axesGroup);
    m_logYCheck = new QCheckBox(tr("Log Y"), axesGroup);
    m_legendCheck = new QCheckBox(tr("Legend"), axesGroup);
    axisRow1->addWidget(m_logXCheck);
    axisRow1->addWidget(m_logYCheck);
    axisRow1->addWidget(m_legendCheck);
    axesLayout->addLayout(axisRow1);

    auto *axisRow2 = new QHBoxLayout();
    m_majorGridCheck = new QCheckBox(tr("Major Grid"), axesGroup);
    m_minorGridCheck = new QCheckBox(tr("Minor Grid"), axesGroup);
    axisRow2->addWidget(m_majorGridCheck);
    axisRow2->addWidget(m_minorGridCheck);
    axesLayout->addLayout(axisRow2);

    connect(m_logXCheck, &QCheckBox::toggled, this, &PlotWorkspace::onAxisSettingsEdited);
    connect(m_logYCheck, &QCheckBox::toggled, this, &PlotWorkspace::onAxisSettingsEdited);
    connect(m_majorGridCheck, &QCheckBox::toggled, this, &PlotWorkspace::onAxisSettingsEdited);
    connect(m_minorGridCheck, &QCheckBox::toggled, this, &PlotWorkspace::onAxisSettingsEdited);
    connect(m_legendCheck, &QCheckBox::toggled, this, &PlotWorkspace::onAxisSettingsEdited);

    sideLayout->addWidget(axesGroup);
    sideLayout->addStretch(1);
    m_sidebarScroll->setWidget(sidebar);
    return m_sidebarScroll;
}

QWidget *PlotWorkspace::buildReadoutArea() {
    auto *rightContainer = new QWidget(this);
    rightContainer->setMinimumWidth(200);
    auto *rightLayout = new QVBoxLayout(rightContainer);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(3);

    m_tabs = new QTabWidget(rightContainer);
    m_tabs->setTabsClosable(true);
    m_tabs->setDocumentMode(true);
    m_tabs->setMinimumWidth(0);
    connect(m_tabs, &QTabWidget::currentChanged, this, &PlotWorkspace::onTabChanged);
    connect(m_tabs, &QTabWidget::tabCloseRequested, this, &PlotWorkspace::onTabCloseRequested);
    rightLayout->addWidget(m_tabs, 1);

    m_cursorReadoutLabel = new QLabel(rightContainer);
    m_cursorReadoutLabel->setWordWrap(true);
    m_cursorReadoutLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
    m_cursorReadoutLabel->setMinimumWidth(0);
    m_cursorReadoutLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_cursorReadoutLabel->setContentsMargins(4, 1, 4, 1);
    m_cursorReadoutLabel->setVisible(false);
    rightLayout->addWidget(m_cursorReadoutLabel);

    m_statsReadoutLabel = new QLabel(rightContainer);
    m_statsReadoutLabel->setWordWrap(true);
    m_statsReadoutLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
    m_statsReadoutLabel->setMinimumWidth(0);
    m_statsReadoutLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_statsReadoutLabel->setContentsMargins(4, 1, 4, 2);
    m_statsReadoutLabel->setVisible(false);
    rightLayout->addWidget(m_statsReadoutLabel);

    return rightContainer;
}

void PlotWorkspace::setScrollBarsVisible(bool visible) {
    const Qt::ScrollBarPolicy policy =
        visible ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff;
    if (m_sidebarScroll) {
        m_sidebarScroll->setVerticalScrollBarPolicy(policy);
        m_sidebarScroll->setHorizontalScrollBarPolicy(policy);
    }
    m_vectorsList->setVerticalScrollBarPolicy(policy);
    m_vectorsList->setHorizontalScrollBarPolicy(policy);
    m_tracesList->setVerticalScrollBarPolicy(policy);
    m_tracesList->setHorizontalScrollBarPolicy(policy);
}

void PlotWorkspace::setDataset(const simulation::SimulationDataset &dataset) {
    m_dataset = dataset;
    m_calcContext = CalculationEngine::buildContext(m_dataset);

    m_syncingUi = true;
    const QString prevAnalysis = m_analysisCombo->currentText();
    m_analysisCombo->clear();
    m_tabAnalysisCombo->clear();
    for (int i = 0; i < m_dataset.plots.size(); ++i) {
        const auto &p = m_dataset.plots.at(i);
        const QString name =
            p.plotName.isEmpty() ? tr("Plot %1").arg(i + 1) : p.plotName;
        m_analysisCombo->addItem(name, i);
        m_tabAnalysisCombo->addItem(name, p.plotName);
    }
    const int restoreIdx = m_analysisCombo->findText(prevAnalysis, Qt::MatchFixedString);
    if (restoreIdx >= 0) {
        m_analysisCombo->setCurrentIndex(restoreIdx);
    }
    m_syncingUi = false;

    refreshVectorsList();

    // KISS / manual rule: never auto-create tabs or auto-plot traces on F5.
    // Only refresh existing user-created plot tabs.
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (auto *c = qobject_cast<PlotCanvasWidget *>(m_tabs->widget(i))) {
            const auto *src = findPlotByName(c->figureConfig().sourcePlotName);
            if (!src && !m_dataset.plots.isEmpty()) {
                src = &m_dataset.plots.first();
            }
            c->setFigure(c->figureConfig(), src, &m_dataset,
                         &m_calcContext.variablesByLowerName);
        }
    }

    syncSidebarFromActiveCanvas();
}

PlotCanvasWidget *PlotWorkspace::activeCanvas() const {
    return qobject_cast<PlotCanvasWidget *>(m_tabs->currentWidget());
}

const simulation::SimulationPlot *PlotWorkspace::findPlotByName(const QString &plotName) const {
    for (const auto &p : m_dataset.plots) {
        if (p.plotName.compare(plotName, Qt::CaseInsensitive) == 0) {
            return &p;
        }
    }
    return nullptr;
}

const simulation::SimulationPlot *PlotWorkspace::selectedAnalysisPlot() const {
    const int idx = m_analysisCombo->currentIndex();
    if (idx < 0 || idx >= m_dataset.plots.size()) {
        return nullptr;
    }
    return &m_dataset.plots.at(idx);
}

void PlotWorkspace::addFigureTab(PlotFigureConfig config,
                                 const simulation::SimulationPlot *sourcePlot) {
    auto *canvas = new PlotCanvasWidget(m_tabs);
    canvas->setFigure(std::move(config), sourcePlot, &m_dataset,
                      &m_calcContext.variablesByLowerName);

    connect(canvas, &PlotCanvasWidget::activePaneChanged, this, [this, canvas](int) {
        if (canvas == activeCanvas()) {
            syncSidebarFromActiveCanvas();
        }
    });

    connect(canvas, &PlotCanvasWidget::cursorReadoutChanged, this,
            [this, canvas](const CursorReadout &cr) {
                if (canvas == activeCanvas()) {
                    updateReadoutLabels(cr, canvas->currentActiveTraceStats(), cr.xUnit, cr.yUnit,
                                        cr.traceLabel);
                }
            });

    connect(canvas, &PlotCanvasWidget::activeTraceStatsChanged, this,
            [this, canvas](const TraceStats &stats, const QString &xUnit, const QString &yUnit,
                           const QString &traceLabel) {
                if (canvas == activeCanvas()) {
                    updateReadoutLabels(canvas->currentCursorReadout(), stats, xUnit, yUnit,
                                        traceLabel);
                }
            });

    connect(canvas, &PlotCanvasWidget::rangesModified, this, [this, canvas]() {
        if (canvas == activeCanvas()) {
            syncAxisRangeEdits(canvas);
        }
    });

    connect(canvas, &PlotCanvasWidget::markerPlacementModeChanged, this,
            [this, canvas](bool enabled) {
                if (canvas == activeCanvas() && m_markerBtn->isChecked() != enabled) {
                    m_markerBtn->blockSignals(true);
                    m_markerBtn->setChecked(enabled);
                    m_markerBtn->blockSignals(false);
                }
            });

    const QString tabTitle = canvas->figureConfig().title.isEmpty()
                                 ? tr("Plot")
                                 : canvas->figureConfig().title;
    const int tabIdx = m_tabs->addTab(canvas, tabTitle);
    m_tabs->setCurrentIndex(tabIdx);
}

void PlotWorkspace::refreshVectorsList() {
    m_vectorsList->clear();
    if (const auto *plot = selectedAnalysisPlot()) {
        for (int i = 1; i < plot->vectors.size(); ++i) {
            const auto &v = plot->vectors.at(i);
            auto *item = new QListWidgetItem(
                QStringLiteral("%1  [%2]").arg(v.name, v.type), m_vectorsList);
            item->setData(Qt::UserRole, v.name);
            item->setData(Qt::UserRole + 1, false);
        }
    }
    for (const auto &ov : m_calcContext.orderedVariables) {
        auto *item = new QListWidgetItem(
            QStringLiteral("%1  [meas]").arg(ov.name), m_vectorsList);
        item->setData(Qt::UserRole, ov.name);
        item->setData(Qt::UserRole + 1, true);
    }
}

void PlotWorkspace::onAnalysisSelectionChanged(int /*index*/) {
    if (m_syncingUi) {
        return;
    }
    refreshVectorsList();
}

void PlotWorkspace::onNewPlotTab() {
    const auto plotType =
        static_cast<PlotType>(m_newPlotTypeCombo->currentData().toInt());
    const auto *plot = selectedAnalysisPlot();
    const QString srcName = plot ? plot->plotName : QString();
    auto fig = PlotFigureConfig::createEmptyFigure(plotType, srcName, palette(), plot);
    addFigureTab(std::move(fig), plot);
    syncSidebarFromActiveCanvas();
}

void PlotWorkspace::onEmbedActivePlot() {
    auto *canvas = activeCanvas();
    if (!canvas) {
        QMessageBox::information(
            this, tr("No Active Plot"),
            tr("Create a plot tab first (+ Plot) to embed it on the schematic."));
        return;
    }
    emit embedFigureRequested(PlotSerializer::toJson(canvas->figureConfig()));
}

QString PlotWorkspace::qualifyVectorForCanvas(const QString &vectorName,
                                              const simulation::SimulationPlot *vecPlot,
                                              const PlotCanvasWidget *canvas) const {
    if (!canvas || !vecPlot) {
        return vectorName;
    }
    const int p = canvas->activePaneIndex();
    const QString paneSrc = canvas->figureConfig().effectiveSourcePlotName(p);
    if (paneSrc.isEmpty() || vecPlot->plotName.compare(paneSrc, Qt::CaseInsensitive) == 0) {
        return vectorName;
    }
    const QString alias = analysisAliasForPlot(*vecPlot);
    if (!alias.isEmpty()) {
        return QStringLiteral("%1.%2").arg(alias, vectorName);
    }
    return vectorName;
}

bool PlotWorkspace::probeNet(const QString &netName) {
    if (m_dataset.plots.isEmpty() || netName.trimmed().isEmpty()) {
        return false;
    }
    // Manual KISS rule: only add trace if a plot tab is already open.
    auto *canvas = activeCanvas();
    if (!canvas) {
        return false;
    }

    const QString vecExpr = QStringLiteral("v(%1)").arg(netName.trimmed());
    auto &cfg = canvas->mutableFigureConfig();
    const int p = std::clamp(canvas->activePaneIndex(), 0,
                             std::max(0, static_cast<int>(cfg.panes.size()) - 1));
    const auto *srcPlot = findPlotByName(cfg.effectiveSourcePlotName(p));
    if (!srcPlot) {
        srcPlot = selectedAnalysisPlot();
    }
    if (!srcPlot) {
        srcPlot = &m_dataset.plots.first();
    }
    if (!srcPlot->findVector(vecExpr)) {
        return false;
    }

    if (cfg.panes.isEmpty()) {
        cfg.panes.push_back(PlotPaneConfig{});
    }
    TraceConfig tr;
    tr.id = PlotFigureConfig::generateId(QStringLiteral("tr"));
    tr.expression = qualifyVectorForCanvas(vecExpr, srcPlot, canvas);
    tr.color = PlotFigureConfig::defaultTraceColor(static_cast<int>(cfg.panes[p].traces.size()),
                                                   cfg.themePreset, palette());
    cfg.panes[p].traces.push_back(std::move(tr));
    canvas->reevaluate();
    canvas->setActiveTrace(p, static_cast<int>(cfg.panes[p].traces.size()) - 1);
    syncSidebarFromActiveCanvas();
    return true;
}

bool PlotWorkspace::probeCurrent(const QString &designator) {
    if (m_dataset.plots.isEmpty() || designator.trimmed().isEmpty()) {
        return false;
    }
    auto *canvas = activeCanvas();
    if (!canvas) {
        return false;
    }

    const QString curExpr = QStringLiteral("i(%1)").arg(designator.trimmed().toLower());
    const int p = canvas->activePaneIndex();
    const auto *srcPlot = findPlotByName(canvas->figureConfig().effectiveSourcePlotName(p));
    if (!srcPlot) {
        srcPlot = selectedAnalysisPlot();
    }
    if (!srcPlot && !m_dataset.plots.isEmpty()) {
        srcPlot = &m_dataset.plots.first();
    }
    if (!srcPlot || !srcPlot->findVector(curExpr)) {
        return false;
    }

    addTraceExpression(qualifyVectorForCanvas(curExpr, srcPlot, canvas));
    return true;
}

QList<QJsonObject> PlotWorkspace::exportWorkspaceFigures() const {
    QList<QJsonObject> list;
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (auto *c = qobject_cast<PlotCanvasWidget *>(m_tabs->widget(i))) {
            list.push_back(PlotSerializer::toJson(c->figureConfig()));
        }
    }
    return list;
}

void PlotWorkspace::restoreWorkspaceFigures(const QList<QJsonObject> &figures) {
    while (m_tabs->count() > 0) {
        QWidget *w = m_tabs->widget(0);
        m_tabs->removeTab(0);
        delete w;
    }
    for (const QJsonObject &obj : figures) {
        if (auto cfg = PlotSerializer::fromJson(obj)) {
            const auto *src = findPlotByName(cfg->sourcePlotName);
            if (!src && !m_dataset.plots.isEmpty()) {
                src = &m_dataset.plots.first();
            }
            addFigureTab(std::move(*cfg), src);
        }
    }
    syncSidebarFromActiveCanvas();
}

void PlotWorkspace::openOrFocusFigure(const QJsonObject &figureJson) {
    auto cfg = PlotSerializer::fromJson(figureJson);
    if (!cfg.has_value()) {
        return;
    }
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (auto *c = qobject_cast<PlotCanvasWidget *>(m_tabs->widget(i))) {
            if (c->figureConfig().id == cfg->id) {
                m_tabs->setCurrentIndex(i);
                return;
            }
        }
    }
    const auto *src = findPlotByName(cfg->sourcePlotName);
    if (!src && !m_dataset.plots.isEmpty()) {
        src = &m_dataset.plots.first();
    }
    addFigureTab(std::move(*cfg), src);
    syncSidebarFromActiveCanvas();
}

void PlotWorkspace::onAddStackedPane() {
    auto *canvas = activeCanvas();
    if (!canvas) {
        return;
    }
    auto &cfg = canvas->mutableFigureConfig();
    const auto *selPlot = selectedAnalysisPlot();
    PlotPaneConfig pane;
    pane.title = tr("Pane %1").arg(cfg.panes.size() + 1);
    pane.sourcePlotName = selPlot ? selPlot->plotName : cfg.sourcePlotName;
    if (selPlot && !selPlot->vectors.isEmpty()) {
        pane.xAxis.label = selPlot->vectors.first().name;
        pane.xAxis.unit = SiFormatter::inferUnitFromType(selPlot->vectors.first().type);
    } else {
        pane.xAxis = cfg.effectiveXAxis(0);
        pane.xAxis.autoRange = true;
    }
    pane.hasCustomXAxis = true;
    pane.yAxis.label = tr("Signal");
    cfg.panes.push_back(std::move(pane));
    canvas->reevaluate();
    canvas->setActiveTrace(static_cast<int>(cfg.panes.size()) - 1, 0);
    syncSidebarFromActiveCanvas();
}

void PlotWorkspace::onRemoveActivePane() {
    auto *canvas = activeCanvas();
    if (!canvas) {
        return;
    }
    auto &cfg = canvas->mutableFigureConfig();
    if (cfg.panes.size() <= 1) {
        return;
    }
    const int p = canvas->activePaneIndex();
    if (p >= 0 && p < cfg.panes.size()) {
        cfg.panes.removeAt(p);
        // Prune/shift persistent markers referencing removed or shifted panes
        for (int i = static_cast<int>(cfg.markers.size()) - 1; i >= 0; --i) {
            if (cfg.markers.at(i).paneIndex == p) {
                cfg.markers.removeAt(i);
            } else if (cfg.markers.at(i).paneIndex > p) {
                cfg.markers[i].paneIndex -= 1;
            }
        }
        canvas->setActiveTrace(std::max(0, p - 1), 0);
        canvas->reevaluate();
        syncSidebarFromActiveCanvas();
    }
}

void PlotWorkspace::onFitView() {
    if (auto *c = activeCanvas()) {
        c->autoscaleAll();
    }
}

void PlotWorkspace::onCursorsToggled(bool checked) {
    if (auto *c = activeCanvas()) {
        c->setCursorsEnabled(checked);
    }
}

void PlotWorkspace::onMarkerModeToggled(bool checked) {
    if (auto *c = activeCanvas()) {
        c->setMarkerPlacementMode(checked);
    } else if (checked) {
        m_markerBtn->setChecked(false);
    }
}

void PlotWorkspace::onStatsToggled(bool checked) {
    m_statsReadoutLabel->setVisible(checked);
    if (checked) {
        if (auto *c = activeCanvas()) {
            const auto cr = c->currentCursorReadout();
            updateReadoutLabels(cr, c->currentActiveTraceStats(), cr.xUnit, cr.yUnit,
                                cr.traceLabel);
        } else {
            m_statsReadoutLabel->setText(tr("No active trace data."));
        }
    }
}

void PlotWorkspace::onPresetChanged(int index) {
    if (m_syncingUi) {
        return;
    }
    auto *canvas = activeCanvas();
    if (!canvas || index < 0) {
        return;
    }
    const auto preset = static_cast<ThemePreset>(m_presetCombo->itemData(index).toInt());
    auto &cfg = canvas->mutableFigureConfig();
    cfg.themePreset = preset;

    int colorIdx = 0;
    for (auto &pane : cfg.panes) {
        for (auto &tr : pane.traces) {
            tr.color = PlotFigureConfig::defaultTraceColor(colorIdx++, preset, palette());
        }
    }
    canvas->update();
    syncSidebarFromActiveCanvas();
}

void PlotWorkspace::onExportClicked() {
    auto *canvas = activeCanvas();
    if (!canvas) {
        QMessageBox::information(this, tr("Nothing to Export"),
                                 tr("Create a plot tab first (+ Plot)."));
        return;
    }

    QDialog optsDlg(this);
    optsDlg.setWindowTitle(tr("Export Plot"));
    auto *lay = new QVBoxLayout(&optsDlg);

    auto *fmtCombo = new QComboBox(&optsDlg);
#ifdef QUCSSE_HAVE_QT_SVG
    fmtCombo->addItem(tr("SVG Vector Image (*.svg)"), QStringLiteral("svg"));
#endif
    fmtCombo->addItem(tr("PDF Document (*.pdf)"), QStringLiteral("pdf"));
    fmtCombo->addItem(tr("PNG High-Resolution Image (*.png)"), QStringLiteral("png"));
    fmtCombo->addItem(tr("CSV Data Table (*.csv)"), QStringLiteral("csv"));

    auto *form = new QFormLayout();
    form->addRow(tr("Format:"), fmtCombo);
    lay->addLayout(form);

    auto *pubWhiteCheck =
        new QCheckBox(tr("Use Publication (White Background / LaTeX) style"), &optsDlg);
    pubWhiteCheck->setChecked(true);
    lay->addWidget(pubWhiteCheck);

    auto *btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &optsDlg);
    connect(btns, &QDialogButtonBox::accepted, &optsDlg, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &optsDlg, &QDialog::reject);
    lay->addWidget(btns);

    if (optsDlg.exec() != QDialog::Accepted) {
        return;
    }

    const QString fmt = fmtCombo->currentData().toString();
    const bool pubWhite = pubWhiteCheck->isChecked();
    const QString filter = QStringLiteral("*.%1").arg(fmt);
    QString path = QFileDialog::getSaveFileName(
        this, tr("Export Plot As"), QStringLiteral("plot.%1").arg(fmt),
        QStringLiteral("%1 (%2)").arg(fmt.toUpper(), filter));
    if (path.isEmpty()) {
        return;
    }
    if (!path.endsWith(QStringLiteral(".%1").arg(fmt), Qt::CaseInsensitive)) {
        path += QStringLiteral(".%1").arg(fmt);
    }

    QString err;
    bool ok = false;
    if (fmt == QStringLiteral("svg")) {
        ok = PlotExporter::exportSvg(path, canvas->figureConfig(), canvas->evaluatedFigure(),
                                     palette(), QSize(960, 600), pubWhite, &err);
    } else if (fmt == QStringLiteral("pdf")) {
        ok = PlotExporter::exportPdf(path, canvas->figureConfig(), canvas->evaluatedFigure(),
                                     palette(), pubWhite, &err);
    } else if (fmt == QStringLiteral("png")) {
        ok = PlotExporter::exportPng(path, canvas->figureConfig(), canvas->evaluatedFigure(),
                                     palette(), QSize(1600, 1000), pubWhite, &err);
    } else if (fmt == QStringLiteral("csv")) {
        ok = PlotExporter::exportCsv(path, canvas->figureConfig(), canvas->evaluatedFigure(), &err);
    }

    if (!ok) {
        QMessageBox::warning(this, tr("Export Failed"), err);
    }
}

void PlotWorkspace::addTraceExpression(const QString &rawExpr) {
    const QString expr = rawExpr.trimmed();
    if (expr.isEmpty()) {
        return;
    }

    auto *canvas = activeCanvas();
    if (!canvas) {
        const auto *plot = selectedAnalysisPlot();
        const auto plotType =
            static_cast<PlotType>(m_newPlotTypeCombo->currentData().toInt());
        auto fig = PlotFigureConfig::createEmptyFigure(plotType, plot ? plot->plotName : QString(),
                                                       palette(), plot);
        addFigureTab(std::move(fig), plot);
        canvas = activeCanvas();
    }
    if (!canvas) {
        return;
    }

    auto &cfg = canvas->mutableFigureConfig();
    if (cfg.panes.isEmpty()) {
        cfg.panes.push_back(PlotPaneConfig{});
    }
    const int p = std::clamp(canvas->activePaneIndex(), 0, static_cast<int>(cfg.panes.size()) - 1);

    const auto *srcPlot = findPlotByName(cfg.effectiveSourcePlotName(p));
    if (!srcPlot && !m_dataset.plots.isEmpty()) {
        srcPlot = &m_dataset.plots.first();
    }
    if (srcPlot) {
        const auto check = ExpressionEngine::evaluate(
            *srcPlot, expr, cfg.effectiveXExpression(p), &m_dataset,
            &m_calcContext.variablesByLowerName);
        if (!check.valid) {
            QMessageBox::warning(this, tr("Invalid Expression"), check.error);
            return;
        }
    }

    TraceConfig tr;
    tr.id = PlotFigureConfig::generateId(QStringLiteral("tr"));
    tr.expression = expr;
    tr.color = PlotFigureConfig::defaultTraceColor(static_cast<int>(cfg.panes.at(p).traces.size()),
                                                   cfg.themePreset, palette());
    cfg.panes[p].traces.push_back(std::move(tr));

    canvas->reevaluate();
    canvas->setActiveTrace(p, static_cast<int>(cfg.panes.at(p).traces.size()) - 1);
    syncSidebarFromActiveCanvas();
}

void PlotWorkspace::onAddExpressionTrace() {
    const QString expr = m_expressionEdit->text().trimmed();
    if (expr.isEmpty()) {
        return;
    }
    addTraceExpression(expr);
    m_expressionEdit->clear();
}

void PlotWorkspace::onVectorDoubleClicked() {
    auto *item = m_vectorsList->currentItem();
    if (!item) {
        return;
    }
    const QString vecName = item->data(Qt::UserRole).toString();
    const bool isMeasVar = item->data(Qt::UserRole + 1).toBool();
    const QString expr =
        isMeasVar ? vecName : qualifyVectorForCanvas(vecName, selectedAnalysisPlot(), activeCanvas());
    // Manual KISS rule: plot the exact literal vector without auto-wrapping in dB()/phase().
    addTraceExpression(expr);
}

void PlotWorkspace::onVectorContextMenu(const QPoint &pos) {
    QListWidgetItem *item = m_vectorsList->itemAt(pos);
    if (!item) {
        return;
    }
    const QString vecName = item->data(Qt::UserRole).toString();
    const bool isMeasVar = item->data(Qt::UserRole + 1).toBool();
    const auto *plot = selectedAnalysisPlot();
    const QString qualified =
        isMeasVar ? vecName : qualifyVectorForCanvas(vecName, plot, activeCanvas());

    bool isComplexVec = false;
    if (isMeasVar) {
        const auto it = m_calcContext.variablesByLowerName.constFind(vecName.toLower());
        isComplexVec = (it != m_calcContext.variablesByLowerName.constEnd() && it->isComplex);
    } else if (plot) {
        isComplexVec = plot->isComplex;
    }

    QMenu menu(this);
    menu.addAction(
        isComplexVec ? tr("Plot %1 (|v| linear)").arg(qualified) : tr("Plot %1").arg(qualified),
        this, [this, qualified]() { addTraceExpression(qualified); });
    if (isComplexVec) {
        menu.addAction(tr("Plot dB(%1)").arg(qualified), this, [this, qualified]() {
            addTraceExpression(QStringLiteral("dB(%1)").arg(qualified));
        });
        menu.addAction(tr("Plot phase(%1)").arg(qualified), this, [this, qualified]() {
            addTraceExpression(QStringLiteral("phase(%1)").arg(qualified));
        });
        menu.addAction(tr("Plot real(%1)").arg(qualified), this, [this, qualified]() {
            addTraceExpression(QStringLiteral("real(%1)").arg(qualified));
        });
        menu.addAction(tr("Plot imag(%1)").arg(qualified), this, [this, qualified]() {
            addTraceExpression(QStringLiteral("imag(%1)").arg(qualified));
        });
    }
    if (activeCanvas() && !isMeasVar) {
        menu.addSeparator();
        menu.addAction(tr("Set as X Axis (%1)").arg(qualified), this, [this, qualified]() {
            m_xExprEdit->setText(qualified);
            onFigureMetaEdited();
        });
    }
    menu.exec(m_vectorsList->viewport()->mapToGlobal(pos));
}

void PlotWorkspace::onTabChanged(int /*index*/) {
    syncSidebarFromActiveCanvas();
}

void PlotWorkspace::onTabCloseRequested(int index) {
    if (QWidget *w = m_tabs->widget(index)) {
        m_tabs->removeTab(index);
        delete w;
    }
    syncSidebarFromActiveCanvas();
}

void PlotWorkspace::syncTraceStyleControls(const TraceConfig &tr) {
    m_traceExprEdit->setText(tr.expression);
    m_traceLabelEdit->setText(tr.label);
    m_traceColorBtn->setStyleSheet(traceColorButtonStyle(tr.color));
    m_traceWidthSpin->setValue(tr.lineWidth);
    m_traceLineStyleCombo->setCurrentIndex(
        std::max(0, m_traceLineStyleCombo->findData(static_cast<int>(tr.lineStyle))));
}

void PlotWorkspace::syncAxisRangeEdits(const PlotCanvasWidget *canvas) {
    if (!canvas) {
        return;
    }
    const bool prevSync = m_syncingUi;
    m_syncingUi = true;
    const auto &cfg = canvas->figureConfig();
    const auto &lay = canvas->lastLayout();
    const int p = std::clamp(canvas->activePaneIndex(), 0,
                             std::max(0, static_cast<int>(cfg.panes.size()) - 1));

    const auto &xAx = cfg.effectiveXAxis(p);
    m_xAutoCheck->setChecked(xAx.autoRange);
    const double xMin = xAx.autoRange ? lay.xMinForPane(p) : xAx.minVal;
    const double xMax = xAx.autoRange ? lay.xMaxForPane(p) : xAx.maxVal;
    m_xMinEdit->setText(formatAxisEditValue(xMin));
    m_xMaxEdit->setText(formatAxisEditValue(xMax));
    m_xMinEdit->setEnabled(!xAx.autoRange);
    m_xMaxEdit->setEnabled(!xAx.autoRange);

    if (p >= 0 && p < cfg.panes.size()) {
        const auto &yAx = cfg.panes.at(p).yAxis;
        m_yAutoCheck->setChecked(yAx.autoRange);
        double yMin = yAx.minVal;
        double yMax = yAx.maxVal;
        if (yAx.autoRange && p < lay.yRanges.size()) {
            yMin = lay.yRanges.at(p).first;
            yMax = lay.yRanges.at(p).second;
        }
        m_yMinEdit->setText(formatAxisEditValue(yMin));
        m_yMaxEdit->setText(formatAxisEditValue(yMax));
        m_yMinEdit->setEnabled(!yAx.autoRange);
        m_yMaxEdit->setEnabled(!yAx.autoRange);
    }
    m_syncingUi = prevSync;
}

void PlotWorkspace::onTraceSelectionChanged() {
    if (m_syncingUi) {
        return;
    }
    auto *canvas = activeCanvas();
    if (!canvas) {
        return;
    }
    const int p = canvas->activePaneIndex();
    const int t = m_tracesList->currentRow();
    if (t < 0) {
        return;
    }
    canvas->setActiveTrace(p, t);

    m_syncingUi = true;
    const auto &cfg = canvas->figureConfig();
    if (p >= 0 && p < cfg.panes.size() && t < cfg.panes.at(p).traces.size()) {
        syncTraceStyleControls(cfg.panes.at(p).traces.at(t));
    }
    m_syncingUi = false;
}

void PlotWorkspace::onTraceColorClicked() {
    auto *canvas = activeCanvas();
    if (!canvas) {
        return;
    }
    const int p = canvas->activePaneIndex();
    const int t = m_tracesList->currentRow();
    auto &cfg = canvas->mutableFigureConfig();
    if (p < 0 || p >= cfg.panes.size() || t < 0 || t >= cfg.panes.at(p).traces.size()) {
        return;
    }

    const QColor chosen =
        QColorDialog::getColor(cfg.panes.at(p).traces.at(t).color, this, tr("Select Trace Color"));
    if (!chosen.isValid()) {
        return;
    }
    cfg.panes[p].traces[t].color = chosen;
    m_traceColorBtn->setStyleSheet(traceColorButtonStyle(chosen));
    canvas->update();
}

void PlotWorkspace::onTraceStyleEdited() {
    if (m_syncingUi) {
        return;
    }
    auto *canvas = activeCanvas();
    if (!canvas) {
        return;
    }
    const int p = canvas->activePaneIndex();
    const int t = m_tracesList->currentRow();
    auto &cfg = canvas->mutableFigureConfig();
    if (p < 0 || p >= cfg.panes.size() || t < 0 || t >= cfg.panes.at(p).traces.size()) {
        return;
    }

    auto &tr = cfg.panes[p].traces[t];
    tr.lineWidth = m_traceWidthSpin->value();
    tr.lineStyle = static_cast<LineStyle>(m_traceLineStyleCombo->currentData().toInt());
    canvas->update();
}

void PlotWorkspace::onTraceMetaEdited() {
    if (m_syncingUi) {
        return;
    }
    auto *canvas = activeCanvas();
    if (!canvas) {
        return;
    }
    const int p = canvas->activePaneIndex();
    const int t = m_tracesList->currentRow();
    auto &cfg = canvas->mutableFigureConfig();
    if (p < 0 || p >= cfg.panes.size() || t < 0 || t >= cfg.panes.at(p).traces.size()) {
        return;
    }

    const QString newExpr = m_traceExprEdit->text().trimmed();
    const QString newLabel = m_traceLabelEdit->text().trimmed();
    auto &trace = cfg.panes[p].traces[t];
    if (newExpr.isEmpty()) {
        m_syncingUi = true;
        m_traceExprEdit->setText(trace.expression);
        m_syncingUi = false;
        return;
    }
    if (trace.expression == newExpr && trace.label == newLabel) {
        return;
    }

    const auto *srcPlot = findPlotByName(cfg.effectiveSourcePlotName(p));
    if (!srcPlot && !m_dataset.plots.isEmpty()) {
        srcPlot = &m_dataset.plots.first();
    }
    if (srcPlot && newExpr != trace.expression) {
        const auto check = ExpressionEngine::evaluate(
            *srcPlot, newExpr, cfg.effectiveXExpression(p), &m_dataset,
            &m_calcContext.variablesByLowerName);
        if (!check.valid) {
            QMessageBox::warning(this, tr("Invalid Expression"), check.error);
            m_syncingUi = true;
            m_traceExprEdit->setText(trace.expression);
            m_syncingUi = false;
            return;
        }
    }

    trace.expression = newExpr;
    trace.label = newLabel;
    canvas->reevaluate();
    syncSidebarFromActiveCanvas();
}

void PlotWorkspace::onRemoveSelectedTrace() {
    auto *canvas = activeCanvas();
    if (!canvas) {
        return;
    }
    const int p = canvas->activePaneIndex();
    const int t = m_tracesList->currentRow();
    auto &cfg = canvas->mutableFigureConfig();
    if (p < 0 || p >= cfg.panes.size() || t < 0 || t >= cfg.panes.at(p).traces.size()) {
        return;
    }
    cfg.panes[p].traces.removeAt(t);
    // Prune/shift persistent markers referencing removed or shifted traces on this pane
    for (int i = static_cast<int>(cfg.markers.size()) - 1; i >= 0; --i) {
        if (cfg.markers.at(i).paneIndex == p) {
            if (cfg.markers.at(i).traceIndex == t) {
                cfg.markers.removeAt(i);
            } else if (cfg.markers.at(i).traceIndex > t) {
                cfg.markers[i].traceIndex -= 1;
            }
        }
    }
    canvas->setActiveTrace(p, std::max(0, t - 1));
    canvas->reevaluate();
    syncSidebarFromActiveCanvas();
}

void PlotWorkspace::onFigureMetaEdited() {
    if (m_syncingUi) {
        return;
    }
    auto *canvas = activeCanvas();
    if (!canvas) {
        return;
    }
    auto &cfg = canvas->mutableFigureConfig();
    const int p = std::clamp(canvas->activePaneIndex(), 0,
                             std::max(0, static_cast<int>(cfg.panes.size()) - 1));

    const QString newTitle = m_figureTitleEdit->text().trimmed();
    const QString newXExpr = m_xExprEdit->text().trimmed();
    const QString newXLabel = m_xLabelEdit->text().trimmed();
    const QString newYLabel = m_yLabelEdit->text().trimmed();

    cfg.title = newTitle.isEmpty() ? tr("Plot") : newTitle;
    bool xExprChanged = false;
    if (p >= 0 && p < cfg.panes.size()) {
        auto &pane = cfg.panes[p];
        auto &xAx = cfg.mutableXAxis(p);
        xExprChanged = (pane.xExpression != newXExpr);
        pane.xExpression = newXExpr;
        xAx.label = newXLabel;
        if (xExprChanged) {
            xAx.unit.clear();
            xAx.autoRange = true;
            if (xAx.label.isEmpty() && !newXExpr.isEmpty()) {
                xAx.label = newXExpr;
            }
        }
        pane.yAxis.label = newYLabel;
        if (p == 0) {
            cfg.xExpression = pane.xExpression;
            cfg.xAxis = xAx;
        }
        if (cfg.panes.size() == 1) {
            pane.title = cfg.title;
            m_syncingUi = true;
            m_paneTitleEdit->setText(pane.title);
            if (p < m_paneSelectorCombo->count()) {
                m_paneSelectorCombo->setItemText(p, pane.title);
            }
            m_syncingUi = false;
        }
    }
    const int curIdx = m_tabs->currentIndex();
    if (curIdx >= 0) {
        m_tabs->setTabText(curIdx, cfg.title);
    }
    if (xExprChanged) {
        canvas->reevaluate();
    } else {
        canvas->update();
    }
}

void PlotWorkspace::onPaneTitleEdited() {
    if (m_syncingUi) {
        return;
    }
    auto *canvas = activeCanvas();
    if (!canvas) {
        return;
    }
    auto &cfg = canvas->mutableFigureConfig();
    const int p = std::clamp(canvas->activePaneIndex(), 0,
                             std::max(0, static_cast<int>(cfg.panes.size()) - 1));
    if (p < 0 || p >= cfg.panes.size()) {
        return;
    }

    const QString newPaneTitle = m_paneTitleEdit->text().trimmed();
    cfg.panes[p].title = newPaneTitle;

    const QString comboLabel =
        newPaneTitle.isEmpty() ? tr("Pane %1").arg(p + 1) : newPaneTitle;
    m_syncingUi = true;
    if (p < m_paneSelectorCombo->count()) {
        m_paneSelectorCombo->setItemText(p, comboLabel);
    }
    if (cfg.panes.size() == 1) {
        cfg.title = newPaneTitle.isEmpty() ? tr("Plot") : newPaneTitle;
        m_figureTitleEdit->setText(cfg.title);
        const int curIdx = m_tabs->currentIndex();
        if (curIdx >= 0) {
            m_tabs->setTabText(curIdx, cfg.title);
        }
    }
    m_syncingUi = false;
    canvas->update();
}

void PlotWorkspace::onTabSourceAnalysisChanged(int index) {
    if (m_syncingUi || index < 0) {
        return;
    }
    auto *canvas = activeCanvas();
    if (!canvas) {
        return;
    }
    const QString plotName = m_tabAnalysisCombo->itemData(index).toString();
    auto &cfg = canvas->mutableFigureConfig();
    const int p = std::clamp(canvas->activePaneIndex(), 0,
                             std::max(0, static_cast<int>(cfg.panes.size()) - 1));
    if (p < 0 || p >= cfg.panes.size()) {
        return;
    }

    auto &pane = cfg.panes[p];
    pane.sourcePlotName = plotName;
    auto &xAx = cfg.mutableXAxis(p);
    xAx.autoRange = true;
    pane.yAxis.autoRange = true;
    const auto *src = findPlotByName(plotName);
    if (src && pane.xExpression.isEmpty() && !src->vectors.isEmpty()) {
        xAx.label = src->vectors.first().name;
        xAx.unit = SiFormatter::inferUnitFromType(src->vectors.first().type);
    }
    if (p == 0) {
        cfg.sourcePlotName = plotName;
        cfg.xAxis = xAx;
        canvas->setSourcePlot(src);
    } else {
        canvas->reevaluate();
    }
    syncSidebarFromActiveCanvas();
}

void PlotWorkspace::onAxisSettingsEdited() {
    if (m_syncingUi) {
        return;
    }
    auto *canvas = activeCanvas();
    if (!canvas) {
        return;
    }
    auto &cfg = canvas->mutableFigureConfig();
    const int p = std::clamp(canvas->activePaneIndex(), 0,
                             std::max(0, static_cast<int>(cfg.panes.size()) - 1));
    if (p < 0 || p >= cfg.panes.size()) {
        return;
    }
    auto &xAx = cfg.mutableXAxis(p);
    const bool logChanged = (xAx.logScale != m_logXCheck->isChecked()) ||
                            (cfg.panes[p].yAxis.logScale != m_logYCheck->isChecked());
    xAx.logScale = m_logXCheck->isChecked();
    xAx.showMajorGrid = m_majorGridCheck->isChecked();
    xAx.showMinorGrid = m_minorGridCheck->isChecked();
    cfg.panes[p].yAxis.logScale = m_logYCheck->isChecked();
    cfg.panes[p].yAxis.showMajorGrid = m_majorGridCheck->isChecked();
    cfg.panes[p].yAxis.showMinorGrid = m_minorGridCheck->isChecked();
    cfg.panes[p].showLegend = m_legendCheck->isChecked();
    if (logChanged) {
        xAx.autoRange = true;
        cfg.panes[p].yAxis.autoRange = true;
    }
    if (p == 0) {
        cfg.xAxis = xAx;
    }
    canvas->update();
    syncAxisRangeEdits(canvas);
}

void PlotWorkspace::onAxisRangesEdited() {
    if (m_syncingUi) {
        return;
    }
    auto *canvas = activeCanvas();
    if (!canvas) {
        return;
    }
    auto &cfg = canvas->mutableFigureConfig();
    const int p = std::clamp(canvas->activePaneIndex(), 0,
                             std::max(0, static_cast<int>(cfg.panes.size()) - 1));
    if (p < 0 || p >= cfg.panes.size()) {
        return;
    }

    auto &xAx = cfg.mutableXAxis(p);
    const bool xAuto = m_xAutoCheck->isChecked();
    xAx.autoRange = xAuto;
    m_xMinEdit->setEnabled(!xAuto);
    m_xMaxEdit->setEnabled(!xAuto);
    if (!xAuto) {
        double lo = xAx.minVal;
        double hi = xAx.maxVal;
        if (parseAxisNumber(m_xMinEdit->text(), lo) && parseAxisNumber(m_xMaxEdit->text(), hi) &&
            hi > lo) {
            xAx.minVal = lo;
            xAx.maxVal = hi;
        }
    }
    if (p == 0) {
        cfg.xAxis = xAx;
    }

    auto &yAx = cfg.panes[p].yAxis;
    const bool yAuto = m_yAutoCheck->isChecked();
    yAx.autoRange = yAuto;
    m_yMinEdit->setEnabled(!yAuto);
    m_yMaxEdit->setEnabled(!yAuto);
    if (!yAuto) {
        double lo = yAx.minVal;
        double hi = yAx.maxVal;
        if (parseAxisNumber(m_yMinEdit->text(), lo) &&
            parseAxisNumber(m_yMaxEdit->text(), hi) && hi > lo) {
            yAx.minVal = lo;
            yAx.maxVal = hi;
        }
    }
    canvas->update();
    syncAxisRangeEdits(canvas);
}

void PlotWorkspace::syncSidebarFromActiveCanvas() {
    m_syncingUi = true;
    m_paneSelectorCombo->clear();
    m_tracesList->clear();

    auto *canvas = activeCanvas();
    if (!canvas) {
        m_cursorsBtn->setChecked(false);
        m_markerBtn->setChecked(false);
        m_cursorReadoutLabel->setVisible(false);
        m_traceExprEdit->clear();
        m_traceLabelEdit->clear();
        m_figureTitleEdit->clear();
        m_paneTitleEdit->clear();
        m_xExprEdit->clear();
        m_xLabelEdit->clear();
        m_yLabelEdit->clear();
        m_xMinEdit->clear();
        m_xMaxEdit->clear();
        m_yMinEdit->clear();
        m_yMaxEdit->clear();
        m_syncingUi = false;
        return;
    }

    const auto &cfg = canvas->figureConfig();
    m_cursorsBtn->setChecked(canvas->cursorsEnabled());
    m_markerBtn->setChecked(canvas->markerPlacementMode());
    m_presetCombo->setCurrentIndex(
        std::max(0, m_presetCombo->findData(static_cast<int>(cfg.themePreset))));

    m_figureTitleEdit->setText(cfg.title);

    for (int p = 0; p < cfg.panes.size(); ++p) {
        const QString title =
            cfg.panes.at(p).title.isEmpty() ? tr("Pane %1").arg(p + 1) : cfg.panes.at(p).title;
        m_paneSelectorCombo->addItem(title, p);
    }
    const int activePane =
        std::clamp(canvas->activePaneIndex(), 0, std::max(0, static_cast<int>(cfg.panes.size()) - 1));
    m_paneSelectorCombo->setCurrentIndex(activePane);

    if (activePane >= 0 && activePane < cfg.panes.size()) {
        const auto &pane = cfg.panes.at(activePane);
        const auto &xAx = cfg.effectiveXAxis(activePane);
        m_paneTitleEdit->setText(pane.title);
        m_xExprEdit->setText(cfg.effectiveXExpression(activePane));
        m_xLabelEdit->setText(xAx.label);
        m_yLabelEdit->setText(pane.yAxis.label);

        const int paneSrcIdx =
            m_tabAnalysisCombo->findData(cfg.effectiveSourcePlotName(activePane));
        if (paneSrcIdx >= 0) {
            m_tabAnalysisCombo->setCurrentIndex(paneSrcIdx);
        }

        for (const auto &tr : pane.traces) {
            auto *item = new QListWidgetItem(tr.displayLabel(), m_tracesList);
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setCheckState(tr.visible ? Qt::Checked : Qt::Unchecked);
        }
        const int activeTr = std::clamp(
            canvas->activeTraceIndex(), 0, std::max(0, static_cast<int>(pane.traces.size()) - 1));
        if (activeTr < m_tracesList->count()) {
            m_tracesList->setCurrentRow(activeTr);
            syncTraceStyleControls(pane.traces.at(activeTr));
        } else {
            m_traceExprEdit->clear();
            m_traceLabelEdit->clear();
        }

        m_logXCheck->setChecked(xAx.logScale);
        m_logYCheck->setChecked(pane.yAxis.logScale);
        m_majorGridCheck->setChecked(pane.yAxis.showMajorGrid);
        m_minorGridCheck->setChecked(pane.yAxis.showMinorGrid);
        m_legendCheck->setChecked(pane.showLegend);
    }

    syncAxisRangeEdits(canvas);
    m_syncingUi = false;

    const auto cr = canvas->currentCursorReadout();
    updateReadoutLabels(cr, canvas->currentActiveTraceStats(), cr.xUnit, cr.yUnit, cr.traceLabel);
}

void PlotWorkspace::updateReadoutLabels(const CursorReadout &cr,
                                        const TraceStats &stats,
                                        const QString &xUnit,
                                        const QString &yUnit,
                                        const QString &traceLabel) {
    m_cursorReadoutLabel->setVisible(cr.enabled);
    if (cr.enabled) {
        const QString c1Str =
            cr.valid1
                ? QStringLiteral("C1(%1, %2)")
                      .arg(SiFormatter::format(cr.x1, xUnit), SiFormatter::format(cr.y1, yUnit))
                : QStringLiteral("C1(--)");
        const QString c2Str =
            cr.valid2
                ? QStringLiteral("C2(%1, %2)")
                      .arg(SiFormatter::format(cr.x2, xUnit), SiFormatter::format(cr.y2, yUnit))
                : QStringLiteral("C2(--)");
        const QString invUnit =
            (xUnit == QStringLiteral("s")) ? QStringLiteral("Hz") : QString();
        const QString cursorText =
            QStringLiteral("%1  |  %2  |  ΔX: %3 (1/ΔX: %4)  |  ΔY: %5")
                .arg(c1Str, c2Str, SiFormatter::format(cr.dx, xUnit),
                     SiFormatter::format(cr.invDx, invUnit), SiFormatter::format(cr.dy, yUnit));
        m_cursorReadoutLabel->setText(cursorText);
        m_cursorReadoutLabel->setToolTip(cursorText);
    }

    if (!m_statsBtn->isChecked()) {
        m_statsReadoutLabel->setVisible(false);
        return;
    }

    m_statsReadoutLabel->setVisible(true);
    if (!stats.valid) {
        m_statsReadoutLabel->setText(tr("No active trace data."));
        m_statsReadoutLabel->setToolTip(QString());
        return;
    }

    QStringList parts;
    if (m_statMinAct && m_statMinAct->isChecked()) {
        parts << QStringLiteral("Min: %1").arg(SiFormatter::format(stats.minVal, yUnit));
    }
    if (m_statMaxAct && m_statMaxAct->isChecked()) {
        parts << QStringLiteral("Max: %1").arg(SiFormatter::format(stats.maxVal, yUnit));
    }
    if (m_statVppAct && m_statVppAct->isChecked()) {
        parts << QStringLiteral("Vpp: %1").arg(SiFormatter::format(stats.peakToPeak, yUnit));
    }
    if (m_statMeanAct && m_statMeanAct->isChecked()) {
        parts << QStringLiteral("Mean: %1").arg(SiFormatter::format(stats.mean, yUnit));
    }
    if (m_statRmsAct && m_statRmsAct->isChecked()) {
        parts << QStringLiteral("RMS: %1").arg(SiFormatter::format(stats.rms, yUnit));
    }
    if (m_statCutoffAct && m_statCutoffAct->isChecked() && stats.hasCutoff3dB) {
        parts << QStringLiteral("f(-3dB): %1")
                     .arg(SiFormatter::format(stats.cutoff3dBFreq, xUnit));
    }

    const QString summary = parts.isEmpty()
                                ? tr("[%1] Select metrics from the Stats menu.").arg(traceLabel)
                                : QStringLiteral("[%1]  %2").arg(traceLabel, parts.join(QStringLiteral("  ")));
    m_statsReadoutLabel->setText(summary);
    m_statsReadoutLabel->setToolTip(summary);
}

} // namespace qucsse::plotting
