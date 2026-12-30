#pragma once

#include "qucsse/core/schematic_document.h"
#include "qucsse/plotting/calculation_engine.h"
#include "qucsse/plotting/plot_canvas_widget.h"
#include "qucsse/simulation/simulation_dataset.h"

#include <QJsonObject>
#include <QList>
#include <QWidget>

class QAction;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QScrollArea;
class QTabWidget;
class QToolButton;

namespace qucsse::plotting {

class PlotWorkspace : public QWidget {
    Q_OBJECT

public:
    explicit PlotWorkspace(QWidget *parent = nullptr);

    void setDataset(const simulation::SimulationDataset &dataset);
    const simulation::SimulationDataset &dataset() const { return m_dataset; }
    const CalculationContext &calculationContext() const { return m_calcContext; }

    void setScrollBarsVisible(bool visible);

    bool probeNet(const QString &netName);
    bool probeCurrent(const QString &designator);

    QList<QJsonObject> exportWorkspaceFigures() const;
    void restoreWorkspaceFigures(const QList<QJsonObject> &figures);
    void openOrFocusFigure(const QJsonObject &figureJson);

signals:
    void embedFigureRequested(const QJsonObject &figureJson);

private slots:
    void onAnalysisSelectionChanged(int index);
    void onNewPlotTab();
    void onEmbedActivePlot();
    void onAddStackedPane();
    void onRemoveActivePane();
    void onFitView();
    void onCursorsToggled(bool checked);
    void onMarkerModeToggled(bool checked);
    void onStatsToggled(bool checked);
    void onPresetChanged(int index);
    void onExportClicked();
    void onAddExpressionTrace();
    void onVectorDoubleClicked();
    void onVectorContextMenu(const QPoint &pos);
    void onTabChanged(int index);
    void onTabCloseRequested(int index);
    void onTraceSelectionChanged();
    void onTraceColorClicked();
    void onTraceStyleEdited();
    void onTraceMetaEdited();
    void onRemoveSelectedTrace();
    void onFigureMetaEdited();
    void onPaneTitleEdited();
    void onTabSourceAnalysisChanged(int index);
    void onAxisSettingsEdited();
    void onAxisRangesEdited();

private:
    QWidget *buildToolbar();
    QWidget *buildSidebar();
    QWidget *buildReadoutArea();
    void syncTraceStyleControls(const TraceConfig &trace);
    void syncAxisRangeEdits(const PlotCanvasWidget *canvas);
    void addTraceExpression(const QString &expr);
    QString qualifyVectorForCanvas(const QString &vectorName,
                                   const simulation::SimulationPlot *vecPlot,
                                   const PlotCanvasWidget *canvas) const;
    PlotCanvasWidget *activeCanvas() const;
    const simulation::SimulationPlot *findPlotByName(const QString &plotName) const;
    const simulation::SimulationPlot *selectedAnalysisPlot() const;
    void addFigureTab(PlotFigureConfig config, const simulation::SimulationPlot *sourcePlot);
    void refreshVectorsList();
    void syncSidebarFromActiveCanvas();
    void updateReadoutLabels(const CursorReadout &cr,
                             const TraceStats &stats,
                             const QString &xUnit,
                             const QString &yUnit,
                             const QString &traceLabel);

    simulation::SimulationDataset m_dataset;
    CalculationContext m_calcContext;
    bool m_syncingUi = false;

    // Toolbar controls
    QComboBox *m_analysisCombo = nullptr;
    QComboBox *m_newPlotTypeCombo = nullptr;
    QToolButton *m_cursorsBtn = nullptr;
    QToolButton *m_markerBtn = nullptr;
    QToolButton *m_statsBtn = nullptr;
    QAction *m_statMinAct = nullptr;
    QAction *m_statMaxAct = nullptr;
    QAction *m_statVppAct = nullptr;
    QAction *m_statMeanAct = nullptr;
    QAction *m_statRmsAct = nullptr;
    QAction *m_statCutoffAct = nullptr;
    QComboBox *m_presetCombo = nullptr;

    // Sidebar controls — Vectors & Expressions
    QScrollArea *m_sidebarScroll = nullptr;
    QListWidget *m_vectorsList = nullptr;
    QLineEdit *m_expressionEdit = nullptr;

    // Sidebar controls — Active pane, traces & minimal line style
    QComboBox *m_paneSelectorCombo = nullptr;
    QListWidget *m_tracesList = nullptr;
    QLineEdit *m_traceExprEdit = nullptr;
    QLineEdit *m_traceLabelEdit = nullptr;
    QPushButton *m_traceColorBtn = nullptr;
    QDoubleSpinBox *m_traceWidthSpin = nullptr;
    QComboBox *m_traceLineStyleCombo = nullptr;

    // Sidebar controls — Manual Figure & Axes controls
    QLineEdit *m_figureTitleEdit = nullptr;
    QLineEdit *m_paneTitleEdit = nullptr;
    QComboBox *m_tabAnalysisCombo = nullptr;
    QLineEdit *m_xExprEdit = nullptr;
    QLineEdit *m_xLabelEdit = nullptr;
    QLineEdit *m_yLabelEdit = nullptr;
    QCheckBox *m_xAutoCheck = nullptr;
    QLineEdit *m_xMinEdit = nullptr;
    QLineEdit *m_xMaxEdit = nullptr;
    QCheckBox *m_yAutoCheck = nullptr;
    QLineEdit *m_yMinEdit = nullptr;
    QLineEdit *m_yMaxEdit = nullptr;
    QCheckBox *m_logXCheck = nullptr;
    QCheckBox *m_logYCheck = nullptr;
    QCheckBox *m_majorGridCheck = nullptr;
    QCheckBox *m_minorGridCheck = nullptr;
    QCheckBox *m_legendCheck = nullptr;

    // Main tab area + bottom readout strip
    QTabWidget *m_tabs = nullptr;
    QLabel *m_cursorReadoutLabel = nullptr;
    QLabel *m_statsReadoutLabel = nullptr;
};

} // namespace qucsse::plotting
