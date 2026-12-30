#include "qucsse/plotting/plot_canvas_widget.h"

#include "plot_renderer_internal.h"

#include <QEvent>
#include <QGesture>
#include <QGestureEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QPainter>
#include <QPinchGesture>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <limits>

namespace qucsse::plotting {

namespace {

using detail::safeLog10;

bool isCircularPlotType(PlotType type) {
    return type == PlotType::Polar || type == PlotType::Smith;
}

} // namespace

PlotCanvasWidget::PlotCanvasWidget(QWidget *parent) : QWidget(parent) {
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(180, 140);
    grabGesture(Qt::PinchGesture);
}

void PlotCanvasWidget::setFigure(PlotFigureConfig config,
                                 const simulation::SimulationPlot *plot,
                                 const simulation::SimulationDataset *dataset,
                                 const QMap<QString, EvaluatedTrace> *extraVars) {
    m_config = std::move(config);
    m_sourcePlot = plot;
    m_dataset = dataset;
    m_extraVars = extraVars;
    reevaluate();
}

void PlotCanvasWidget::setFigureConfig(PlotFigureConfig config) {
    m_config = std::move(config);
    reevaluate();
}

void PlotCanvasWidget::setSourcePlot(const simulation::SimulationPlot *plot) {
    m_sourcePlot = plot;
    reevaluate();
}

void PlotCanvasWidget::setEvaluationContext(const simulation::SimulationDataset *dataset,
                                            const QMap<QString, EvaluatedTrace> *extraVars) {
    m_dataset = dataset;
    m_extraVars = extraVars;
    reevaluate();
}

void PlotCanvasWidget::reevaluate() {
    m_evaluated = EvaluatedFigure::evaluate(m_config, m_sourcePlot, m_dataset, m_extraVars);
    if (m_cursors.activePaneIndex >= m_config.panes.size()) {
        m_cursors.activePaneIndex = std::max(0, static_cast<int>(m_config.panes.size()) - 1);
    }
    if (m_cursors.enabled && m_cursors.x1 == m_cursors.x2) {
        initializeCursorPositions();
    }
    update();
    emitMetrics();
}

void PlotCanvasWidget::setCursorsEnabled(bool enabled) {
    if (m_cursors.enabled == enabled) {
        return;
    }
    m_cursors.enabled = enabled;
    if (enabled) {
        initializeCursorPositions();
    }
    update();
    emitMetrics();
}

void PlotCanvasWidget::setMarkerPlacementMode(bool enabled) {
    if (m_markerPlacementMode == enabled) {
        return;
    }
    m_markerPlacementMode = enabled;
    if (enabled) {
        setCursor(Qt::CrossCursor);
    } else {
        unsetCursor();
    }
    emit markerPlacementModeChanged(enabled);
}

int PlotCanvasWidget::hitTestMarkerAnchor(const QPointF &pos) const {
    for (int i = static_cast<int>(m_lastLayout.markerHits.size()) - 1; i >= 0; --i) {
        const auto &h = m_lastLayout.markerHits.at(i);
        const QPointF d = pos - h.anchorPos;
        if (d.x() * d.x() + d.y() * d.y() <= 10.0 * 10.0) {
            return h.markerIndex;
        }
    }
    return -1;
}

int PlotCanvasWidget::hitTestMarkerBox(const QPointF &pos) const {
    for (int i = static_cast<int>(m_lastLayout.markerHits.size()) - 1; i >= 0; --i) {
        const auto &h = m_lastLayout.markerHits.at(i);
        if (h.boxRect.adjusted(-2.0, -2.0, 2.0, 2.0).contains(pos)) {
            return h.markerIndex;
        }
    }
    return -1;
}

bool PlotCanvasWidget::findNearestTraceSample(const QPointF &pos,
                                              int &outPane,
                                              int &outTrace,
                                              double &outX) const {
    if (isCircularPlotType(m_config.plotType)) {
        if (m_config.panes.isEmpty() || m_evaluated.panes.isEmpty() ||
            m_lastLayout.polarRadius <= 0.0) {
            return false;
        }
        const bool isSmith = (m_config.plotType == PlotType::Smith);
        const double scale = isSmith ? 1.0 : std::max(1e-18, m_lastLayout.polarMaxMag);
        const auto &pCfg = m_config.panes.first();
        const auto &pEval = m_evaluated.panes.first();
        double bestDist2 = std::numeric_limits<double>::max();
        bool found = false;
        for (int t = 0; t < pCfg.traces.size() && t < pEval.traces.size(); ++t) {
            if (!pCfg.traces.at(t).visible || !pEval.traces.at(t).valid) {
                continue;
            }
            const auto &tr = pEval.traces.at(t);
            const qsizetype n = tr.isComplex ? tr.complexY.size() : tr.y.size();
            for (qsizetype i = 0; i < n && i < tr.x.size(); ++i) {
                std::complex<double> val =
                    tr.isComplex ? tr.complexY.at(i) : std::complex<double>(tr.y.at(i), 0.0);
                if (!std::isfinite(val.real()) || !std::isfinite(val.imag())) {
                    continue;
                }
                if (isSmith && m_config.smithInputIsImpedance) {
                    const std::complex<double> z0(std::max(1e-6, m_config.smithZ0), 0.0);
                    const std::complex<double> denom = val + z0;
                    if (std::abs(denom) < 1e-18) {
                        continue;
                    }
                    val = (val - z0) / denom;
                }
                const QPointF pt(m_lastLayout.polarCenter.x() + m_lastLayout.polarRadius * (val.real() / scale),
                                 m_lastLayout.polarCenter.y() - m_lastLayout.polarRadius * (val.imag() / scale));
                const QPointF d = pt - pos;
                const double d2 = d.x() * d.x() + d.y() * d.y();
                if (d2 < bestDist2) {
                    bestDist2 = d2;
                    outPane = 0;
                    outTrace = t;
                    outX = tr.x.at(i);
                    found = true;
                }
            }
        }
        return found;
    }

    const int paneIdx = m_lastLayout.paneAtY(pos.y());
    if (paneIdx < 0 || paneIdx >= m_lastLayout.paneRects.size() ||
        paneIdx >= m_config.panes.size() || paneIdx >= m_evaluated.panes.size()) {
        return false;
    }
    const QRectF &pr = m_lastLayout.paneRects.at(paneIdx);
    const double clampedSx = std::clamp(pos.x(), pr.left(), pr.right());
    const double dataX = m_lastLayout.screenToDataX(clampedSx, pr, paneIdx);

    const auto &pCfg = m_config.panes.at(paneIdx);
    const auto &pEval = m_evaluated.panes.at(paneIdx);
    double bestDy = std::numeric_limits<double>::max();
    int bestTrace = -1;
    for (int t = 0; t < pCfg.traces.size() && t < pEval.traces.size(); ++t) {
        if (!pCfg.traces.at(t).visible || !pEval.traces.at(t).valid) {
            continue;
        }
        double yVal = 0.0;
        if (!TraceMeasurements::sampleAtX(pEval.traces.at(t), dataX, yVal) || !std::isfinite(yVal)) {
            continue;
        }
        if (m_lastLayout.yLogs.at(paneIdx) && yVal <= 0.0) {
            continue;
        }
        const qreal sy = m_lastLayout.dataToScreenY(yVal, paneIdx);
        const double dy = std::abs(sy - pos.y());
        if (dy < bestDy) {
            bestDy = dy;
            bestTrace = t;
        }
    }
    if (bestTrace < 0) {
        return false;
    }
    outPane = paneIdx;
    outTrace = bestTrace;
    outX = dataX;
    return true;
}

bool PlotCanvasWidget::addMarkerAtScreenPos(const QPointF &pos) {
    int p = 0;
    int t = 0;
    double xVal = 0.0;
    if (!findNearestTraceSample(pos, p, t, xVal)) {
        return false;
    }

    PlotMarker mk;
    mk.id = PlotFigureConfig::generateId(QStringLiteral("mk"));
    mk.paneIndex = p;
    mk.traceIndex = t;
    mk.xValue = xVal;
    // Alternate offset slightly so multiple nearby markers don't stack identically
    const int n = static_cast<int>(m_config.markers.size());
    mk.labelOffset = QPointF((n % 2 == 0) ? 26.0 : -118.0, -34.0 - (n % 3) * 18.0);
    m_cursors.selectedMarkerId = mk.id;
    m_config.markers.push_back(std::move(mk));
    update();
    emit markersModified();
    return true;
}

void PlotCanvasWidget::removeMarkerById(const QString &markerId) {
    for (int i = 0; i < m_config.markers.size(); ++i) {
        if (m_config.markers.at(i).id == markerId) {
            m_config.markers.removeAt(i);
            if (m_cursors.selectedMarkerId == markerId) {
                m_cursors.selectedMarkerId.clear();
            }
            update();
            emit markersModified();
            return;
        }
    }
}

void PlotCanvasWidget::removeSelectedMarker() {
    if (!m_cursors.selectedMarkerId.isEmpty()) {
        removeMarkerById(m_cursors.selectedMarkerId);
    }
}

void PlotCanvasWidget::clearMarkers() {
    if (m_config.markers.isEmpty()) {
        return;
    }
    m_config.markers.clear();
    m_cursors.selectedMarkerId.clear();
    update();
    emit markersModified();
}

void PlotCanvasWidget::setActiveTrace(int paneIndex, int traceIndex) {
    if (paneIndex >= 0 && paneIndex < m_config.panes.size()) {
        m_cursors.activePaneIndex = paneIndex;
    }
    m_cursors.activeTraceIndex = std::max(0, traceIndex);
    update();
    emitMetrics();
}

void PlotCanvasWidget::initializeCursorPositions() {
    const int ap = std::clamp(m_cursors.activePaneIndex, 0,
                              std::max(0, static_cast<int>(m_config.panes.size()) - 1));
    double xMin = m_lastLayout.xMinForPane(ap);
    double xMax = m_lastLayout.xMaxForPane(ap);
    if (m_lastLayout.paneRects.isEmpty() && ap < m_evaluated.panes.size()) {
        for (const auto &tr : m_evaluated.panes.at(ap).traces) {
            if (tr.valid && !tr.x.isEmpty()) {
                xMin = tr.x.first();
                xMax = tr.x.last();
                break;
            }
        }
    }
    if (m_config.effectiveXAxis(ap).logScale && xMin > 0.0 && xMax > xMin) {
        const double lMin = safeLog10(xMin);
        const double lMax = safeLog10(xMax);
        m_cursors.x1 = std::pow(10.0, lMin + (lMax - lMin) * 0.25);
        m_cursors.x2 = std::pow(10.0, lMin + (lMax - lMin) * 0.75);
    } else {
        m_cursors.x1 = xMin + (xMax - xMin) * 0.25;
        m_cursors.x2 = xMin + (xMax - xMin) * 0.75;
    }
}

void PlotCanvasWidget::autoscaleAll() {
    m_config.xAxis.autoRange = true;
    for (auto &pane : m_config.panes) {
        pane.xAxis.autoRange = true;
        pane.yAxis.autoRange = true;
    }
    update();
    emit rangesModified();
    emitMetrics();
}

CursorReadout PlotCanvasWidget::currentCursorReadout() const {
    CursorReadout r;
    r.enabled = m_cursors.enabled;
    r.x1 = m_cursors.x1;
    r.x2 = m_cursors.x2;
    r.dx = r.x2 - r.x1;
    r.invDx = (std::abs(r.dx) > 1e-30) ? (1.0 / std::abs(r.dx)) : 0.0;

    const int p = m_cursors.activePaneIndex;
    const int t = m_cursors.activeTraceIndex;
    r.xUnit = m_config.effectiveXAxis(p).unit;
    if (p >= 0 && p < m_evaluated.panes.size() && t >= 0 &&
        t < m_evaluated.panes.at(p).traces.size()) {
        const auto &tr = m_evaluated.panes.at(p).traces.at(t);
        if (p < m_config.panes.size() && t < m_config.panes.at(p).traces.size()) {
            r.traceLabel = m_config.panes.at(p).traces.at(t).displayLabel();
            r.yUnit = m_config.panes.at(p).yAxis.unit.isEmpty() ? tr.yUnit
                                                                : m_config.panes.at(p).yAxis.unit;
        }
        if (r.xUnit.isEmpty()) {
            r.xUnit = tr.xUnit;
        }
        r.valid1 = TraceMeasurements::sampleAtX(tr, r.x1, r.y1);
        r.valid2 = TraceMeasurements::sampleAtX(tr, r.x2, r.y2);
        if (r.valid1 && r.valid2) {
            r.dy = r.y2 - r.y1;
            r.slope = (std::abs(r.dx) > 1e-30) ? (r.dy / r.dx) : 0.0;
        }
    }
    return r;
}

TraceStats PlotCanvasWidget::currentActiveTraceStats() const {
    const int p = m_cursors.activePaneIndex;
    const int t = m_cursors.activeTraceIndex;
    if (p >= 0 && p < m_evaluated.panes.size() && t >= 0 &&
        t < m_evaluated.panes.at(p).traces.size()) {
        const auto &xAx = m_config.effectiveXAxis(p);
        const bool useWindow = !isCircularPlotType(m_config.plotType) && !xAx.autoRange;
        return TraceMeasurements::compute(m_evaluated.panes.at(p).traces.at(t), useWindow,
                                          xAx.minVal, xAx.maxVal);
    }
    return {};
}

void PlotCanvasWidget::emitMetrics() {
    const CursorReadout cr = currentCursorReadout();
    emit cursorReadoutChanged(cr);

    const TraceStats stats = currentActiveTraceStats();
    emit activeTraceStatsChanged(stats, cr.xUnit, cr.yUnit, cr.traceLabel);
}

bool PlotCanvasWidget::event(QEvent *event) {
    if (event->type() == QEvent::NativeGesture) {
        auto *native = static_cast<QNativeGestureEvent *>(event);
        if (native->gestureType() == Qt::ZoomNativeGesture) {
            const double factor = 1.0 + native->value();
            if (factor > 0.2 && factor < 5.0) {
                zoomAtPoint(native->position(), 1.0 / factor);
            }
            event->accept();
            return true;
        }
    } else if (event->type() == QEvent::Gesture) {
        auto *ge = static_cast<QGestureEvent *>(event);
        if (QGesture *g = ge->gesture(Qt::PinchGesture)) {
            auto *pinch = static_cast<QPinchGesture *>(g);
            if (pinch->changeFlags() & QPinchGesture::ScaleFactorChanged) {
                const qreal sf = pinch->scaleFactor();
                if (sf > 0.2 && sf < 5.0) {
                    zoomAtPoint(mapFromGlobal(pinch->centerPoint()), 1.0 / sf);
                }
            }
            event->accept();
            return true;
        }
    }
    return QWidget::event(event);
}

void PlotCanvasWidget::paintEvent(QPaintEvent * /*event*/) {
    QPainter painter(this);
    QRectF zoomRect;
    if (m_dragAction == DragAction::BoxZoom) {
        zoomRect = QRectF(m_dragStartPos, m_dragCurrentPos).normalized();
    }
    m_lastLayout = PlotRenderer::render(&painter, QRectF(rect()), m_config, m_evaluated, palette(),
                                        m_cursors, zoomRect);
}

void PlotCanvasWidget::zoomAtPoint(const QPointF &pos, double scaleFactor) {
    if (isCircularPlotType(m_config.plotType)) {
        return;
    }
    const int paneIdx = m_lastLayout.paneAtY(pos.y());
    if (paneIdx < 0 || paneIdx >= m_lastLayout.paneRects.size()) {
        return;
    }

    const QRectF &pr = m_lastLayout.paneRects.at(paneIdx);
    const double tx = std::clamp((pos.x() - pr.left()) / std::max(1.0, pr.width()), 0.0, 1.0);
    const double ty = std::clamp((pr.bottom() - pos.y()) / std::max(1.0, pr.height()), 0.0, 1.0);

    // Zoom X independently on hovered pane
    auto &xAxis = m_config.mutableXAxis(paneIdx);
    const double curXMin = m_lastLayout.xMinForPane(paneIdx);
    const double curXMax = m_lastLayout.xMaxForPane(paneIdx);
    if (m_lastLayout.xLogForPane(paneIdx)) {
        const double lMin = safeLog10(curXMin);
        const double lMax = safeLog10(curXMax);
        const double anchor = lMin + tx * (lMax - lMin);
        const double newSpan = std::clamp((lMax - lMin) * scaleFactor, 0.05, 18.0);
        xAxis.autoRange = false;
        xAxis.minVal = std::pow(10.0, anchor - tx * newSpan);
        xAxis.maxVal = std::pow(10.0, anchor + (1.0 - tx) * newSpan);
    } else {
        const double span = curXMax - curXMin;
        const double anchor = curXMin + tx * span;
        const double newSpan = std::max(1e-15, span * scaleFactor);
        xAxis.autoRange = false;
        xAxis.minVal = anchor - tx * newSpan;
        xAxis.maxVal = anchor + (1.0 - tx) * newSpan;
    }
    if (paneIdx == 0) {
        m_config.xAxis = xAxis;
    }

    // Zoom Y on hovered pane
    auto &yAxis = m_config.panes[paneIdx].yAxis;
    const double yMin = m_lastLayout.yRanges.at(paneIdx).first;
    const double yMax = m_lastLayout.yRanges.at(paneIdx).second;
    if (yAxis.logScale) {
        const double lMin = safeLog10(yMin);
        const double lMax = safeLog10(yMax);
        const double anchor = lMin + ty * (lMax - lMin);
        const double newSpan = std::clamp((lMax - lMin) * scaleFactor, 0.05, 18.0);
        yAxis.autoRange = false;
        yAxis.minVal = std::pow(10.0, anchor - ty * newSpan);
        yAxis.maxVal = std::pow(10.0, anchor + (1.0 - ty) * newSpan);
    } else {
        const double span = yMax - yMin;
        const double anchor = yMin + ty * span;
        const double newSpan = std::max(1e-15, span * scaleFactor);
        yAxis.autoRange = false;
        yAxis.minVal = anchor - ty * newSpan;
        yAxis.maxVal = anchor + (1.0 - ty) * newSpan;
    }

    update();
    emit rangesModified();
    emitMetrics();
}

void PlotCanvasWidget::showPlotContextMenu(const QPointF &localPos, const QPoint &globalPos) {
    QMenu menu(this);
    const int hitBox = hitTestMarkerBox(localPos);
    const int hitAnchor = hitTestMarkerAnchor(localPos);
    const int hitMk = (hitBox >= 0) ? hitBox : hitAnchor;

    if (hitMk >= 0 && hitMk < m_config.markers.size()) {
        const QString mkId = m_config.markers.at(hitMk).id;
        menu.addAction(tr("Delete Marker"), this, [this, mkId]() { removeMarkerById(mkId); });
        menu.addSeparator();
    }

    int p = 0, t = 0;
    double xVal = 0.0;
    if (findNearestTraceSample(localPos, p, t, xVal)) {
        menu.addAction(tr("Add Marker Here"), this,
                       [this, localPos]() { addMarkerAtScreenPos(localPos); });
    }
    if (!m_config.markers.isEmpty()) {
        menu.addAction(tr("Clear All Markers"), this, &PlotCanvasWidget::clearMarkers);
    }
    if (!isCircularPlotType(m_config.plotType)) {
        menu.addSeparator();
        menu.addAction(tr("Fit / Autoscale (F)"), this, &PlotCanvasWidget::autoscaleAll);
    }
    if (!menu.isEmpty()) {
        menu.exec(globalPos);
    }
}

void PlotCanvasWidget::mousePressEvent(QMouseEvent *event) {
    const QPointF pos = event->position();
    m_dragStartPos = pos;
    m_dragCurrentPos = pos;
    m_rightClickPending = false;

    if (event->button() == Qt::LeftButton) {
        if (m_markerPlacementMode) {
            if (addMarkerAtScreenPos(pos)) {
                if (!(event->modifiers() & Qt::ShiftModifier)) {
                    setMarkerPlacementMode(false);
                }
            }
            return;
        }

        // Hit-test persistent Qucs-S marker anchor or callout box first (works on all plot types)
        const int hitAnchor = hitTestMarkerAnchor(pos);
        if (hitAnchor >= 0 && hitAnchor < m_config.markers.size()) {
            m_dragAction = DragAction::MarkerAnchor;
            m_dragMarkerIndex = hitAnchor;
            m_cursors.selectedMarkerId = m_config.markers.at(hitAnchor).id;
            setCursor(Qt::SizeHorCursor);
            update();
            return;
        }
        const int hitBox = hitTestMarkerBox(pos);
        if (hitBox >= 0 && hitBox < m_config.markers.size()) {
            m_dragAction = DragAction::MarkerBox;
            m_dragMarkerIndex = hitBox;
            m_dragMarkerStartOffset = m_config.markers.at(hitBox).labelOffset;
            m_cursors.selectedMarkerId = m_config.markers.at(hitBox).id;
            setCursor(Qt::ClosedHandCursor);
            update();
            return;
        }

        if (!m_cursors.selectedMarkerId.isEmpty()) {
            m_cursors.selectedMarkerId.clear();
            update();
        }
    }

    if (isCircularPlotType(m_config.plotType)) {
        if (event->button() == Qt::RightButton) {
            showPlotContextMenu(pos, event->globalPosition().toPoint());
        }
        return;
    }

    const int paneIdx = m_lastLayout.paneAtY(pos.y());
    if (paneIdx < 0 || paneIdx >= m_lastLayout.paneRects.size()) {
        if (event->button() == Qt::RightButton) {
            showPlotContextMenu(pos, event->globalPosition().toPoint());
        }
        return;
    }

    if (m_cursors.activePaneIndex != paneIdx) {
        m_cursors.activePaneIndex = paneIdx;
        m_cursors.activeTraceIndex = 0;
        if (m_cursors.enabled) {
            const double pxMin = m_lastLayout.xMinForPane(paneIdx);
            const double pxMax = m_lastLayout.xMaxForPane(paneIdx);
            if (m_cursors.x1 < pxMin || m_cursors.x1 > pxMax || m_cursors.x2 < pxMin ||
                m_cursors.x2 > pxMax) {
                initializeCursorPositions();
            }
        }
        emit activePaneChanged(paneIdx);
        emitMetrics();
    }

    const QRectF &pr = m_lastLayout.paneRects.at(paneIdx);
    m_dragPaneIndex = paneIdx;

    if (event->button() == Qt::LeftButton) {
        if (m_cursors.enabled) {
            const qreal sx1 = m_lastLayout.dataToScreenX(m_cursors.x1, pr, paneIdx);
            const qreal sx2 = m_lastLayout.dataToScreenX(m_cursors.x2, pr, paneIdx);
            const qreal d1 = std::abs(pos.x() - sx1);
            const qreal d2 = std::abs(pos.x() - sx2);
            if (d1 <= 10.0 && d1 <= d2) {
                m_dragAction = DragAction::Cursor1;
                setCursor(Qt::SizeHorCursor);
                return;
            }
            if (d2 <= 10.0) {
                m_dragAction = DragAction::Cursor2;
                setCursor(Qt::SizeHorCursor);
                return;
            }
        }
        m_dragAction = DragAction::BoxZoom;
        setCursor(Qt::CrossCursor);
    } else if (event->button() == Qt::RightButton || event->button() == Qt::MiddleButton) {
        if (event->button() == Qt::RightButton) {
            m_rightClickPending = true;
        }
        m_dragAction = DragAction::Pan;
        m_panStartXMin = m_lastLayout.xMinForPane(paneIdx);
        m_panStartXMax = m_lastLayout.xMaxForPane(paneIdx);
        m_panStartYMin = m_lastLayout.yRanges.at(paneIdx).first;
        m_panStartYMax = m_lastLayout.yRanges.at(paneIdx).second;
        setCursor(Qt::ClosedHandCursor);
    }
}

void PlotCanvasWidget::mouseMoveEvent(QMouseEvent *event) {
    const QPointF pos = event->position();

    if (m_dragAction == DragAction::None) {
        if (m_markerPlacementMode) {
            setCursor(Qt::CrossCursor);
            return;
        }
        if (hitTestMarkerAnchor(pos) >= 0) {
            setCursor(Qt::SizeHorCursor);
            return;
        }
        if (hitTestMarkerBox(pos) >= 0) {
            setCursor(Qt::OpenHandCursor);
            return;
        }
        if (!isCircularPlotType(m_config.plotType) && m_cursors.enabled &&
            !m_lastLayout.paneRects.isEmpty()) {
            const int hp = m_lastLayout.paneAtY(pos.y());
            if (hp >= 0 && hp < m_lastLayout.paneRects.size()) {
                const QRectF &pr = m_lastLayout.paneRects.at(hp);
                const qreal d1 = std::abs(pos.x() - m_lastLayout.dataToScreenX(m_cursors.x1, pr, hp));
                const qreal d2 = std::abs(pos.x() - m_lastLayout.dataToScreenX(m_cursors.x2, pr, hp));
                if (d1 <= 9.0 || d2 <= 9.0) {
                    setCursor(Qt::SizeHorCursor);
                    return;
                }
            }
        }
        unsetCursor();
        return;
    }

    m_dragCurrentPos = pos;

    if (m_dragAction == DragAction::MarkerBox && m_dragMarkerIndex >= 0 &&
        m_dragMarkerIndex < m_config.markers.size()) {
        m_config.markers[m_dragMarkerIndex].labelOffset =
            m_dragMarkerStartOffset + (pos - m_dragStartPos);
        update();
        return;
    }

    if (m_dragAction == DragAction::MarkerAnchor && m_dragMarkerIndex >= 0 &&
        m_dragMarkerIndex < m_config.markers.size()) {
        auto &mk = m_config.markers[m_dragMarkerIndex];
        if (isCircularPlotType(m_config.plotType)) {
            int p = 0, t = 0;
            double xVal = mk.xValue;
            if (findNearestTraceSample(pos, p, t, xVal)) {
                mk.xValue = xVal;
                update();
            }
        } else if (mk.paneIndex >= 0 && mk.paneIndex < m_lastLayout.paneRects.size()) {
            const QRectF &pr = m_lastLayout.paneRects.at(mk.paneIndex);
            const double clampedX = std::clamp(pos.x(), pr.left(), pr.right());
            mk.xValue = m_lastLayout.screenToDataX(clampedX, pr, mk.paneIndex);
            update();
        }
        return;
    }

    if (isCircularPlotType(m_config.plotType)) {
        return;
    }
    if (m_dragPaneIndex < 0 || m_dragPaneIndex >= m_lastLayout.paneRects.size()) {
        return;
    }
    const QRectF &pr = m_lastLayout.paneRects.at(m_dragPaneIndex);

    if (m_dragAction == DragAction::Cursor1 || m_dragAction == DragAction::Cursor2) {
        const double clampedX = std::clamp(pos.x(), pr.left(), pr.right());
        const double dataX = m_lastLayout.screenToDataX(clampedX, pr, m_dragPaneIndex);
        if (m_dragAction == DragAction::Cursor1) {
            m_cursors.x1 = dataX;
        } else {
            m_cursors.x2 = dataX;
        }
        update();
        emitMetrics();
        return;
    }

    if (m_dragAction == DragAction::BoxZoom) {
        update();
        return;
    }

    if (m_dragAction == DragAction::Pan) {
        if ((pos - m_dragStartPos).manhattanLength() >= 5.0) {
            m_rightClickPending = false;
        } else if (m_rightClickPending) {
            return;
        }

        const double dxFrac = (pos.x() - m_dragStartPos.x()) / std::max(1.0, pr.width());
        const double dyFrac = (pos.y() - m_dragStartPos.y()) / std::max(1.0, pr.height());

        auto &xAxis = m_config.mutableXAxis(m_dragPaneIndex);
        xAxis.autoRange = false;
        if (m_lastLayout.xLogForPane(m_dragPaneIndex)) {
            const double lMin = safeLog10(m_panStartXMin);
            const double lMax = safeLog10(m_panStartXMax);
            const double shift = -dxFrac * (lMax - lMin);
            xAxis.minVal = std::pow(10.0, lMin + shift);
            xAxis.maxVal = std::pow(10.0, lMax + shift);
        } else {
            const double shift = -dxFrac * (m_panStartXMax - m_panStartXMin);
            xAxis.minVal = m_panStartXMin + shift;
            xAxis.maxVal = m_panStartXMax + shift;
        }
        if (m_dragPaneIndex == 0) {
            m_config.xAxis = xAxis;
        }

        auto &yAxis = m_config.panes[m_dragPaneIndex].yAxis;
        yAxis.autoRange = false;
        if (yAxis.logScale) {
            const double lMin = safeLog10(m_panStartYMin);
            const double lMax = safeLog10(m_panStartYMax);
            const double shift = dyFrac * (lMax - lMin);
            yAxis.minVal = std::pow(10.0, lMin + shift);
            yAxis.maxVal = std::pow(10.0, lMax + shift);
        } else {
            const double shift = dyFrac * (m_panStartYMax - m_panStartYMin);
            yAxis.minVal = m_panStartYMin + shift;
            yAxis.maxVal = m_panStartYMax + shift;
        }

        update();
        emit rangesModified();
        emitMetrics();
    }
}

void PlotCanvasWidget::mouseReleaseEvent(QMouseEvent *event) {
    const bool openMenu =
        m_rightClickPending && (event->position() - m_dragStartPos).manhattanLength() < 5.0;
    m_rightClickPending = false;

    if (m_dragAction == DragAction::MarkerBox || m_dragAction == DragAction::MarkerAnchor) {
        emit markersModified();
    } else if (m_dragAction == DragAction::BoxZoom && m_dragPaneIndex >= 0 &&
               m_dragPaneIndex < m_lastLayout.paneRects.size()) {
        const QRectF sel = QRectF(m_dragStartPos, event->position()).normalized();
        const QRectF &pr = m_lastLayout.paneRects.at(m_dragPaneIndex);
        if (sel.width() >= 10.0 && sel.height() >= 10.0) {
            const double xA =
                m_lastLayout.screenToDataX(std::max(sel.left(), pr.left()), pr, m_dragPaneIndex);
            const double xB =
                m_lastLayout.screenToDataX(std::min(sel.right(), pr.right()), pr, m_dragPaneIndex);
            const double yTop =
                m_lastLayout.screenToDataY(std::max(sel.top(), pr.top()), m_dragPaneIndex);
            const double yBot =
                m_lastLayout.screenToDataY(std::min(sel.bottom(), pr.bottom()), m_dragPaneIndex);

            if (xB > xA && yTop > yBot) {
                auto &xAxis = m_config.mutableXAxis(m_dragPaneIndex);
                xAxis.autoRange = false;
                xAxis.minVal = xA;
                xAxis.maxVal = xB;
                if (m_dragPaneIndex == 0) {
                    m_config.xAxis = xAxis;
                }

                auto &yAxis = m_config.panes[m_dragPaneIndex].yAxis;
                yAxis.autoRange = false;
                yAxis.minVal = yBot;
                yAxis.maxVal = yTop;

                emit rangesModified();
                emitMetrics();
            }
        }
    }

    m_dragAction = DragAction::None;
    m_dragMarkerIndex = -1;
    if (!m_markerPlacementMode) {
        unsetCursor();
    }
    update();

    if (openMenu) {
        showPlotContextMenu(event->position(), event->globalPosition().toPoint());
    }
}

void PlotCanvasWidget::mouseDoubleClickEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton && !m_markerPlacementMode) {
        autoscaleAll();
        event->accept();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

void PlotCanvasWidget::wheelEvent(QWheelEvent *event) {
    if (isCircularPlotType(m_config.plotType)) {
        QWidget::wheelEvent(event);
        return;
    }
    const QPoint delta = event->angleDelta();
    if (delta.y() == 0) {
        QWidget::wheelEvent(event);
        return;
    }
    const double factor = (delta.y() > 0) ? 0.82 : (1.0 / 0.82);
    zoomAtPoint(event->position(), factor);
    event->accept();
}

void PlotCanvasWidget::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Escape && m_markerPlacementMode) {
        setMarkerPlacementMode(false);
        event->accept();
        return;
    }
    if ((event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace) &&
        !m_cursors.selectedMarkerId.isEmpty()) {
        removeSelectedMarker();
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_F && event->modifiers() == Qt::NoModifier) {
        autoscaleAll();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

} // namespace qucsse::plotting
