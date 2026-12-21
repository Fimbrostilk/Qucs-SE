#include "schematic_items.h"

#include "qucsse/schematic/symbol_renderer.h"

#include <QApplication>
#include <QCursor>
#include <QFont>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <QPen>
#include <QStyleOptionGraphicsItem>
#include <QTransform>
#include <QWidget>

#include <algorithm>
#include <cmath>

namespace qucsse::schematic {

namespace {

QPalette activePalette(QWidget *widget) {
    return widget ? widget->palette() : QApplication::palette();
}

QPointF snapToStep(const QPointF &pt, int step) {
    const double s = static_cast<double>(step);
    return QPointF(std::round(pt.x() / s) * s, std::round(pt.y() / s) * s);
}

QFont designatorFont() {
    QFont f = QApplication::font();
    f.setPointSizeF(9.0);
    f.setBold(true);
    return f;
}

QFont valueFont() {
    QFont f = QApplication::font();
    f.setPointSizeF(8.5);
    f.setBold(false);
    return f;
}

QFont netLabelFont() {
    QFont f = QApplication::font();
    f.setPointSizeF(8.5);
    f.setBold(true);
    return f;
}

} // namespace

ComponentGraphicsItem::ComponentGraphicsItem(core::ComponentInstance instance,
                                             const core::SymbolDefinition *symbol,
                                             int gridStep,
                                             bool ghost)
    : m_instance(std::move(instance)), m_symbol(symbol), m_gridStep(gridStep), m_ghost(ghost) {
    m_tightBox = computeTightLocalBox();
    setPos(m_instance.position);
    m_dragStartPos = pos();

    if (!m_ghost) {
        setFlag(QGraphicsItem::ItemIsSelectable, true);
        setFlag(QGraphicsItem::ItemIsMovable, true);
        setFlag(QGraphicsItem::ItemSendsGeometryChanges, true);
    }
    setZValue(m_ghost ? 10.0 : 2.0);
}

QRectF ComponentGraphicsItem::computeTightLocalBox() const {
    const QRectF base = m_symbol ? m_symbol->boundingRect() : QRectF(-20.0, -20.0, 40.0, 40.0);
    QTransform xform;
    xform.rotate(static_cast<qreal>(m_instance.rotationDeg));
    if (m_instance.mirrorX) {
        xform.scale(-1.0, 1.0);
    }
    return xform.mapRect(base).adjusted(-2.0, -2.0, 2.0, 2.0);
}

QRectF ComponentGraphicsItem::boundingRect() const {
    return m_tightBox;
}

QPainterPath ComponentGraphicsItem::shape() const {
    QPainterPath path;
    path.addRect(m_tightBox);
    return path;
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

    if (selected) {
        painter->save();
        QColor selColor = pal.color(QPalette::Highlight);
        selColor.setAlphaF(0.65);
        painter->setPen(QPen(selColor, 1.0, Qt::DashLine));
        painter->setBrush(Qt::NoBrush);
        painter->drawRect(m_tightBox.adjusted(1.0, 1.0, -1.0, -1.0));
        painter->restore();
    }
}

QVariant ComponentGraphicsItem::itemChange(GraphicsItemChange change, const QVariant &value) {
    if (change == ItemPositionChange && !m_ghost) {
        const QPointF snapped = snapToStep(value.toPointF(), m_gridStep);
        if (m_textItem) {
            const QPointF delta = snapped - pos();
            if (!delta.isNull()) {
                m_textItem->syncWithComponentMove(delta);
            }
        }
        return snapped;
    }
    return QGraphicsItem::itemChange(change, value);
}

QPointF ComponentTextGraphicsItem::computeDefaultLocalAnchor(
    const core::ComponentInstance &instance, const core::SymbolDefinition *symbol) {
    const QPointF baseLocal = symbol ? symbol->labelOffset : QPointF(0.0, -22.0);
    QPointF transformed =
        core::transformSymbolPoint(baseLocal, QPointF(0.0, 0.0), instance.rotationDeg,
                                   instance.mirrorX);

    if (symbol && (instance.rotationDeg % 180 != 0)) {
        const QRectF base = symbol->boundingRect();
        QTransform xform;
        xform.rotate(static_cast<qreal>(instance.rotationDeg));
        if (instance.mirrorX) {
            xform.scale(-1.0, 1.0);
        }
        const QRectF rotBox = xform.mapRect(base);
        if (transformed.x() >= 0.0) {
            transformed.setX(std::max(transformed.x(), rotBox.right() + 26.0));
        } else {
            transformed.setX(std::min(transformed.x(), rotBox.left() - 26.0));
        }
    }
    return transformed;
}

ComponentTextGraphicsItem::ComponentTextGraphicsItem(const core::ComponentInstance &instance,
                                                     const core::SymbolDefinition *symbol,
                                                     int snapStep,
                                                     bool ghost)
    : m_componentId(instance.id), m_designator(instance.designator), m_value(instance.value()),
      m_snapStep(snapStep), m_ghost(ghost) {
    const QPointF localAnchor = computeDefaultLocalAnchor(instance, symbol);
    m_baseAnchorScenePos = instance.position + localAnchor;

    const QFontMetricsF desFm(designatorFont());
    const QFontMetricsF valFm(valueFont());
    const qreal desW = desFm.horizontalAdvance(m_designator);
    const qreal valW = m_value.isEmpty() ? 0.0 : valFm.horizontalAdvance(m_value);
    const qreal w = std::max<qreal>(20.0, std::max(desW, valW)) + 8.0;
    const qreal lineH = std::max(desFm.height(), 13.0);
    const qreal totalH = m_value.isEmpty() ? (lineH + 4.0) : (lineH + valFm.height() + 4.0);
    m_textBounds = QRectF(-w / 2.0, -totalH / 2.0, w, totalH);

    setPos(m_baseAnchorScenePos + instance.textOffset);
    m_dragStartPos = pos();

    if (!m_ghost) {
        setFlag(QGraphicsItem::ItemIsSelectable, true);
        setFlag(QGraphicsItem::ItemIsMovable, true);
        setFlag(QGraphicsItem::ItemSendsGeometryChanges, true);
        setCursor(Qt::OpenHandCursor);
    }
    setZValue(m_ghost ? 10.5 : 3.5);
}

QRectF ComponentTextGraphicsItem::boundingRect() const {
    return m_textBounds;
}

void ComponentTextGraphicsItem::paint(QPainter *painter,
                                      const QStyleOptionGraphicsItem *option,
                                      QWidget *widget) {
    const QPalette pal = activePalette(widget);
    const bool selected = !m_ghost && (option->state & QStyle::State_Selected);

    painter->save();
    if (m_ghost) {
        painter->setOpacity(0.55);
    }

    if (selected) {
        QColor selColor = pal.color(QPalette::Highlight);
        selColor.setAlphaF(0.65);
        painter->setPen(QPen(selColor, 1.0, Qt::DotLine));
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(m_textBounds.adjusted(0.5, 0.5, -0.5, -0.5), 2.0, 2.0);
    }

    const QFont dFont = designatorFont();
    const QFont vFont = valueFont();
    const qreal topH = QFontMetricsF(dFont).height();

    painter->setFont(dFont);
    painter->setPen(selected ? pal.color(QPalette::Highlight) : pal.color(QPalette::WindowText));
    if (m_value.isEmpty()) {
        painter->drawText(m_textBounds, Qt::AlignCenter, m_designator);
    } else {
        const QRectF desRect(m_textBounds.left(), m_textBounds.top() + 1.0, m_textBounds.width(),
                             topH);
        painter->drawText(desRect, Qt::AlignCenter, m_designator);

        painter->setFont(vFont);
        QColor valColor = pal.color(QPalette::WindowText);
        valColor.setAlphaF(selected ? 1.0 : 0.80);
        painter->setPen(selected ? pal.color(QPalette::Highlight) : valColor);
        const QRectF valRect(m_textBounds.left(), m_textBounds.top() + topH + 1.0,
                             m_textBounds.width(), m_textBounds.height() - topH - 2.0);
        painter->drawText(valRect, Qt::AlignCenter, m_value);
    }

    painter->restore();
}

void ComponentTextGraphicsItem::syncWithComponentMove(const QPointF &componentDelta) {
    m_syncingFromComponent = true;
    m_baseAnchorScenePos += componentDelta;
    setPos(pos() + componentDelta);
    m_syncingFromComponent = false;
}

QVariant ComponentTextGraphicsItem::itemChange(GraphicsItemChange change, const QVariant &value) {
    if (change == ItemPositionChange && !m_ghost && !m_syncingFromComponent) {
        return snapToStep(value.toPointF(), m_snapStep);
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

NetLabelGraphicsItem::NetLabelGraphicsItem(core::NetLabel label, int gridStep, bool ghost)
    : m_label(std::move(label)), m_gridStep(gridStep), m_ghost(ghost),
      m_tagLocalOffset(m_label.textOffset) {
    setPos(m_label.position);
    m_dragStartPos = pos();
    if (!m_ghost) {
        setFlag(QGraphicsItem::ItemIsSelectable, true);
        setFlag(QGraphicsItem::ItemIsMovable, true);
        setFlag(QGraphicsItem::ItemSendsGeometryChanges, true);
    }
    setZValue(m_ghost ? 10.0 : 3.0);
}

void NetLabelGraphicsItem::setCompanionTagItem(NetLabelTagGraphicsItem *tagItem) {
    m_tagItem = tagItem;
    if (m_tagItem) {
        onTagMoved(m_tagItem->pos());
    }
}

void NetLabelGraphicsItem::onTagMoved(const QPointF &tagScenePos) {
    prepareGeometryChange();
    m_tagLocalOffset = tagScenePos - pos();
    update();
}

QRectF NetLabelGraphicsItem::boundingRect() const {
    const QRectF dotRect(-6.0, -6.0, 12.0, 12.0);
    const QRectF leaderRect =
        QRectF(QPointF(0.0, 0.0), m_tagLocalOffset).normalized().adjusted(-4.0, -4.0, 4.0, 4.0);
    return dotRect.united(leaderRect);
}

QPainterPath NetLabelGraphicsItem::shape() const {
    // Selection hit-box is centered tightly on the anchor node dot
    QPainterPath path;
    path.addEllipse(QPointF(0.0, 0.0), 7.0, 7.0);
    return path;
}

void NetLabelGraphicsItem::paint(QPainter *painter,
                                 const QStyleOptionGraphicsItem *option,
                                 QWidget *widget) {
    const QPalette pal = activePalette(widget);
    const bool selected = !m_ghost && (option->state & QStyle::State_Selected);
    const QColor accent = selected ? pal.color(QPalette::Highlight) : pal.color(QPalette::Link);

    painter->save();
    if (m_ghost) {
        painter->setOpacity(0.65);
    }

    // Qucs-S style leader line ("lazo") connecting node anchor (0,0) to movable label tag
    if (!m_tagLocalOffset.isNull()) {
        QColor leaderColor = accent;
        leaderColor.setAlphaF(selected ? 0.95 : 0.72);
        painter->setPen(QPen(leaderColor, 1.3, Qt::DashLine, Qt::RoundCap));
        painter->drawLine(QPointF(0.0, 0.0), m_tagLocalOffset);
    }

    // Crisp electrical node anchor dot right at (0, 0)
    painter->setPen(QPen(accent, 1.5));
    painter->setBrush(accent);
    painter->drawEllipse(QPointF(0.0, 0.0), 3.6, 3.6);
    painter->restore();
}

QVariant NetLabelGraphicsItem::itemChange(GraphicsItemChange change, const QVariant &value) {
    if (change == ItemPositionChange && !m_ghost) {
        const QPointF snapped = snapToStep(value.toPointF(), m_gridStep);
        if (m_tagItem) {
            const QPointF delta = snapped - pos();
            if (!delta.isNull()) {
                m_tagItem->syncWithAnchorMove(delta);
            }
        }
        return snapped;
    }
    return QGraphicsItem::itemChange(change, value);
}

NetLabelTagGraphicsItem::NetLabelTagGraphicsItem(const core::NetLabel &label,
                                                 NetLabelGraphicsItem *anchorItem,
                                                 int snapStep,
                                                 bool ghost)
    : m_labelId(label.id), m_name(label.name), m_anchorItem(anchorItem),
      m_anchorScenePos(label.position), m_snapStep(snapStep), m_ghost(ghost) {
    const QFontMetricsF fm(netLabelFont());
    const qreal w = std::max<qreal>(22.0, fm.horizontalAdvance(m_name) + 12.0);
    const qreal h = std::max<qreal>(18.0, fm.height() + 4.0);
    m_tagRect = QRectF(-w / 2.0, -h / 2.0, w, h);

    setPos(m_anchorScenePos + label.textOffset);
    m_dragStartPos = pos();

    if (!m_ghost) {
        setFlag(QGraphicsItem::ItemIsSelectable, true);
        setFlag(QGraphicsItem::ItemIsMovable, true);
        setFlag(QGraphicsItem::ItemSendsGeometryChanges, true);
        setCursor(Qt::OpenHandCursor);
    }
    setZValue(m_ghost ? 10.5 : 3.8);
}

QRectF NetLabelTagGraphicsItem::boundingRect() const {
    return m_tagRect.adjusted(-1.0, -1.0, 1.0, 1.0);
}

void NetLabelTagGraphicsItem::paint(QPainter *painter,
                                    const QStyleOptionGraphicsItem *option,
                                    QWidget *widget) {
    const QPalette pal = activePalette(widget);
    const bool selected = !m_ghost && (option->state & QStyle::State_Selected);
    const QColor accent = selected ? pal.color(QPalette::Highlight) : pal.color(QPalette::Link);

    painter->save();
    if (m_ghost) {
        painter->setOpacity(0.65);
    }

    QColor bg = pal.color(QPalette::Window);
    bg.setAlphaF(0.94);
    painter->setPen(QPen(accent, selected ? 1.8 : 1.3));
    painter->setBrush(bg);
    painter->drawRoundedRect(m_tagRect, 3.0, 3.0);

    painter->setFont(netLabelFont());
    painter->setPen(selected ? pal.color(QPalette::Highlight) : pal.color(QPalette::WindowText));
    painter->drawText(m_tagRect, Qt::AlignCenter, m_name);
    painter->restore();
}

void NetLabelTagGraphicsItem::syncWithAnchorMove(const QPointF &anchorDelta) {
    m_syncingFromAnchor = true;
    m_anchorScenePos += anchorDelta;
    setPos(pos() + anchorDelta);
    m_syncingFromAnchor = false;
}

QVariant NetLabelTagGraphicsItem::itemChange(GraphicsItemChange change, const QVariant &value) {
    if (change == ItemPositionChange && !m_ghost && !m_syncingFromAnchor) {
        return snapToStep(value.toPointF(), m_snapStep);
    }
    if (change == ItemPositionHasChanged && m_anchorItem && !m_syncingFromAnchor) {
        m_anchorItem->onTagMoved(pos());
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
