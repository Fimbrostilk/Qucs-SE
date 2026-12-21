#include "qucsse/schematic/schematic_canvas.h"

#include <QEvent>
#include <QGraphicsScene>
#include <QMouseEvent>
#include <QPainter>
#include <QPalette>
#include <QScrollBar>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace qucsse::schematic {

namespace {
constexpr double kMinZoom = 0.15;
constexpr double kMaxZoom = 8.0;
constexpr double kZoomStepFactor = 1.15;
constexpr qreal kSceneExtent = 10000.0;
} // namespace

SchematicCanvas::SchematicCanvas(QWidget *parent) : QGraphicsView(parent) {
    auto *scene = new QGraphicsScene(this);
    scene->setSceneRect(-kSceneExtent, -kSceneExtent, kSceneExtent * 2.0, kSceneExtent * 2.0);
    setScene(scene);

    setRenderHint(QPainter::Antialiasing, true);
    setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    setResizeAnchor(QGraphicsView::AnchorViewCenter);
    setViewportUpdateMode(QGraphicsView::FullViewportUpdate);
    setDragMode(QGraphicsView::RubberBandDrag);
    setMouseTracking(true);

    centerOn(0.0, 0.0);
}

double SchematicCanvas::zoomFactor() const {
    return m_zoomFactor;
}

int SchematicCanvas::gridStep() const {
    return m_gridStep;
}

void SchematicCanvas::setGridStep(int step) {
    if (step < 5 || step == m_gridStep) {
        return;
    }
    m_gridStep = step;
    viewport()->update();
}

void SchematicCanvas::zoomIn() {
    applyZoomFactor(m_zoomFactor * kZoomStepFactor);
}

void SchematicCanvas::zoomOut() {
    applyZoomFactor(m_zoomFactor / kZoomStepFactor);
}

void SchematicCanvas::resetView() {
    applyZoomFactor(1.0);
    centerOn(0.0, 0.0);
}

void SchematicCanvas::applyZoomFactor(double factor) {
    const double clamped = std::clamp(factor, kMinZoom, kMaxZoom);
    if (std::abs(clamped - m_zoomFactor) < 1e-6) {
        return;
    }
    const double scaleRatio = clamped / m_zoomFactor;
    m_zoomFactor = clamped;
    scale(scaleRatio, scaleRatio);
    emit zoomChanged(m_zoomFactor);
}

void SchematicCanvas::drawBackground(QPainter *painter, const QRectF &rect) {
    const QPalette pal = palette();
    const QColor bgColor = pal.color(QPalette::Base);
    painter->fillRect(rect, bgColor);

    const QColor textColor = pal.color(QPalette::Text);
    QColor minorGridColor = textColor;
    minorGridColor.setAlphaF(0.22);

    QColor majorGridColor = textColor;
    majorGridColor.setAlphaF(0.38);

    QColor axisColor = pal.color(QPalette::Highlight);
    axisColor.setAlphaF(0.45);

    const qreal step = static_cast<qreal>(m_gridStep);
    const qreal majorStep = step * 5.0;

    // Adapt dot density when zoomed far out to stay fast and clean.
    const qreal effectiveStep = (m_zoomFactor < 0.45) ? majorStep : step;

    const qreal left = std::floor(rect.left() / effectiveStep) * effectiveStep;
    const qreal top = std::floor(rect.top() / effectiveStep) * effectiveStep;

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, false);

    QList<QPointF> minorPoints;
    QList<QPointF> majorPoints;

    for (qreal x = left; x <= rect.right(); x += effectiveStep) {
        const bool isMajorX = std::abs(std::fmod(x, majorStep)) < 1e-3;
        for (qreal y = top; y <= rect.bottom(); y += effectiveStep) {
            const bool isMajorY = std::abs(std::fmod(y, majorStep)) < 1e-3;
            if (isMajorX && isMajorY) {
                majorPoints.append(QPointF(x, y));
            } else {
                minorPoints.append(QPointF(x, y));
            }
        }
    }

    if (!minorPoints.isEmpty()) {
        QPen minorPen(minorGridColor);
        minorPen.setCosmetic(true);
        minorPen.setWidthF(1.0);
        painter->setPen(minorPen);
        painter->drawPoints(minorPoints.constData(), static_cast<int>(minorPoints.size()));
    }

    if (!majorPoints.isEmpty()) {
        QPen majorPen(majorGridColor);
        majorPen.setCosmetic(true);
        majorPen.setWidthF(2.0);
        painter->setPen(majorPen);
        painter->drawPoints(majorPoints.constData(), static_cast<int>(majorPoints.size()));
    }

    // Subtle origin crosshair at (0, 0)
    QPen axisPen(axisColor);
    axisPen.setCosmetic(true);
    axisPen.setWidthF(1.0);
    painter->setPen(axisPen);
    const qreal crossHalf = step * 1.5;
    painter->drawLine(QPointF(-crossHalf, 0.0), QPointF(crossHalf, 0.0));
    painter->drawLine(QPointF(0.0, -crossHalf), QPointF(0.0, crossHalf));

    painter->restore();
}

void SchematicCanvas::wheelEvent(QWheelEvent *event) {
    const QPoint angleDelta = event->angleDelta();
    if (angleDelta.y() == 0) {
        QGraphicsView::wheelEvent(event);
        return;
    }

    const double factor = (angleDelta.y() > 0) ? kZoomStepFactor : (1.0 / kZoomStepFactor);
    applyZoomFactor(m_zoomFactor * factor);
    event->accept();
}

void SchematicCanvas::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::MiddleButton) {
        m_panning = true;
        m_lastPanPoint = event->pos();
        setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }
    QGraphicsView::mousePressEvent(event);
}

void SchematicCanvas::mouseMoveEvent(QMouseEvent *event) {
    if (m_panning) {
        const QPoint delta = event->pos() - m_lastPanPoint;
        m_lastPanPoint = event->pos();
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - delta.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value() - delta.y());
        event->accept();
    } else {
        QGraphicsView::mouseMoveEvent(event);
    }

    emit cursorPositionChanged(mapToScene(event->pos()));
}

void SchematicCanvas::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() == Qt::MiddleButton && m_panning) {
        m_panning = false;
        unsetCursor();
        event->accept();
        return;
    }
    QGraphicsView::mouseReleaseEvent(event);
}

void SchematicCanvas::changeEvent(QEvent *event) {
    QGraphicsView::changeEvent(event);
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::ApplicationPaletteChange) {
        viewport()->update();
    }
}

} // namespace qucsse::schematic
