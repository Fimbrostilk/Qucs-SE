#include "schematic_items.h"

#include "qucsse/schematic/symbol_renderer.h"

#include <QApplication>
#include <QFont>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <QPen>
#include <QStyleOptionGraphicsItem>
#include <QWidget>

#include <cmath>

namespace qucsse::schematic {

namespace {

QPalette activePalette(QWidget *widget) {
    return widget ? widget->palette() : QApplication::palette();
}

QPointF snapToGrid(const QPointF &pt, int step) {
    const double s = static_cast<double>(step);
    return QPointF(std::round(pt.x() / s) * s, std::round(pt.y() / s) * s);
}

} // namespace

ComponentGraphicsItem::ComponentGraphicsItem(core::ComponentInstance instance,
                                             const core::SymbolDefinition *symbol,
                                             int gridStep,
                                             bool ghost)
    : m_instance(std::move(instance)), m_symbol(symbol), m_gridStep(gridStep), m_ghost(ghost) {
    setPos(m_instance.position);
    m_dragStartPos = pos();

    if (!m_ghost) {
        setFlag(QGraphicsItem::ItemIsSelectable, true);
        setFlag(QGraphicsItem::ItemIsMovable, true);
        setFlag(QGraphicsItem::ItemSendsGeometryChanges, true);
    }
    setZValue(m_ghost ? 10.0 : 2.0);
}

QRectF ComponentGraphicsItem::boundingRect() const {
    QRectF base = m_symbol ? m_symbol->boundingRect() : QRectF(-24.0, -24.0, 48.0, 48.0);
    // Include generous margin for rotated/unrotated text labels
    const qreal extent = std::max(std::abs(base.left()), std::abs(base.right()));
    const qreal extentY = std::max(std::abs(base.top()), std::abs(base.bottom()));
    const qreal r = std::max(extent, extentY) + 46.0;
    return QRectF(-r, -r, 2.0 * r, 2.0 * r);
}

void ComponentGraphicsItem::paint(QPainter *painter,
                                  const QStyleOptionGraphicsItem *option,
                                  QWidget *widget) {
    const QPalette pal = activePalette(widget);
    const bool selected = !m_ghost && (option->state & QStyle::State_Selected);

    painter->save();
    painter->rotate(static_cast<qreal>(m_instance.rotationDeg));
    if (m_instance.mirrorX) {
        painter->scale(-1.0, 1.0);
    }

    if (m_symbol) {
        SymbolRenderer::paintSymbol(painter, *m_symbol, pal, selected, m_ghost);
    } else {
        painter->setPen(QPen(pal.color(QPalette::WindowText), 1.5, Qt::DashLine));
        painter->drawRect(QRectF(-20.0, -20.0, 40.0, 40.0));
    }
    painter->restore();

    // Draw upright designator and value text (skip on ground symbols unless selected)
    if (m_symbol && m_symbol->isGround) {
        return;
    }

    painter->save();
    if (m_ghost) {
        painter->setOpacity(0.55);
    }

    QFont font = painter->font();
    font.setPointSizeF(9.0);
    font.setBold(true);
    painter->setFont(font);
    painter->setPen(selected ? pal.color(QPalette::Highlight) : pal.color(QPalette::WindowText));

    const QPointF labelPos = m_symbol ? core::transformSymbolPoint(
                                            m_symbol->labelOffset, QPointF(0.0, 0.0),
                                            m_instance.rotationDeg, m_instance.mirrorX)
                                      : QPointF(0.0, -22.0);
    const QPointF valuePos = m_symbol ? core::transformSymbolPoint(
                                            m_symbol->valueOffset, QPointF(0.0, 0.0),
                                            m_instance.rotationDeg, m_instance.mirrorX)
                                      : QPointF(0.0, 24.0);

    const QRectF desRect(labelPos.x() - 48.0, labelPos.y() - 9.0, 96.0, 18.0);
    painter->drawText(desRect, Qt::AlignCenter, m_instance.designator);

    const QString valStr = m_instance.value();
    if (!valStr.isEmpty()) {
        font.setBold(false);
        font.setPointSizeF(8.5);
        painter->setFont(font);
        QColor valColor = pal.color(QPalette::WindowText);
        valColor.setAlphaF(selected ? 1.0 : 0.8);
        painter->setPen(selected ? pal.color(QPalette::Highlight) : valColor);
        const QRectF valRect(valuePos.x() - 72.0, valuePos.y() - 9.0, 144.0, 18.0);
        painter->drawText(valRect, Qt::AlignCenter, valStr);
    }

    painter->restore();
}

QVariant ComponentGraphicsItem::itemChange(GraphicsItemChange change, const QVariant &value) {
    if (change == ItemPositionChange && !m_ghost) {
        return snapToGrid(value.toPointF(), m_gridStep);
    }
    return QGraphicsItem::itemChange(change, value);
}

WireGraphicsItem::WireGraphicsItem(core::WireSegment segment) : m_segment(std::move(segment)) {
    setFlag(QGraphicsItem::ItemIsSelectable, true);
    setZValue(1.0);
}

QRectF WireGraphicsItem::boundingRect() const {
    return QRectF(m_segment.start, m_segment.end).normalized().adjusted(-6.0, -6.0, 6.0, 6.0);
}

QPainterPath WireGraphicsItem::shape() const {
    QPainterPath path;
    path.moveTo(m_segment.start);
    path.lineTo(m_segment.end);
    QPainterPathStroker stroker;
    stroker.setWidth(10.0);
    return stroker.createStroke(path);
}

void WireGraphicsItem::paint(QPainter *painter,
                             const QStyleOptionGraphicsItem *option,
                             QWidget *widget) {
    const QPalette pal = activePalette(widget);
    const bool selected = (option->state & QStyle::State_Selected);

    const QColor wireColor =
        selected ? pal.color(QPalette::Highlight) : pal.color(QPalette::Link);
    painter->setPen(QPen(wireColor, selected ? 2.8 : 2.0, Qt::SolidLine, Qt::RoundCap));
    painter->drawLine(m_segment.start, m_segment.end);
}

NetLabelGraphicsItem::NetLabelGraphicsItem(core::NetLabel label, int gridStep)
    : m_label(std::move(label)), m_gridStep(gridStep) {
    setPos(m_label.position);
    m_dragStartPos = pos();
    setFlag(QGraphicsItem::ItemIsSelectable, true);
    setFlag(QGraphicsItem::ItemIsMovable, true);
    setFlag(QGraphicsItem::ItemSendsGeometryChanges, true);
    setZValue(3.0);
}

QRectF NetLabelGraphicsItem::boundingRect() const {
    return QRectF(-8.0, -24.0, 96.0, 32.0);
}

void NetLabelGraphicsItem::paint(QPainter *painter,
                                 const QStyleOptionGraphicsItem *option,
                                 QWidget *widget) {
    const QPalette pal = activePalette(widget);
    const bool selected = (option->state & QStyle::State_Selected);
    const QColor accent = selected ? pal.color(QPalette::Highlight) : pal.color(QPalette::Link);

    painter->save();
    painter->setPen(QPen(accent, 1.5));
    painter->setBrush(accent);
    painter->drawEllipse(QPointF(0.0, 0.0), 3.0, 3.0);

    QFont font = painter->font();
    font.setPointSizeF(8.5);
    font.setBold(true);
    painter->setFont(font);
    const QFontMetricsF fm(font);
    const qreal w = std::max<qreal>(22.0, fm.horizontalAdvance(m_label.name) + 10.0);
    const QRectF tagRect(4.0, -20.0, w, 16.0);

    QColor bg = pal.color(QPalette::Window);
    bg.setAlphaF(0.92);
    painter->setBrush(bg);
    painter->drawRoundedRect(tagRect, 3.0, 3.0);
    painter->setPen(selected ? pal.color(QPalette::Highlight) : pal.color(QPalette::WindowText));
    painter->drawText(tagRect, Qt::AlignCenter, m_label.name);
    painter->restore();
}

QVariant NetLabelGraphicsItem::itemChange(GraphicsItemChange change, const QVariant &value) {
    if (change == ItemPositionChange) {
        return snapToGrid(value.toPointF(), m_gridStep);
    }
    return QGraphicsItem::itemChange(change, value);
}

JunctionGraphicsItem::JunctionGraphicsItem(const QPointF &scenePos) {
    setPos(scenePos);
    setZValue(4.0);
}

QRectF JunctionGraphicsItem::boundingRect() const {
    return QRectF(-5.0, -5.0, 10.0, 10.0);
}

void JunctionGraphicsItem::paint(QPainter *painter,
                                 const QStyleOptionGraphicsItem * /*option*/,
                                 QWidget *widget) {
    const QPalette pal = activePalette(widget);
    painter->setPen(Qt::NoPen);
    painter->setBrush(pal.color(QPalette::Link));
    painter->drawEllipse(QPointF(0.0, 0.0), 3.6, 3.6);
}

} // namespace qucsse::schematic
