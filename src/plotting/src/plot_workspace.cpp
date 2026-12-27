#include "qucsse/plotting/plot_workspace.h"

#include "qucsse/plotting/plot_exporter.h"
#include "qucsse/plotting/plot_serializer.h"
#include "qucsse/plotting/result_table_widget.h"
#include "qucsse/plotting/si_formatter.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFontDatabase>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QTabWidget>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

namespace qucsse::plotting {

PlotWorkspace::PlotWorkspace(QWidget *parent) : QWidget(parent) {
    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(4, 4, 4, 4);
    rootLayout->setSpacing(4);

    // Top compact toolbar
    auto *toolbar = new QToolBar(this);
    toolbar->setIconSize(QSize(16, 16));
    toolbar->setMinimumWidth(0);
    toolbar->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);

    toolbar->addWidget(new QLabel(tr(" Analysis: "), this));
    m_analysisCombo = new QComboBox(this);
    m_analysisCombo->setMinimumWidth(145);
    connect(m_analysisCombo, qOverload<int>(&QComboBox::currentIndexChanged), this,
            &PlotWorkspace::onAnalysisSelectionChanged);
    toolbar->addWidget(m_analysisCombo);

    auto addThemedAction = [&](const QString &iconName, const QString &text, auto slot) {
        QAction *act = toolbar->addAction(QIcon::fromTheme(iconName), text, this, slot);
        act->setProperty("qucsse_icon_name", iconName);
        return act;
    };

    toolbar->addSeparator();
    addThemedAction(QStringLiteral("tab-new"), tr("+ Plot"), &PlotWorkspace::onNewPlotTab);
    addThemedAction(QStringLiteral("office-chart-line"), tr("+ Bode"), &PlotWorkspace::onNewBodeTab);
    toolbar->addAction(tr("+ Polar"), this, &PlotWorkspace::onNewPolarTab);
    toolbar->addAction(tr("+ Smith"), this, &PlotWorkspace::onNewSmithTab);
    toolbar->addAction(tr("+ FFT"), this, &PlotWorkspace::onNewFftTab);
    addThemedAction(QStringLiteral("view-form-table"), tr("+ Table"), &PlotWorkspace::onNewTableTab);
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

    rootLayout->addWidget(toolbar);

    // Main horizontal splitter: scrollable sidebar (left) + plot tabs (right)
    auto *splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setChildrenCollapsible(false);

    m_sidebarScroll = new QScrollArea(splitter);
    m_sidebarScroll->setWidgetResizable(true);
    m_sidebarScroll->setFrameShape(QFrame::NoFrame);
    m_sidebarScroll->setMinimumWidth(200);

    auto *sidebar = new QWidget(m_sidebarScroll);
    auto *sideLayout = new QVBoxLayout(sidebar);
    sideLayout->setContentsMargins(2, 2, 2, 2);
    sideLayout->setSpacing(6);

    // Vectors & Expression box
    auto *vecGroup = new QGroupBox(tr("Vectors && Expressions"), sidebar);
    auto *vecLayout = new QVBoxLayout(vecGroup);
    vecLayout->setContentsMargins(6, 6, 6, 6);
    vecLayout->setSpacing(4);

    m_vectorsList = new QListWidget(vecGroup);
    m_vectorsList->setMaximumHeight(110);
    m_vectorsList->setToolTip(tr("Double-click a vector to plot it in the active pane."));
    connect(m_vectorsList, &QListWidget::itemDoubleClicked, this,
            &PlotWorkspace::onVectorDoubleClicked);
    vecLayout->addWidget(m_vectorsList);

