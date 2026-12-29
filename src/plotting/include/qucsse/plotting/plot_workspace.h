#pragma once

#include "qucsse/core/schematic_document.h"
#include "qucsse/plotting/calculation_engine.h"
#include "qucsse/plotting/plot_canvas_widget.h"
#include "qucsse/simulation/simulation_dataset.h"

#include <QJsonObject>
#include <QList>
#include <QWidget>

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
    void setEquationBlocks(const QList<core::CodeBlockInstance> &codeBlocks);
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
    void embedResultTableRequested(const core::ResultTableInstance &table);

private slots:
    void onAnalysisSelectionChanged(int index);
    void onNewPlotTab();
    void onNewBodeTab();
    void onNewPolarTab();
    void onNewSmithTab();
    void onNewFftTab();
    void onNewTableTab();
    void onEmbedActivePlot();
    void onAddStackedPane();
    void onRemoveActivePane();
    void onFitView();
    void onCursorsToggled(bool checked);
    void onPresetChanged(int index);
    void onExportClicked();
    void onAddExpressionTrace();
    void onVectorDoubleClicked();
    void onTabChanged(int index);
    void onTabCloseRequested(int index);
    void onTraceSelectionChanged();
    void onTraceColorClicked();
    void onTraceStyleEdited();
    void onRemoveSelectedTrace();
    void onAxisSettingsEdited();

private:
    enum class DerivedPlotKind { Bode, Polar, Smith, Fft };

    QWidget *buildToolbar();
    QWidget *buildSidebar();
    QWidget *buildReadoutArea();
    void createDerivedFigureTab(DerivedPlotKind kind);
    void syncTraceStyleControls(const TraceConfig &trace);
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
    QList<core::CodeBlockInstance> m_equationBlocks;
    CalculationContext m_calcContext;
    bool m_syncingUi = false;

    // Toolbar controls
    QComboBox *m_analysisCombo = nullptr;
    QToolButton *m_cursorsBtn = nullptr;
    QComboBox *m_presetCombo = nullptr;

    // Sidebar controls
    QScrollArea *m_sidebarScroll = nullptr;
    QListWidget *m_vectorsList = nullptr;
    QLineEdit *m_expressionEdit = nullptr;
    QComboBox *m_paneSelectorCombo = nullptr;
    QListWidget *m_tracesList = nullptr;

    QPushButton *m_traceColorBtn = nullptr;
    QDoubleSpinBox *m_traceWidthSpin = nullptr;
    QComboBox *m_traceLineStyleCombo = nullptr;
    QComboBox *m_traceMarkerCombo = nullptr;

    QCheckBox *m_logXCheck = nullptr;
    QCheckBox *m_logYCheck = nullptr;
    QCheckBox *m_majorGridCheck = nullptr;
    QCheckBox *m_minorGridCheck = nullptr;
    QCheckBox *m_legendCheck = nullptr;

    // Main tab area + bottom metrics strip
    QTabWidget *m_tabs = nullptr;
    QLabel *m_cursorReadoutLabel = nullptr;
    QLabel *m_statsReadoutLabel = nullptr;
};

} // namespace qucsse::plotting
