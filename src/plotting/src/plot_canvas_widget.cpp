#include "qucsse/plotting/plot_canvas_widget.h"

#include "plot_renderer_internal.h"

#include <QEvent>
#include <QGesture>
#include <QGestureEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QPainter>
#include <QPinchGesture>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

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

void PlotCanvasWidget::setActiveTrace(int paneIndex, int traceIndex) {
    if (paneIndex >= 0 && paneIndex < m_config.panes.size()) {
        m_cursors.activePaneIndex = paneIndex;
    }
    m_cursors.activeTraceIndex = std::max(0, traceIndex);
    update();
    emitMetrics();
}

void PlotCanvasWidget::initializeCursorPositions() {
    double xMin = m_lastLayout.xMin;
    double xMax = m_lastLayout.xMax;
    if (m_lastLayout.paneRects.isEmpty() && !m_evaluated.panes.isEmpty()) {
        for (const auto &tr : m_evaluated.panes.first().traces) {
            if (tr.valid && !tr.x.isEmpty()) {
                xMin = tr.x.first();
                xMax = tr.x.last();
                break;
            }
        }
    }
    if (m_config.xAxis.logScale && xMin > 0.0 && xMax > xMin) {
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
    r.xUnit = m_config.xAxis.unit;

    const int p = m_cursors.activePaneIndex;
    const int t = m_cursors.activeTraceIndex;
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
        const bool useWindow = !isCircularPlotType(m_config.plotType) && !m_config.xAxis.autoRange;
        return TraceMeasurements::compute(m_evaluated.panes.at(p).traces.at(t), useWindow,
                                          m_config.xAxis.minVal, m_config.xAxis.maxVal);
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

    // Zoom X (shared across all panes)
    if (m_lastLayout.xLog) {
        const double lMin = safeLog10(m_lastLayout.xMin);
        const double lMax = safeLog10(m_lastLayout.xMax);
        const double anchor = lMin + tx * (lMax - lMin);
        const double newSpan = std::clamp((lMax - lMin) * scaleFactor, 0.05, 18.0);
        m_config.xAxis.autoRange = false;
        m_config.xAxis.minVal = std::pow(10.0, anchor - tx * newSpan);
        m_config.xAxis.maxVal = std::pow(10.0, anchor + (1.0 - tx) * newSpan);
    } else {
        const double span = m_lastLayout.xMax - m_lastLayout.xMin;
        const double anchor = m_lastLayout.xMin + tx * span;
        const double newSpan = std::max(1e-15, span * scaleFactor);
        m_config.xAxis.autoRange = false;
        m_config.xAxis.minVal = anchor - tx * newSpan;
        m_config.xAxis.maxVal = anchor + (1.0 - tx) * newSpan;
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

void PlotCanvasWidget::mousePressEvent(QMouseEvent *event) {
    if (isCircularPlotType(m_config.plotType)) {
        return;
    }
    const int paneIdx = m_lastLayout.paneAtY(event->position().y());
    if (paneIdx < 0 || paneIdx >= m_lastLayout.paneRects.size()) {
        return;
    }

    if (m_cursors.activePaneIndex != paneIdx) {
        m_cursors.activePaneIndex = paneIdx;
        m_cursors.activeTraceIndex = 0;
        emit activePaneChanged(paneIdx);
        emitMetrics();
    }

    const QRectF &pr = m_lastLayout.paneRects.at(paneIdx);
    m_dragPaneIndex = paneIdx;
    m_dragStartPos = event->position();
    m_dragCurrentPos = event->position();

    if (event->button() == Qt::LeftButton) {
        if (m_cursors.enabled) {
            const qreal sx1 = m_lastLayout.dataToScreenX(m_cursors.x1, pr);
            const qreal sx2 = m_lastLayout.dataToScreenX(m_cursors.x2, pr);
            const qreal d1 = std::abs(event->position().x() - sx1);
            const qreal d2 = std::abs(event->position().x() - sx2);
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
        m_dragAction = DragAction::Pan;
        m_panStartXMin = m_lastLayout.xMin;
        m_panStartXMax = m_lastLayout.xMax;
        m_panStartYMin = m_lastLayout.yRanges.at(paneIdx).first;
        m_panStartYMax = m_lastLayout.yRanges.at(paneIdx).second;
        setCursor(Qt::ClosedHandCursor);
    }
}

void PlotCanvasWidget::mouseMoveEvent(QMouseEvent *event) {
    if (isCircularPlotType(m_config.plotType)) {
        return;
    }
    if (m_dragAction == DragAction::None) {
        if (m_cursors.enabled && !m_lastLayout.paneRects.isEmpty()) {
            const QRectF &pr = m_lastLayout.paneRects.first();
            const qreal d1 =
                std::abs(event->position().x() - m_lastLayout.dataToScreenX(m_cursors.x1, pr));
            const qreal d2 =
                std::abs(event->position().x() - m_lastLayout.dataToScreenX(m_cursors.x2, pr));
            if (d1 <= 9.0 || d2 <= 9.0) {
                setCursor(Qt::SizeHorCursor);
            } else {
                unsetCursor();
            }
        }
        return;
    }

    m_dragCurrentPos = event->position();
    if (m_dragPaneIndex < 0 || m_dragPaneIndex >= m_lastLayout.paneRects.size()) {
        return;
    }
    const QRectF &pr = m_lastLayout.paneRects.at(m_dragPaneIndex);

    if (m_dragAction == DragAction::Cursor1 || m_dragAction == DragAction::Cursor2) {
        const double clampedX = std::clamp(event->position().x(), pr.left(), pr.right());
        const double dataX = m_lastLayout.screenToDataX(clampedX, pr);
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
        const double dxFrac = (event->position().x() - m_dragStartPos.x()) / std::max(1.0, pr.width());
        const double dyFrac =
            (event->position().y() - m_dragStartPos.y()) / std::max(1.0, pr.height());

        m_config.xAxis.autoRange = false;
        if (m_lastLayout.xLog) {
            const double lMin = safeLog10(m_panStartXMin);
            const double lMax = safeLog10(m_panStartXMax);
            const double shift = -dxFrac * (lMax - lMin);
            m_config.xAxis.minVal = std::pow(10.0, lMin + shift);
            m_config.xAxis.maxVal = std::pow(10.0, lMax + shift);
        } else {
            const double shift = -dxFrac * (m_panStartXMax - m_panStartXMin);
            m_config.xAxis.minVal = m_panStartXMin + shift;
            m_config.xAxis.maxVal = m_panStartXMax + shift;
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
    if (m_dragAction == DragAction::BoxZoom && m_dragPaneIndex >= 0 &&
        m_dragPaneIndex < m_lastLayout.paneRects.size()) {
        const QRectF sel = QRectF(m_dragStartPos, event->position()).normalized();
        const QRectF &pr = m_lastLayout.paneRects.at(m_dragPaneIndex);
        if (sel.width() >= 10.0 && sel.height() >= 10.0) {
            const double xA = m_lastLayout.screenToDataX(std::max(sel.left(), pr.left()), pr);
            const double xB = m_lastLayout.screenToDataX(std::min(sel.right(), pr.right()), pr);
            const double yTop =
                m_lastLayout.screenToDataY(std::max(sel.top(), pr.top()), m_dragPaneIndex);
            const double yBot =
                m_lastLayout.screenToDataY(std::min(sel.bottom(), pr.bottom()), m_dragPaneIndex);

            if (xB > xA && yTop > yBot) {
                m_config.xAxis.autoRange = false;
                m_config.xAxis.minVal = xA;
                m_config.xAxis.maxVal = xB;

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
    unsetCursor();
    update();
}

void PlotCanvasWidget::mouseDoubleClickEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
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
    if (event->key() == Qt::Key_F && event->modifiers() == Qt::NoModifier) {
        autoscaleAll();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

} // namespace qucsse::plotting