    auto *exprRow = new QHBoxLayout();
    m_expressionEdit = new QLineEdit(vecGroup);
    m_expressionEdit->setPlaceholderText(QStringLiteral("dB(v(out)/v(in)), v(in)-v(out)..."));
    connect(m_expressionEdit, &QLineEdit::returnPressed, this,
            &PlotWorkspace::onAddExpressionTrace);
    auto *addExprBtn = new QPushButton(tr("Add"), vecGroup);
    connect(addExprBtn, &QPushButton::clicked, this, &PlotWorkspace::onAddExpressionTrace);
    exprRow->addWidget(m_expressionEdit, 1);
    exprRow->addWidget(addExprBtn);
    vecLayout->addLayout(exprRow);

    sideLayout->addWidget(vecGroup);

    // Active pane & traces customization box
    auto *tracesGroup = new QGroupBox(tr("Pane Traces && Style"), sidebar);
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
    m_tracesList->setMaximumHeight(110);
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

    auto *styleGrid = new QFormLayout();
    styleGrid->setSpacing(4);

    auto *colorRow = new QHBoxLayout();
    m_traceColorBtn = new QPushButton(tr("Color"), tracesGroup);
    connect(m_traceColorBtn, &QPushButton::clicked, this, &PlotWorkspace::onTraceColorClicked);

    m_traceWidthSpin = new QDoubleSpinBox(tracesGroup);
    m_traceWidthSpin->setRange(0.5, 6.0);
    m_traceWidthSpin->setSingleStep(0.5);
    m_traceWidthSpin->setValue(2.0);
    m_traceWidthSpin->setSuffix(QStringLiteral(" px"));
    connect(m_traceWidthSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            &PlotWorkspace::onTraceStyleEdited);

    auto *removeTraceBtn = new QPushButton(tr("Remove"), tracesGroup);
    connect(removeTraceBtn, &QPushButton::clicked, this, &PlotWorkspace::onRemoveSelectedTrace);

    colorRow->addWidget(m_traceColorBtn);
    colorRow->addWidget(m_traceWidthSpin);
    colorRow->addWidget(removeTraceBtn);
    styleGrid->addRow(tr("Line:"), colorRow);

    auto *styleRow = new QHBoxLayout();
    m_traceLineStyleCombo = new QComboBox(tracesGroup);
    m_traceLineStyleCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_traceLineStyleCombo->setMinimumContentsLength(6);
    m_traceLineStyleCombo->addItem(tr("Solid"), static_cast<int>(LineStyle::Solid));
    m_traceLineStyleCombo->addItem(tr("Dash"), static_cast<int>(LineStyle::Dash));
    m_traceLineStyleCombo->addItem(tr("Dot"), static_cast<int>(LineStyle::Dot));
    m_traceLineStyleCombo->addItem(tr("DashDot"), static_cast<int>(LineStyle::DashDot));
    connect(m_traceLineStyleCombo, qOverload<int>(&QComboBox::currentIndexChanged), this,
            &PlotWorkspace::onTraceStyleEdited);

    m_traceMarkerCombo = new QComboBox(tracesGroup);
    m_traceMarkerCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_traceMarkerCombo->setMinimumContentsLength(6);
    m_traceMarkerCombo->addItem(tr("No Marker"), static_cast<int>(MarkerStyle::None));
    m_traceMarkerCombo->addItem(tr("Circle"), static_cast<int>(MarkerStyle::Circle));
    m_traceMarkerCombo->addItem(tr("Square"), static_cast<int>(MarkerStyle::Square));
    m_traceMarkerCombo->addItem(tr("Diamond"), static_cast<int>(MarkerStyle::Diamond));
    m_traceMarkerCombo->addItem(tr("Cross"), static_cast<int>(MarkerStyle::Cross));
    connect(m_traceMarkerCombo, qOverload<int>(&QComboBox::currentIndexChanged), this,
            &PlotWorkspace::onTraceStyleEdited);

    styleRow->addWidget(m_traceLineStyleCombo);
    styleRow->addWidget(m_traceMarkerCombo);
    styleGrid->addRow(tr("Style:"), styleRow);

    tracesLayout->addLayout(styleGrid);

