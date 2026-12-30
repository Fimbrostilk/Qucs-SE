#pragma once

#include "qucsse/plotting/plot_model.h"
#include "qucsse/plotting/plot_renderer.h"
#include "qucsse/plotting/trace_measurements.h"
#include "qucsse/simulation/simulation_dataset.h"

#include <QPointF>
#include <QString>
#include <QWidget>

namespace qucsse::plotting {

struct CursorReadout {
    bool enabled = false;
    bool valid1 = false;
    bool valid2 = false;
    double x1 = 0.0;
    double y1 = 0.0;
    double x2 = 0.0;
    double y2 = 0.0;
    double dx = 0.0;
    double dy = 0.0;
    double invDx = 0.0;
    double slope = 0.0;
    QString xUnit;
    QString yUnit;
    QString traceLabel;
};

class PlotCanvasWidget : public QWidget {
    Q_OBJECT

public:
    explicit PlotCanvasWidget(QWidget *parent = nullptr);

    const PlotFigureConfig &figureConfig() const { return m_config; }
    PlotFigureConfig &mutableFigureConfig() { return m_config; }
    const EvaluatedFigure &evaluatedFigure() const { return m_evaluated; }
    const PlotRenderLayout &lastLayout() const { return m_lastLayout; }

    void setFigure(PlotFigureConfig config,
                   const simulation::SimulationPlot *plot,
                   const simulation::SimulationDataset *dataset,
                   const QMap<QString, EvaluatedTrace> *extraVars);
    void setFigureConfig(PlotFigureConfig config);
    void setSourcePlot(const simulation::SimulationPlot *plot);
    void setEvaluationContext(const simulation::SimulationDataset *dataset,
                              const QMap<QString, EvaluatedTrace> *extraVars);
    void reevaluate();

    bool cursorsEnabled() const { return m_cursors.enabled; }
    void setCursorsEnabled(bool enabled);
    bool markerPlacementMode() const { return m_markerPlacementMode; }
    void setMarkerPlacementMode(bool enabled);

    QString selectedMarkerId() const { return m_cursors.selectedMarkerId; }
    bool addMarkerAtScreenPos(const QPointF &pos);
    void removeMarkerById(const QString &markerId);
    void removeSelectedMarker();
    void clearMarkers();

    void setActiveTrace(int paneIndex, int traceIndex);
    int activePaneIndex() const { return m_cursors.activePaneIndex; }
    int activeTraceIndex() const { return m_cursors.activeTraceIndex; }

    CursorReadout currentCursorReadout() const;
    TraceStats currentActiveTraceStats() const;

public slots:
    void autoscaleAll();

signals:
    void activePaneChanged(int paneIndex);
    void cursorReadoutChanged(const qucsse::plotting::CursorReadout &readout);
    void activeTraceStatsChanged(const qucsse::plotting::TraceStats &stats,
                                 const QString &xUnit,
                                 const QString &yUnit,
                                 const QString &traceLabel);
    void rangesModified();
    void markerPlacementModeChanged(bool enabled);
    void markersModified();

protected:
    bool event(QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    enum class DragAction { None, BoxZoom, Pan, Cursor1, Cursor2, MarkerAnchor, MarkerBox };

    void zoomAtPoint(const QPointF &pos, double factor);
    void initializeCursorPositions();
    void emitMetrics();
    int hitTestMarkerAnchor(const QPointF &pos) const;
    int hitTestMarkerBox(const QPointF &pos) const;
    bool findNearestTraceSample(const QPointF &pos,
                                int &outPane,
                                int &outTrace,
                                double &outX) const;
    void showPlotContextMenu(const QPointF &localPos, const QPoint &globalPos);

    PlotFigureConfig m_config;
    const simulation::SimulationPlot *m_sourcePlot = nullptr;
    const simulation::SimulationDataset *m_dataset = nullptr;
    const QMap<QString, EvaluatedTrace> *m_extraVars = nullptr;
    EvaluatedFigure m_evaluated;
    PlotRenderLayout m_lastLayout;
    CursorOverlayState m_cursors;
    bool m_markerPlacementMode = false;

    DragAction m_dragAction = DragAction::None;
    int m_dragPaneIndex = 0;
    int m_dragMarkerIndex = -1;
    QPointF m_dragStartPos;
    QPointF m_dragCurrentPos;
    QPointF m_dragMarkerStartOffset;
    bool m_rightClickPending = false;
    double m_panStartXMin = 0.0;
    double m_panStartXMax = 1.0;
    double m_panStartYMin = 0.0;
    double m_panStartYMax = 1.0;
};

} // namespace qucsse::plotting