    // Axis options row
    auto *axisRow1 = new QHBoxLayout();
    m_logXCheck = new QCheckBox(tr("Log X"), tracesGroup);
    m_logYCheck = new QCheckBox(tr("Log Y"), tracesGroup);
    m_legendCheck = new QCheckBox(tr("Legend"), tracesGroup);
    axisRow1->addWidget(m_logXCheck);
    axisRow1->addWidget(m_logYCheck);
    axisRow1->addWidget(m_legendCheck);
    tracesLayout->addLayout(axisRow1);

    auto *axisRow2 = new QHBoxLayout();
    m_majorGridCheck = new QCheckBox(tr("Major Grid"), tracesGroup);
    m_minorGridCheck = new QCheckBox(tr("Minor Grid"), tracesGroup);
    axisRow2->addWidget(m_majorGridCheck);
    axisRow2->addWidget(m_minorGridCheck);
    tracesLayout->addLayout(axisRow2);

    connect(m_logXCheck, &QCheckBox::toggled, this, &PlotWorkspace::onAxisSettingsEdited);
    connect(m_logYCheck, &QCheckBox::toggled, this, &PlotWorkspace::onAxisSettingsEdited);
    connect(m_majorGridCheck, &QCheckBox::toggled, this, &PlotWorkspace::onAxisSettingsEdited);
    connect(m_minorGridCheck, &QCheckBox::toggled, this, &PlotWorkspace::onAxisSettingsEdited);
    connect(m_legendCheck, &QCheckBox::toggled, this, &PlotWorkspace::onAxisSettingsEdited);

    sideLayout->addWidget(tracesGroup, 1);

    // Right side: Tabs + live cursor & measurement readout bar
    auto *rightContainer = new QWidget(splitter);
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

    const QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    m_cursorReadoutLabel = new QLabel(rightContainer);
    m_cursorReadoutLabel->setFont(mono);
    m_cursorReadoutLabel->setWordWrap(true);
    m_cursorReadoutLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
    m_cursorReadoutLabel->setMinimumWidth(0);
    m_cursorReadoutLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_cursorReadoutLabel->setContentsMargins(4, 1, 4, 1);
    m_cursorReadoutLabel->setVisible(false);
    rightLayout->addWidget(m_cursorReadoutLabel);

    m_statsReadoutLabel = new QLabel(
        tr("Run NGSpice (F5) to populate interactive plots, Bode curves, cursors, and measurements."),
        rightContainer);
    m_statsReadoutLabel->setFont(mono);
    m_statsReadoutLabel->setWordWrap(true);
    m_statsReadoutLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Minimum);
    m_statsReadoutLabel->setMinimumWidth(0);
    m_statsReadoutLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_statsReadoutLabel->setContentsMargins(4, 1, 4, 2);
    rightLayout->addWidget(m_statsReadoutLabel);

    m_sidebarScroll->setWidget(sidebar);

    splitter->addWidget(m_sidebarScroll);
    splitter->addWidget(rightContainer);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({310, 770});

    rootLayout->addWidget(splitter, 1);
    setMinimumHeight(140);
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

void PlotWorkspace::setEquationBlocks(const QList<core::CodeBlockInstance> &codeBlocks) {
    m_equationBlocks = codeBlocks;
    m_calcContext = CalculationEngine::evaluateEquations(m_dataset, m_equationBlocks);
    refreshVectorsList();
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (auto *c = qobject_cast<PlotCanvasWidget *>(m_tabs->widget(i))) {
            c->setEvaluationContext(&m_dataset, &m_calcContext.variablesByLowerName);
        } else if (auto *rt = qobject_cast<ResultTableTabWidget *>(m_tabs->widget(i))) {
            rt->refresh(m_dataset, m_calcContext);
        }
    }
}

void PlotWorkspace::setDataset(const simulation::SimulationDataset &dataset) {
    m_dataset = dataset;
    m_calcContext = CalculationEngine::evaluateEquations(m_dataset, m_equationBlocks);

    m_syncingUi = true;
    m_analysisCombo->clear();
    for (int i = 0; i < m_dataset.plots.size(); ++i) {
        const auto &p = m_dataset.plots.at(i);
        const QString name =
            p.plotName.isEmpty() ? tr("Plot %1").arg(i + 1) : p.plotName;
        m_analysisCombo->addItem(name, i);
    }
    m_syncingUi = false;

    refreshVectorsList();

    if (m_dataset.plots.isEmpty()) {
        for (int i = 0; i < m_tabs->count(); ++i) {
            if (auto *c = qobject_cast<PlotCanvasWidget *>(m_tabs->widget(i))) {
                c->setSourcePlot(nullptr);
            } else if (auto *rt = qobject_cast<ResultTableTabWidget *>(m_tabs->widget(i))) {
                rt->refresh(m_dataset, m_calcContext);
            }
        }
        return;
    }

    if (m_tabs->count() == 0) {
        // Auto-create starter figures for every analysis in the dataset (e.g. AC Bode + Transient)
        for (const auto &plot : m_dataset.plots) {
            auto fig = PlotFigureConfig::createDefaultForPlot(plot, palette());
            addFigureTab(std::move(fig), &plot);
        }
    } else {
        // Re-evaluate all existing user tabs against the newly simulated dataset
        for (int i = 0; i < m_tabs->count(); ++i) {
            if (auto *c = qobject_cast<PlotCanvasWidget *>(m_tabs->widget(i))) {
                const auto *src = findPlotByName(c->figureConfig().sourcePlotName);
                if (!src && !m_dataset.plots.isEmpty()) {
                    src = &m_dataset.plots.first();
                }
                c->setEvaluationContext(&m_dataset, &m_calcContext.variablesByLowerName);
                c->setSourcePlot(src);
            } else if (auto *rt = qobject_cast<ResultTableTabWidget *>(m_tabs->widget(i))) {
                rt->refresh(m_dataset, m_calcContext);
            }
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
    canvas->setFigureConfig(std::move(config));
    canvas->setEvaluationContext(&m_dataset, &m_calcContext.variablesByLowerName);
    canvas->setSourcePlot(sourcePlot);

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

    const int tabIdx = m_tabs->addTab(canvas, canvas->figureConfig().title);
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
        }
    }
    for (const auto &ov : m_calcContext.orderedVariables) {
        auto *item = new QListWidgetItem(
            QStringLiteral("%1  [eq]").arg(ov.name), m_vectorsList);
        item->setData(Qt::UserRole, ov.name);
    }
}

void PlotWorkspace::onNewTableTab() {
    auto *tab = new ResultTableTabWidget(m_tabs);
    core::ResultTableInstance cfg;
    cfg.id = core::SchematicDocument::generateId(QStringLiteral("table"));
    cfg.title = tr("Calculations");
    cfg.complexFormat = core::ComplexFormat::Both;
    cfg.precision = 4;
    tab->setTableConfig(cfg);
    tab->refresh(m_dataset, m_calcContext);
    connect(tab, &ResultTableTabWidget::embedTableRequested, this,
            &PlotWorkspace::embedResultTableRequested);

    const int idx = m_tabs->addTab(tab, cfg.title);
    m_tabs->setCurrentIndex(idx);
}

void PlotWorkspace::onAnalysisSelectionChanged(int /*index*/) {
    if (m_syncingUi) {
        return;
    }
    refreshVectorsList();
}

void PlotWorkspace::onNewPlotTab() {
    const auto *plot = selectedAnalysisPlot();
    if (!plot) {
        return;
    }
    auto fig = PlotFigureConfig::createDefaultForPlot(*plot, palette());
    addFigureTab(std::move(fig), plot);
    syncSidebarFromActiveCanvas();
}

void PlotWorkspace::onNewBodeTab() {
    const simulation::SimulationPlot *acPlot = nullptr;
    if (const auto *sel = selectedAnalysisPlot(); sel && sel->isComplex) {
        acPlot = sel;
    } else {
        for (const auto &p : m_dataset.plots) {
            if (p.isComplex) {
                acPlot = &p;
                break;
            }
        }
    }

    if (!acPlot) {
        QMessageBox::information(
            this, tr("No AC Analysis"),
            tr("Run a simulation with an .ac directive first to create a Bode plot."));
        return;
    }

    QString target = m_expressionEdit->text().trimmed();
    if (target.isEmpty()) {
        if (auto *item = m_vectorsList->currentItem()) {
            target = item->data(Qt::UserRole).toString();
        }
    }
    if (target.isEmpty()) {
        target = acPlot->findVector(QStringLiteral("v(out)"))
                     ? QStringLiteral("v(out)")
                     : (acPlot->vectors.size() > 1 ? acPlot->vectors.at(1).name
                                                   : QStringLiteral("v(out)"));
    }

    auto fig = PlotFigureConfig::createBodeFigure(*acPlot, target, palette());
    addFigureTab(std::move(fig), acPlot);
    syncSidebarFromActiveCanvas();
}

void PlotWorkspace::onNewPolarTab() {
    const simulation::SimulationPlot *acPlot = nullptr;
    if (const auto *sel = selectedAnalysisPlot(); sel && sel->isComplex) {
        acPlot = sel;
    } else {
        for (const auto &p : m_dataset.plots) {
            if (p.isComplex) {
                acPlot = &p;
                break;
            }
        }
    }
    if (!acPlot) {
        QMessageBox::information(this, tr("No AC Analysis"),
                                 tr("Run a simulation with an .ac directive to create a Polar plot."));
        return;
    }

    QString target = m_expressionEdit->text().trimmed();
    if (target.isEmpty()) {
        if (auto *item = m_vectorsList->currentItem()) {
            target = item->data(Qt::UserRole).toString();
        }
    }
    if (target.isEmpty()) {
        target = acPlot->findVector(QStringLiteral("v(out)")) ? QStringLiteral("v(out)")
                                                              : acPlot->vectors.last().name;
    }

    auto fig = PlotFigureConfig::createPolarFigure(*acPlot, target, palette());
    addFigureTab(std::move(fig), acPlot);
    syncSidebarFromActiveCanvas();
}

void PlotWorkspace::onNewSmithTab() {
    const simulation::SimulationPlot *acPlot = nullptr;
    if (const auto *sel = selectedAnalysisPlot(); sel && sel->isComplex) {
        acPlot = sel;
    } else {
        for (const auto &p : m_dataset.plots) {
            if (p.isComplex) {
                acPlot = &p;
                break;
            }
        }
    }
    if (!acPlot) {
        QMessageBox::information(
            this, tr("No AC Analysis"),
            tr("Run a simulation with an .ac directive to create a Smith Chart."));
        return;
    }

    QString target = m_expressionEdit->text().trimmed();
    if (target.isEmpty()) {
        if (auto *item = m_vectorsList->currentItem()) {
            target = item->data(Qt::UserRole).toString();
        }
    }
    if (target.isEmpty()) {
        target = acPlot->findVector(QStringLiteral("v(out)")) ? QStringLiteral("v(out)")
                                                              : acPlot->vectors.last().name;
    }

    auto fig = PlotFigureConfig::createSmithFigure(*acPlot, target, palette(), 50.0);
    addFigureTab(std::move(fig), acPlot);
    syncSidebarFromActiveCanvas();
}

void PlotWorkspace::onNewFftTab() {
    const simulation::SimulationPlot *tranPlot = nullptr;
    if (const auto *sel = selectedAnalysisPlot(); sel && !sel->isComplex) {
        tranPlot = sel;
    } else {
        for (const auto &p : m_dataset.plots) {
            if (!p.isComplex) {
                tranPlot = &p;
                break;
            }
        }
    }
    if (!tranPlot) {
        QMessageBox::information(
            this, tr("No Transient Analysis"),
            tr("Run a simulation with a .tran directive first to compute an FFT spectrum."));
        return;
    }

    QString target = m_expressionEdit->text().trimmed();
    if (target.isEmpty()) {
        if (auto *item = m_vectorsList->currentItem()) {
            target = item->data(Qt::UserRole).toString();
        }
    }
    if (target.isEmpty()) {
        target = tranPlot->findVector(QStringLiteral("v(out)")) ? QStringLiteral("v(out)")
                                                                : tranPlot->vectors.last().name;
    }

    auto fig = PlotFigureConfig::createFftFigure(*tranPlot, target, palette());
    addFigureTab(std::move(fig), tranPlot);
    syncSidebarFromActiveCanvas();
}

void PlotWorkspace::onEmbedActivePlot() {
    auto *canvas = activeCanvas();
    if (!canvas) {
        QMessageBox::information(this, tr("No Active Plot"),
                                 tr("Open or generate a plot tab first to embed it on the schematic."));
        return;
    }
    emit embedFigureRequested(PlotSerializer::toJson(canvas->figureConfig()));
}

bool PlotWorkspace::probeNet(const QString &netName) {
    if (m_dataset.plots.isEmpty() || netName.trimmed().isEmpty()) {
        return false;
    }
    const QString vecExpr = QStringLiteral("v(%1)").arg(netName.trimmed());

    auto *canvas = activeCanvas();
    if (!canvas) {
        const auto *plot = selectedAnalysisPlot();
        if (!plot) {
            plot = &m_dataset.plots.first();
        }
        auto fig = PlotFigureConfig::createDefaultForPlot(*plot, palette(), {vecExpr});
        addFigureTab(std::move(fig), plot);
        syncSidebarFromActiveCanvas();
        return true;
    }

    auto &cfg = canvas->mutableFigureConfig();
    const auto *srcPlot = findPlotByName(cfg.sourcePlotName);
    if (!srcPlot) {
        srcPlot = &m_dataset.plots.first();
    }
    if (!srcPlot->findVector(vecExpr)) {
        return false;
    }

    if (cfg.isBodeCoupled && cfg.panes.size() >= 2) {
        const QString dbExpr = QStringLiteral("dB(%1)").arg(vecExpr);
        const QString phExpr = QStringLiteral("phase(%1)").arg(vecExpr);
        const int idx0 = static_cast<int>(cfg.panes[0].traces.size());
        const int idx1 = static_cast<int>(cfg.panes[1].traces.size());

        TraceConfig tMag;
        tMag.id = PlotFigureConfig::generateId(QStringLiteral("tr"));
        tMag.expression = dbExpr;
        tMag.color = PlotFigureConfig::defaultTraceColor(idx0, cfg.themePreset, palette());
        cfg.panes[0].traces.push_back(std::move(tMag));

        TraceConfig tPh;
        tPh.id = PlotFigureConfig::generateId(QStringLiteral("tr"));
        tPh.expression = phExpr;
        tPh.color = PlotFigureConfig::defaultTraceColor(idx1, cfg.themePreset, palette());
        cfg.panes[1].traces.push_back(std::move(tPh));

        canvas->reevaluate();
        syncSidebarFromActiveCanvas();
        return true;
    }

    const int p = std::clamp(canvas->activePaneIndex(), 0,
                             std::max(0, static_cast<int>(cfg.panes.size()) - 1));
    if (cfg.panes.isEmpty()) {
        cfg.panes.push_back(PlotPaneConfig{});
    }
    TraceConfig tr;
    tr.id = PlotFigureConfig::generateId(QStringLiteral("tr"));
    tr.expression =
        (srcPlot->isComplex && cfg.plotType == PlotType::Cartesian)
            ? QStringLiteral("dB(%1)").arg(vecExpr)
            : vecExpr;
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
    const QString curExpr = QStringLiteral("i(%1)").arg(designator.trimmed().toLower());
    auto *canvas = activeCanvas();
    const auto *srcPlot = canvas ? findPlotByName(canvas->figureConfig().sourcePlotName)
                                 : selectedAnalysisPlot();
    if (!srcPlot && !m_dataset.plots.isEmpty()) {
        srcPlot = &m_dataset.plots.first();
    }
    if (!srcPlot || !srcPlot->findVector(curExpr)) {
        return false;
    }

    m_expressionEdit->setText(curExpr);
    onAddExpressionTrace();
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
    PlotPaneConfig pane;
    pane.title = tr("Pane %1").arg(cfg.panes.size() + 1);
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

    // Refresh default trace colors to match the selected preset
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
                                 tr("Run a simulation and open a plot tab first."));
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

void PlotWorkspace::onAddExpressionTrace() {
    auto *canvas = activeCanvas();
    const QString expr = m_expressionEdit->text().trimmed();
    if (expr.isEmpty()) {
        return;
    }

    if (!canvas) {
        const auto *plot = selectedAnalysisPlot();
        if (!plot) {
            return;
        }
        auto fig = PlotFigureConfig::createDefaultForPlot(*plot, palette(), {expr});
        addFigureTab(std::move(fig), plot);
        m_expressionEdit->clear();
        syncSidebarFromActiveCanvas();
        return;
    }

    auto &cfg = canvas->mutableFigureConfig();
    if (cfg.panes.isEmpty()) {
        cfg.panes.push_back(PlotPaneConfig{});
    }
    const int p = std::clamp(canvas->activePaneIndex(), 0, static_cast<int>(cfg.panes.size()) - 1);

    // Validate expression before adding
    const auto *srcPlot = findPlotByName(cfg.sourcePlotName);
    if (srcPlot) {
        const auto check = ExpressionEngine::evaluate(*srcPlot, expr, cfg.xExpression);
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
    m_expressionEdit->clear();
    syncSidebarFromActiveCanvas();
}

void PlotWorkspace::onVectorDoubleClicked() {
    auto *item = m_vectorsList->currentItem();
    if (!item) {
        return;
    }
    QString expr = item->data(Qt::UserRole).toString();
    if (const auto *plot = selectedAnalysisPlot(); plot && plot->isComplex) {
        if (auto *c = activeCanvas(); c && c->figureConfig().isBodeCoupled &&
                                      c->activePaneIndex() == 1) {
            expr = QStringLiteral("phase(%1)").arg(expr);
        } else {
            expr = QStringLiteral("dB(%1)").arg(expr);
        }
    }
    m_expressionEdit->setText(expr);
    onAddExpressionTrace();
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
        const auto &tr = cfg.panes.at(p).traces.at(t);
        m_traceColorBtn->setStyleSheet(
            QStringLiteral("background-color: %1;").arg(tr.color.name()));
        m_traceWidthSpin->setValue(tr.lineWidth);
        m_traceLineStyleCombo->setCurrentIndex(
            std::max(0, m_traceLineStyleCombo->findData(static_cast<int>(tr.lineStyle))));
        m_traceMarkerCombo->setCurrentIndex(
            std::max(0, m_traceMarkerCombo->findData(static_cast<int>(tr.markerStyle))));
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
    m_traceColorBtn->setStyleSheet(QStringLiteral("background-color: %1;").arg(chosen.name()));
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
    tr.markerStyle = static_cast<MarkerStyle>(m_traceMarkerCombo->currentData().toInt());
    canvas->update();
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
    canvas->setActiveTrace(p, std::max(0, t - 1));
    canvas->reevaluate();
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
    const int p = canvas->activePaneIndex();
    cfg.xAxis.logScale = m_logXCheck->isChecked();
    cfg.xAxis.showMajorGrid = m_majorGridCheck->isChecked();
    cfg.xAxis.showMinorGrid = m_minorGridCheck->isChecked();
    if (p >= 0 && p < cfg.panes.size()) {
        cfg.panes[p].yAxis.logScale = m_logYCheck->isChecked();
        cfg.panes[p].yAxis.showMajorGrid = m_majorGridCheck->isChecked();
        cfg.panes[p].yAxis.showMinorGrid = m_minorGridCheck->isChecked();
        cfg.panes[p].showLegend = m_legendCheck->isChecked();
    }
    canvas->autoscaleAll();
}

void PlotWorkspace::syncSidebarFromActiveCanvas() {
    m_syncingUi = true;
    m_paneSelectorCombo->clear();
    m_tracesList->clear();

    auto *canvas = activeCanvas();
    if (!canvas) {
        m_cursorsBtn->setChecked(false);
        m_cursorReadoutLabel->setVisible(false);
        m_syncingUi = false;
        return;
    }

    const auto &cfg = canvas->figureConfig();
    m_cursorsBtn->setChecked(canvas->cursorsEnabled());
    m_presetCombo->setCurrentIndex(
        std::max(0, m_presetCombo->findData(static_cast<int>(cfg.themePreset))));

    // Sync analysis dropdown to the active tab's source plot
    for (int i = 0; i < m_dataset.plots.size(); ++i) {
        if (m_dataset.plots.at(i).plotName.compare(cfg.sourcePlotName, Qt::CaseInsensitive) == 0) {
            m_analysisCombo->setCurrentIndex(i);
            refreshVectorsList();
            break;
        }
    }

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
        for (const auto &tr : pane.traces) {
            auto *item = new QListWidgetItem(tr.displayLabel(), m_tracesList);
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setCheckState(tr.visible ? Qt::Checked : Qt::Unchecked);
        }
        const int activeTr = std::clamp(
            canvas->activeTraceIndex(), 0, std::max(0, static_cast<int>(pane.traces.size()) - 1));
        if (activeTr < m_tracesList->count()) {
            m_tracesList->setCurrentRow(activeTr);
            const auto &tr = pane.traces.at(activeTr);
            m_traceColorBtn->setStyleSheet(
                QStringLiteral("background-color: %1;").arg(tr.color.name()));
            m_traceWidthSpin->setValue(tr.lineWidth);
            m_traceLineStyleCombo->setCurrentIndex(
                std::max(0, m_traceLineStyleCombo->findData(static_cast<int>(tr.lineStyle))));
            m_traceMarkerCombo->setCurrentIndex(
                std::max(0, m_traceMarkerCombo->findData(static_cast<int>(tr.markerStyle))));
        }

        m_logXCheck->setChecked(cfg.xAxis.logScale);
        m_logYCheck->setChecked(pane.yAxis.logScale);
        m_majorGridCheck->setChecked(pane.yAxis.showMajorGrid);
        m_minorGridCheck->setChecked(pane.yAxis.showMinorGrid);
        m_legendCheck->setChecked(pane.showLegend);
    }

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

    if (!stats.valid) {
        m_statsReadoutLabel->setText(tr("No active trace data."));
        m_statsReadoutLabel->setToolTip(QString());
        return;
    }

    QString summary =
        QStringLiteral("[%1]  Min: %2  Max: %3  Vpp: %4  Mean: %5  RMS: %6")
            .arg(traceLabel, SiFormatter::format(stats.minVal, yUnit),
                 SiFormatter::format(stats.maxVal, yUnit),
                 SiFormatter::format(stats.peakToPeak, yUnit),
                 SiFormatter::format(stats.mean, yUnit), SiFormatter::format(stats.rms, yUnit));
    if (stats.hasCutoff3dB) {
        summary += QStringLiteral("  |  f(-3dB): %1")
                       .arg(SiFormatter::format(stats.cutoff3dBFreq, xUnit));
    }
    m_statsReadoutLabel->setText(summary);
    m_statsReadoutLabel->setToolTip(summary);
}

} // namespace qucsse::plotting
