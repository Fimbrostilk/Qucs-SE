#include "schematic_items.h"

#include "qucsse/plotting/plot_renderer.h"
#include "qucsse/plotting/plot_serializer.h"
#include "qucsse/schematic/schematic_canvas.h"
#include "qucsse/schematic/symbol_renderer.h"

#include <QApplication>
#include <QCursor>
#include <QFont>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QGraphicsScene>
#include <QPainter>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <QPen>
#include <QRegularExpression>
#include <QStyleOptionGraphicsItem>
#include <QTransform>
#include <QWidget>

#include <algorithm>
#include <cmath>

#ifdef QUCSSE_HAVE_QT_SVG
#include <QSvgRenderer>
#endif

namespace qucsse::schematic {

namespace {

QPalette activePalette(QWidget *widget) {
    return widget ? widget->palette() : QApplication::palette();
}

SchematicAppearance activeAppearance(QWidget *widget) {
    if (widget) {
        if (auto *canvas = qobject_cast<SchematicCanvas *>(widget->parentWidget())) {
            return canvas->appearance();
        }
    }
    return SchematicAppearance{};
}

QByteArray tintSvgForColor(const QString &svgText, const QColor &targetFg) {
    if (svgText.trimmed().isEmpty() || !targetFg.isValid()) {
        return svgText.toUtf8();
    }
    const QString targetHex = targetFg.name(QColor::HexRgb).toLower();
    QString out = svgText;

    out.replace(QStringLiteral("currentColor"), targetHex, Qt::CaseInsensitive);

    static const QRegularExpression markerRe(
        QStringLiteral("<!--\\s*qucsse-fg:(#[0-9a-fA-F]{6})\\s*-->"));
    const auto mm = markerRe.match(out);
    if (mm.hasMatch()) {
        const QString origHex = mm.captured(1);
        if (origHex.compare(targetHex, Qt::CaseInsensitive) != 0) {
            out.replace(origHex, targetHex, Qt::CaseInsensitive);
            if (origHex.size() == 7 &&
                origHex[1].toLower() == origHex[2].toLower() &&
                origHex[3].toLower() == origHex[4].toLower() &&
                origHex[5].toLower() == origHex[6].toLower()) {
                const QString shortHex =
                    QStringLiteral("#%1%2%3").arg(origHex[1], origHex[3], origHex[5]);
                const QRegularExpression shortBoundRe(
                    QStringLiteral("%1(?![0-9a-fA-F])").arg(QRegularExpression::escape(shortHex)),
                    QRegularExpression::CaseInsensitiveOption);
                out.replace(shortBoundRe, targetHex);
            }
        }
    } else {
        static const QRegularExpression attrHexRe(
            QStringLiteral("(?:fill|stroke)\\s*=\\s*['\"](#[0-9a-fA-F]{3,6})['\"]"),
            QRegularExpression::CaseInsensitiveOption);
        QSet<QString> uniqueColors;
        auto it = attrHexRe.globalMatch(out);
        while (it.hasNext()) {
            uniqueColors.insert(it.next().captured(1).toLower());
        }
        if (uniqueColors.size() == 1) {
            const QString onlyColor = *uniqueColors.constBegin();
            if (onlyColor != targetHex) {
                const QRegularExpression onlyRe(
                    QStringLiteral("%1(?![0-9a-fA-F])").arg(QRegularExpression::escape(onlyColor)),
                    QRegularExpression::CaseInsensitiveOption);
                out.replace(onlyRe, targetHex);
            }
        }
    }

    static const QRegularExpression svgTagRe(QStringLiteral("<svg\\b[^>]*>"));
    const auto sm = svgTagRe.match(out);
    if (sm.hasMatch() && !sm.captured(0).contains(QStringLiteral("fill="), Qt::CaseInsensitive)) {
        QString tag = sm.captured(0);
        tag.insert(4, QStringLiteral(" fill='%1'").arg(targetHex));
        out.replace(sm.capturedStart(0), sm.capturedLength(0), tag);
    }
    return out.toUtf8();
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

QFont annotationFont() {
    QFont f = QApplication::font();
    f.setPointSizeF(8.0);
    f.setItalic(true);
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

QString ComponentGraphicsItem::resolvedWaveformBadge() const {
    if (!m_symbol) {
        return {};
    }
    const bool isSource = (m_symbol->spice.prefix == QStringLiteral("V") ||
                           m_symbol->spice.prefix == QStringLiteral("I"));
    if (!isSource) {
        return {};
    }

    const QString mode = m_instance.waveformBadge.trimmed().toLower();
    if (mode == QStringLiteral("none")) {
        return {};
    }
    if (mode == QStringLiteral("dc") || mode == QStringLiteral("sine") ||
        mode == QStringLiteral("pulse") || mode == QStringLiteral("pwl")) {
        return mode;
    }

    // "auto": infer behavior from SPICE value expression
    const QString val = m_instance.value().toUpper();
    if (val.contains(QStringLiteral("PULSE(")) || val.contains(QStringLiteral("PULSE "))) {
        return QStringLiteral("pulse");
    }
    if (val.contains(QStringLiteral("SIN(")) || val.contains(QStringLiteral("SIN "))) {
        return QStringLiteral("sine");
    }
    if (val.contains(QStringLiteral("PWL(")) || val.contains(QStringLiteral("PWL "))) {
        return QStringLiteral("pwl");
    }
    if (val.contains(QStringLiteral("AC ")) || val.startsWith(QStringLiteral("AC"))) {
        return QStringLiteral("sine");
    }
    if (val.contains(QStringLiteral("DC")) || !val.trimmed().isEmpty()) {
        return QStringLiteral("dc");
    }
    return {};
}

void ComponentGraphicsItem::paintWaveformBadge(QPainter *painter,
                                               const QString &badge,
                                               const QPalette &pal,
                                               const SchematicAppearance &app,
                                               bool selected) const {
    if (badge.isEmpty()) {
        return;
    }

    // Small crisp badge tucked at the upper-right of the source circle
    const QRectF r(10.0, -25.0, 18.0, 13.0);
    painter->save();
    if (m_ghost) {
        painter->setOpacity(0.55);
    }

    const QColor borderColor =
        selected ? app.resolvedSelectionColor(pal) : app.resolvedWireColor(pal);
    QColor fill = app.resolvedBackground(pal);
    fill.setAlphaF(0.95);
    painter->setPen(QPen(borderColor, 1.1));
    painter->setBrush(fill);
    painter->drawRoundedRect(r, 3.0, 3.0);

    painter->setPen(QPen(selected ? app.resolvedSelectionColor(pal)
                                  : app.resolvedSymbolColor(pal),
                         1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter->setBrush(Qt::NoBrush);

    const qreal cx = r.center().x();
    const qreal cy = r.center().y();
    if (badge == QStringLiteral("pulse")) {
        QPolygonF poly;
        poly << QPointF(cx - 6.0, cy + 3.0) << QPointF(cx - 3.0, cy + 3.0)
             << QPointF(cx - 3.0, cy - 3.0) << QPointF(cx + 3.0, cy - 3.0)
             << QPointF(cx + 3.0, cy + 3.0) << QPointF(cx + 6.0, cy + 3.0);
        painter->drawPolyline(poly);
    } else if (badge == QStringLiteral("sine")) {
        QPainterPath p;
        p.moveTo(cx - 6.0, cy);
        p.cubicTo(cx - 4.0, cy - 6.5, cx - 1.5, cy - 6.5, cx, cy);
        p.cubicTo(cx + 1.5, cy + 6.5, cx + 4.0, cy + 6.5, cx + 6.0, cy);
        painter->drawPath(p);
    } else if (badge == QStringLiteral("pwl")) {
        QPolygonF poly;
        poly << QPointF(cx - 6.0, cy + 3.0) << QPointF(cx - 1.0, cy - 3.0)
             << QPointF(cx + 3.0, cy + 1.5) << QPointF(cx + 6.0, cy - 3.0);
        painter->drawPolyline(poly);
    } else if (badge == QStringLiteral("dc")) {
        painter->drawLine(QPointF(cx - 5.5, cy - 2.0), QPointF(cx + 5.5, cy - 2.0));
        painter->drawLine(QPointF(cx - 5.5, cy + 2.0), QPointF(cx - 2.5, cy + 2.0));
        painter->drawLine(QPointF(cx - 1.0, cy + 2.0), QPointF(cx + 1.5, cy + 2.0));
        painter->drawLine(QPointF(cx + 3.0, cy + 2.0), QPointF(cx + 5.5, cy + 2.0));
    }

    painter->restore();
}

QRectF ComponentGraphicsItem::boundingRect() const {
    if (!resolvedWaveformBadge().isEmpty()) {
        return m_tightBox.united(QRectF(9.0, -26.0, 20.0, 15.0));
    }
    return m_tightBox;
}

QPainterPath ComponentGraphicsItem::shape() const {
    // Hit-box remains strictly the tight symbol box (excluding labels)
    QPainterPath path;
    path.addRect(m_tightBox);
    return path;
}

void ComponentGraphicsItem::paint(QPainter *painter,
                                  const QStyleOptionGraphicsItem *option,
                                  QWidget *widget) {
    const QPalette pal = activePalette(widget);
    const SchematicAppearance app = activeAppearance(widget);
    const bool selected = !m_ghost && (option->state & QStyle::State_Selected);

    painter->save();
    painter->rotate(static_cast<qreal>(m_instance.rotationDeg));
    if (m_instance.mirrorX) {
        painter->scale(-1.0, 1.0);
    }

    if (m_symbol) {
        SymbolRenderer::paintSymbol(painter, *m_symbol, pal, selected, m_ghost, &app);
    } else {
        painter->setPen(QPen(app.resolvedSymbolColor(pal), 1.5, Qt::DashLine));
        painter->drawRect(QRectF(-20.0, -20.0, 40.0, 40.0));
    }
    painter->restore();

    paintWaveformBadge(painter, resolvedWaveformBadge(), pal, app, selected);

    if (selected) {
        painter->save();
        QColor selColor = app.resolvedSelectionColor(pal);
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
                                                     int groupGridStep,
                                                     bool ghost)
    : m_componentId(instance.id), m_snapStep(snapStep), m_groupGridStep(groupGridStep),
      m_ghost(ghost) {
    if (instance.showDesignator && !instance.designator.isEmpty()) {
        m_designator = instance.designator;
    }
    if (instance.showValue && !instance.value().isEmpty()) {
        m_value = instance.value();
    }
    if (instance.showAnnotation && !instance.annotation.trimmed().isEmpty()) {
        for (const QString &line : instance.annotation.split(QLatin1Char('\n'))) {
            if (!line.trimmed().isEmpty()) {
                m_annotationLines.push_back(line.trimmed());
            }
        }
    }

    m_hasVisibleContent =
        !m_designator.isEmpty() || !m_value.isEmpty() || !m_annotationLines.isEmpty();

    const QPointF localAnchor = computeDefaultLocalAnchor(instance, symbol);
    m_baseAnchorScenePos = instance.position + localAnchor;

    const QFontMetricsF desFm(designatorFont());
    const QFontMetricsF valFm(valueFont());
    const QFontMetricsF annFm(annotationFont());

    qreal maxW = 0.0;
    qreal totalH = 4.0;
    if (!m_designator.isEmpty()) {
        maxW = std::max(maxW, desFm.horizontalAdvance(m_designator));
        totalH += desFm.height();
    }
    if (!m_value.isEmpty()) {
        maxW = std::max(maxW, valFm.horizontalAdvance(m_value));
        totalH += valFm.height();
    }
    for (const QString &line : m_annotationLines) {
        maxW = std::max(maxW, annFm.horizontalAdvance(line));
        totalH += annFm.height();
    }

    const qreal w = std::max<qreal>(20.0, maxW) + 8.0;
    m_textBounds = QRectF(-w / 2.0, -totalH / 2.0, w, totalH);

    setPos(m_baseAnchorScenePos + instance.textOffset);
    m_dragStartPos = pos();

    // Component labels are moved exclusively via Move Component Label mode (K),
    // not by direct dragging in Select / Move mode.
    setZValue(m_ghost ? 10.5 : 3.5);
}

QRectF ComponentTextGraphicsItem::boundingRect() const {
    return m_textBounds;
}

void ComponentTextGraphicsItem::paint(QPainter *painter,
                                      const QStyleOptionGraphicsItem *option,
                                      QWidget *widget) {
    if (!m_hasVisibleContent) {
        return;
    }

    const QPalette pal = activePalette(widget);
    const SchematicAppearance app = activeAppearance(widget);
    const bool selected = !m_ghost && (option->state & QStyle::State_Selected);
    const QColor selCol = app.resolvedSelectionColor(pal);
    const QColor txtCol = app.resolvedTextColor(pal);

    painter->save();
    if (m_ghost) {
        painter->setOpacity(0.55);
    }

    if (selected) {
        QColor selColor = selCol;
        selColor.setAlphaF(0.65);
        painter->setPen(QPen(selColor, 1.0, Qt::DotLine));
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(m_textBounds.adjusted(0.5, 0.5, -0.5, -0.5), 2.0, 2.0);
    }

    qreal y = m_textBounds.top() + 2.0;
    if (!m_designator.isEmpty()) {
        const QFont f = designatorFont();
        const qreal h = QFontMetricsF(f).height();
        painter->setFont(f);
        painter->setPen(selected ? selCol : txtCol);
        painter->drawText(QRectF(m_textBounds.left(), y, m_textBounds.width(), h), Qt::AlignCenter,
                          m_designator);
        y += h;
    }

    if (!m_value.isEmpty()) {
        const QFont f = valueFont();
        const qreal h = QFontMetricsF(f).height();
        painter->setFont(f);
        QColor valColor = txtCol;
        valColor.setAlphaF(selected ? 1.0 : 0.82);
        painter->setPen(selected ? selCol : valColor);
        painter->drawText(QRectF(m_textBounds.left(), y, m_textBounds.width(), h), Qt::AlignCenter,
                          m_value);
        y += h;
    }

    if (!m_annotationLines.isEmpty()) {
        const QFont f = annotationFont();
        const qreal h = QFontMetricsF(f).height();
        painter->setFont(f);
        QColor annColor = txtCol;
        annColor.setAlphaF(selected ? 1.0 : 0.68);
        painter->setPen(selected ? selCol : annColor);
        for (const QString &line : m_annotationLines) {
            painter->drawText(QRectF(m_textBounds.left(), y, m_textBounds.width(), h),
                              Qt::AlignCenter, line);
            y += h;
        }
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
        const bool inMultiSelect = scene() && scene()->selectedItems().size() > 1;
        return snapToStep(value.toPointF(), inMultiSelect ? m_groupGridStep : m_snapStep);
    }
    return QGraphicsItem::itemChange(change, value);
}

WireGraphicsItem::WireGraphicsItem(core::WireSegment segment, int gridStep)
    : m_segment(std::move(segment)), m_gridStep(gridStep) {
    setFlag(QGraphicsItem::ItemIsSelectable, true);
    setFlag(QGraphicsItem::ItemIsMovable, true);
    setFlag(QGraphicsItem::ItemSendsGeometryChanges, true);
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
    const SchematicAppearance app = activeAppearance(widget);
    const bool selected = (option->state & QStyle::State_Selected);

    const QColor wireColor =
        selected ? app.resolvedSelectionColor(pal) : app.resolvedWireColor(pal);
    const double baseW = std::clamp(app.wireWidth, 1.0, 5.0);
    painter->setPen(QPen(wireColor, selected ? (baseW + 0.8) : baseW, Qt::SolidLine, Qt::RoundCap));
    painter->drawLine(m_segment.start, m_segment.end);
}

QVariant WireGraphicsItem::itemChange(GraphicsItemChange change, const QVariant &value) {
    if (change == ItemPositionChange) {
        return snapToStep(value.toPointF(), m_gridStep);
    }
    return QGraphicsItem::itemChange(change, value);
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
    QPainterPath path;
    path.addEllipse(QPointF(0.0, 0.0), 7.0, 7.0);
    return path;
}

void NetLabelGraphicsItem::paint(QPainter *painter,
                                 const QStyleOptionGraphicsItem *option,
                                 QWidget *widget) {
    const QPalette pal = activePalette(widget);
    const SchematicAppearance app = activeAppearance(widget);
    const bool selected = !m_ghost && (option->state & QStyle::State_Selected);
    const QColor accent =
        selected ? app.resolvedSelectionColor(pal) : app.resolvedNetLabelColor(pal);

    painter->save();
    if (m_ghost) {
        painter->setOpacity(0.65);
    }

    if (!m_tagLocalOffset.isNull()) {
        QColor leaderColor = accent;
        leaderColor.setAlphaF(selected ? 0.95 : 0.72);
        painter->setPen(QPen(leaderColor, 1.3, Qt::DashLine, Qt::RoundCap));
        painter->drawLine(QPointF(0.0, 0.0), m_tagLocalOffset);
    }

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
                                                 int groupGridStep,
                                                 bool ghost)
    : m_labelId(label.id), m_name(label.name), m_anchorItem(anchorItem),
      m_anchorScenePos(label.position), m_snapStep(snapStep), m_groupGridStep(groupGridStep),
      m_ghost(ghost) {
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
    const SchematicAppearance app = activeAppearance(widget);
    const bool selected = !m_ghost && (option->state & QStyle::State_Selected);
    const QColor accent =
        selected ? app.resolvedSelectionColor(pal) : app.resolvedNetLabelColor(pal);

    painter->save();
    if (m_ghost) {
        painter->setOpacity(0.65);
    }

    QColor bg = app.resolvedBackground(pal);
    bg.setAlphaF(0.94);
    painter->setPen(QPen(accent, selected ? 1.8 : 1.3));
    painter->setBrush(bg);
    painter->drawRoundedRect(m_tagRect, 3.0, 3.0);

    painter->setFont(netLabelFont());
    painter->setPen(selected ? app.resolvedSelectionColor(pal) : app.resolvedTextColor(pal));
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
        const bool inMultiSelect = scene() && scene()->selectedItems().size() > 1;
        return snapToStep(value.toPointF(), inMultiSelect ? m_groupGridStep : m_snapStep);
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
    const SchematicAppearance app = activeAppearance(widget);
    painter->setPen(Qt::NoPen);
    painter->setBrush(app.resolvedJunctionColor(pal));
    painter->drawEllipse(QPointF(0.0, 0.0), 3.6, 3.6);
}

EmbeddedPlotGraphicsItem::EmbeddedPlotGraphicsItem(core::EmbeddedPlotInstance instance,
                                                   const simulation::SimulationDataset *dataset,
                                                   int gridStep)
    : m_instance(std::move(instance)), m_gridStep(gridStep) {
    if (auto parsed = plotting::PlotSerializer::fromJson(m_instance.figureJson)) {
        m_figureConfig = std::move(*parsed);
    }
    refreshDataset(dataset);

    setPos(m_instance.position);
    m_dragStartPos = pos();
    setFlag(QGraphicsItem::ItemIsSelectable, true);
    setFlag(QGraphicsItem::ItemIsMovable, true);
    setFlag(QGraphicsItem::ItemSendsGeometryChanges, true);
    setZValue(0.5);
}

void EmbeddedPlotGraphicsItem::refreshDataset(const simulation::SimulationDataset *dataset) {
    const simulation::SimulationPlot *srcPlot = nullptr;
    if (dataset) {
        for (const auto &p : dataset->plots) {
            if (p.plotName.compare(m_figureConfig.sourcePlotName, Qt::CaseInsensitive) == 0) {
                srcPlot = &p;
                break;
            }
        }
        if (!srcPlot && !dataset->plots.isEmpty()) {
            srcPlot = &dataset->plots.first();
        }
    }
    m_evaluated = plotting::EvaluatedFigure::evaluate(m_figureConfig, srcPlot);
    update();
}

QRectF EmbeddedPlotGraphicsItem::boundingRect() const {
    return QRectF(0.0, 0.0, m_instance.size.width(), m_instance.size.height())
        .adjusted(-2.0, -2.0, 2.0, 2.0);
}

void EmbeddedPlotGraphicsItem::paint(QPainter *painter,
                                     const QStyleOptionGraphicsItem *option,
                                     QWidget *widget) {
    const QPalette pal = activePalette(widget);
    const QRectF rect(0.0, 0.0, m_instance.size.width(), m_instance.size.height());
    const bool selected = (option->state & QStyle::State_Selected);

    plotting::PlotRenderer::render(painter, rect, m_figureConfig, m_evaluated, pal);

    painter->save();
    painter->setPen(QPen(selected ? pal.color(QPalette::Highlight) : pal.color(QPalette::Mid),
                         selected ? 2.0 : 1.0, selected ? Qt::DashLine : Qt::SolidLine));
    painter->setBrush(Qt::NoBrush);
    painter->drawRect(rect);
    painter->restore();
}

QVariant EmbeddedPlotGraphicsItem::itemChange(GraphicsItemChange change, const QVariant &value) {
    if (change == ItemPositionChange) {
        return snapToStep(value.toPointF(), m_gridStep);
    }
    return QGraphicsItem::itemChange(change, value);
}

namespace {

QFont codeBlockTitleFont() {
    QFont f = QApplication::font();
    f.setPointSizeF(8.5);
    f.setBold(true);
    return f;
}

QFont codeBlockBadgeFont() {
    QFont f = QApplication::font();
    f.setPointSizeF(7.2);
    f.setBold(true);
    return f;
}

QFont codeBlockBodyFont() {
    QFont f = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    f.setPointSizeF(8.5);
    return f;
}

CodeCardTheme fallbackCodeTheme(const QPalette &pal, const SchematicAppearance *app = nullptr) {
    CodeCardTheme t;
    const QColor base = pal.color(QPalette::Base);
    const bool isDark = base.lightness() < 128;
    t.background = base;
    t.headerBackground = isDark ? base.lighter(126) : base.darker(106);
    t.border = pal.color(QPalette::Mid);
    t.foreground = pal.color(QPalette::Text);
    t.accent = pal.color(QPalette::Highlight);
    t.muted = isDark ? QColor(145, 155, 168) : QColor(115, 125, 138);
    if (app && app->overrideCardColors) {
        if (app->cardBackground.isValid()) t.background = app->cardBackground;
        if (app->cardHeaderBackground.isValid()) {
            t.headerBackground = app->cardHeaderBackground;
        } else if (app->cardBackground.isValid()) {
            const bool dk = app->cardBackground.lightness() < 128;
            t.headerBackground = dk ? app->cardBackground.lighter(126)
                                    : app->cardBackground.darker(108);
        }
        if (app->cardBorder.isValid()) t.border = app->cardBorder;
        if (app->cardText.isValid()) t.foreground = app->cardText;
        t.accent = app->resolvedSelectionColor(pal);
    }
    return t;
}

CodeCardTheme resolvedCardTheme(const QPalette &pal,
                                const SchematicAppearance &app,
                                const ICodeSyntaxProvider *syntaxProvider = nullptr) {
    CodeCardTheme t =
        syntaxProvider ? syntaxProvider->theme(pal) : fallbackCodeTheme(pal, &app);
    if (app.overrideCardColors) {
        if (app.cardBackground.isValid()) t.background = app.cardBackground;
        if (app.cardHeaderBackground.isValid()) {
            t.headerBackground = app.cardHeaderBackground;
        } else if (app.cardBackground.isValid()) {
            const bool dk = app.cardBackground.lightness() < 128;
            t.headerBackground = dk ? app.cardBackground.lighter(126)
                                    : app.cardBackground.darker(108);
        }
        if (app.cardBorder.isValid()) t.border = app.cardBorder;
        if (app.cardText.isValid()) t.foreground = app.cardText;
        t.accent = app.resolvedSelectionColor(pal);
    }
    return t;
}

QList<HighlightedCodeLine> fallbackHighlightLines(const QString &code, const QPalette &pal) {
    const CodeCardTheme t = fallbackCodeTheme(pal);
    QList<HighlightedCodeLine> out;
    const QStringList lines = code.split(QRegularExpression(QStringLiteral("\\r?\\n")));
    for (const QString &l : lines) {
        HighlightedCodeLine hl;
        hl.text = l;
        hl.spans.push_back({0, static_cast<int>(l.size()), t.foreground, false, false});
        out.push_back(std::move(hl));
    }
    return out;
}

} // namespace

CodeBlockGraphicsItem::CodeBlockGraphicsItem(core::CodeBlockInstance instance,
                                             const ICodeSyntaxProvider *syntaxProvider,
                                             int gridStep,
                                             bool ghost)
    : m_instance(std::move(instance)), m_syntaxProvider(syntaxProvider), m_gridStep(gridStep),
      m_ghost(ghost) {
    refreshLayout();
    setPos(m_instance.position);
    m_dragStartPos = pos();

    if (!m_ghost) {
        setFlag(QGraphicsItem::ItemIsSelectable, true);
        setFlag(QGraphicsItem::ItemIsMovable, true);
        setFlag(QGraphicsItem::ItemSendsGeometryChanges, true);
    }
    setZValue(m_ghost ? 10.0 : 1.5);
}

void CodeBlockGraphicsItem::setSyntaxProvider(const ICodeSyntaxProvider *provider) {
    m_syntaxProvider = provider;
    update();
}

void CodeBlockGraphicsItem::refreshLayout() {
    prepareGeometryChange();

    const QFontMetricsF titleFm(codeBlockTitleFont());
    const QFontMetricsF bodyFm(codeBlockBodyFont());

    const QString displayTitle =
        m_instance.title.trimmed().isEmpty() ? QStringLiteral("SPICE Directives") : m_instance.title.trimmed();

    qreal headerW = 36.0 + titleFm.horizontalAdvance(displayTitle) + 18.0;
    if (!m_instance.enabled) {
        headerW += 36.0;
    }
    if (m_instance.placement == core::CodeBlockPlacement::Header) {
        headerW += 36.0;
    }
    if (!m_instance.showCode) {
        headerW += 48.0;
    }

    constexpr qreal kHeaderH = 24.0;
    constexpr qreal kPadX = 10.0;
    constexpr qreal kPadY = 7.0;

    if (!m_instance.showCode) {
        m_cardRect = QRectF(0.0, 0.0, std::max<qreal>(140.0, std::ceil(headerW)), kHeaderH);
        return;
    }

    const QString effective = m_instance.effectiveSpiceCode();
    const QStringList lines = effective.trimmed().isEmpty()
                                  ? QStringList{QStringLiteral("Double-click to edit SPICE directives...")}
                                  : effective.split(QRegularExpression(QStringLiteral("\\r?\\n")));

    qreal maxLineW = 0.0;
    for (const QString &l : lines) {
        maxLineW = std::max(maxLineW, bodyFm.horizontalAdvance(l));
    }

    const qreal width = std::max({180.0, std::ceil(headerW), std::ceil(maxLineW + kPadX * 2.0)});
    const qreal lineH = std::max<qreal>(14.0, bodyFm.lineSpacing());
    const qreal bodyH = std::max<qreal>(24.0, lines.size() * lineH + kPadY * 2.0);
    m_cardRect = QRectF(0.0, 0.0, width, kHeaderH + bodyH);
}

QRectF CodeBlockGraphicsItem::boundingRect() const {
    return m_cardRect.adjusted(-2.5, -2.5, 2.5, 2.5);
}

void CodeBlockGraphicsItem::paint(QPainter *painter,
                                  const QStyleOptionGraphicsItem *option,
                                  QWidget *widget) {
    const QPalette pal = activePalette(widget);
    const SchematicAppearance app = activeAppearance(widget);
    const bool selected = !m_ghost && (option->state & QStyle::State_Selected);
    const CodeCardTheme theme = resolvedCardTheme(pal, app, m_syntaxProvider);

    painter->save();
    if (m_ghost) {
        painter->setOpacity(0.58);
    } else if (!m_instance.enabled) {
        painter->setOpacity(0.55);
    }

    constexpr qreal kRadius = 6.0;
    constexpr qreal kHeaderH = 24.0;

    // Card background
    QPainterPath cardPath;
    cardPath.addRoundedRect(m_cardRect, kRadius, kRadius);

    painter->setPen(Qt::NoPen);
    painter->setBrush(m_instance.showCode ? theme.background : theme.headerBackground);
    painter->drawPath(cardPath);

    // Header background clipped to card rounded rect
    painter->save();
    painter->setClipPath(cardPath);
    const QRectF headerRect(m_cardRect.left(), m_cardRect.top(), m_cardRect.width(), kHeaderH);
    painter->setBrush(theme.headerBackground);
    painter->drawRect(headerRect);

    if (m_instance.showCode) {
        QColor divider = theme.border;
        divider.setAlphaF(0.6);
        painter->setPen(QPen(divider, 1.0));
        painter->drawLine(QPointF(m_cardRect.left(), kHeaderH),
                          QPointF(m_cardRect.right(), kHeaderH));
    }
    painter->restore();

    // Header left icon badge ("</>" for SPICE code, "fx" for Equations, "λ" for Lcapy)
    const QFont badgeFont = codeBlockBadgeFont();
    painter->setFont(badgeFont);
    const QRectF iconRect(m_cardRect.left() + 7.0, m_cardRect.top() + 4.5, 22.0, 15.0);
    const QColor badgeCol = m_instance.isEquationsBlock()
                                ? QColor(126, 206, 134)
                                : (m_instance.isLcapyBlock() ? QColor(196, 138, 245) : theme.accent);
    QColor iconFill = badgeCol;
    iconFill.setAlphaF(0.18);
    painter->setPen(QPen(badgeCol, 0.9));
    painter->setBrush(iconFill);
    painter->drawRoundedRect(iconRect, 3.0, 3.0);
    painter->setPen(badgeCol);
    const QString badgeTxt = m_instance.isEquationsBlock()
                                 ? QStringLiteral("fx")
                                 : (m_instance.isLcapyBlock() ? QStringLiteral("λ")
                                                              : QStringLiteral("</>"));
    painter->drawText(iconRect, Qt::AlignCenter, badgeTxt);

    // Right-side status pills
    qreal pillRight = m_cardRect.right() - 6.0;
    auto drawPill = [&](const QString &text, const QColor &col) {
        const QFontMetricsF fm(badgeFont);
        const qreal pw = fm.horizontalAdvance(text) + 10.0;
        const QRectF pr(pillRight - pw, m_cardRect.top() + 5.0, pw, 14.0);
        QColor bg = col;
        bg.setAlphaF(0.18);
        painter->setPen(QPen(col, 0.8));
        painter->setBrush(bg);
        painter->drawRoundedRect(pr, 3.0, 3.0);
        painter->setPen(col);
        painter->drawText(pr, Qt::AlignCenter, text);
        pillRight -= (pw + 4.0);
    };

    if (!m_instance.enabled) {
        drawPill(QStringLiteral("OFF"), QColor(210, 82, 82));
    }
    if (!m_instance.showCode) {
        drawPill(QStringLiteral("HIDDEN"), theme.muted);
    }
    if (!m_instance.isEquationsBlock() && !m_instance.isLcapyBlock() &&
        m_instance.placement == core::CodeBlockPlacement::Header) {
        drawPill(QStringLiteral("HDR"), theme.accent);
    }

    // Header title
    QFont titleFont = codeBlockTitleFont();
    if (!m_instance.enabled) {
        titleFont.setStrikeOut(true);
    }
    painter->setFont(titleFont);
    painter->setPen(theme.foreground);
    const QString displayTitle =
        m_instance.title.trimmed().isEmpty() ? QStringLiteral("SPICE Directives") : m_instance.title.trimmed();
    const QRectF titleRect(iconRect.right() + 6.0, m_cardRect.top(),
                           std::max<qreal>(10.0, pillRight - iconRect.right() - 8.0), kHeaderH);
    painter->drawText(titleRect, Qt::AlignVCenter | Qt::AlignLeft, displayTitle);

    // Body highlighted SPICE code
    if (m_instance.showCode) {
        const QFont baseCodeFont = codeBlockBodyFont();
        const QFontMetricsF fm(baseCodeFont);
        const qreal lineH = std::max<qreal>(14.0, fm.lineSpacing());
        const qreal startX = m_cardRect.left() + 10.0;
        qreal baselineY = kHeaderH + 7.0 + fm.ascent();

        const QString effective = m_instance.effectiveSpiceCode();
        if (effective.trimmed().isEmpty()) {
            QFont emptyFont = baseCodeFont;
            emptyFont.setItalic(true);
            painter->setFont(emptyFont);
            painter->setPen(theme.muted);
            painter->drawText(
                QPointF(startX, baselineY),
                m_instance.isLcapyBlock() ? QStringLiteral("Double-click to edit Lcapy code...")
                                          : QStringLiteral("Double-click to edit directives..."));
        } else {
            const QString syntaxMode =
                m_instance.isLcapyBlock() ? QStringLiteral("Python") : QStringLiteral("SPICE");
            const QList<HighlightedCodeLine> highlighted =
                m_syntaxProvider ? m_syntaxProvider->highlightCode(effective, syntaxMode, pal)
                                 : fallbackHighlightLines(effective, pal);

            for (const auto &hl : highlighted) {
                qreal x = startX;
                if (hl.spans.isEmpty()) {
                    painter->setFont(baseCodeFont);
                    painter->setPen(theme.foreground);
                    painter->drawText(QPointF(x, baselineY), hl.text);
                } else {
                    int cursor = 0;
                    // Sort spans by start offset just in case
                    QList<CodeColorSpan> sortedSpans = hl.spans;
                    std::stable_sort(sortedSpans.begin(), sortedSpans.end(),
                                     [](const CodeColorSpan &a, const CodeColorSpan &b) {
                                         return a.start < b.start;
                                     });
                    for (const auto &sp : sortedSpans) {
                        const int sStart = std::clamp(sp.start, 0, static_cast<int>(hl.text.size()));
                        if (sStart > cursor) {
                            const QString gap = hl.text.mid(cursor, sStart - cursor);
                            painter->setFont(baseCodeFont);
                            painter->setPen(theme.foreground);
                            painter->drawText(QPointF(x, baselineY), gap);
                            x += fm.horizontalAdvance(gap);
                            cursor = sStart;
                        }
                        const int sEnd = std::clamp(sp.start + sp.length, cursor,
                                                    static_cast<int>(hl.text.size()));
                        if (sEnd > cursor) {
                            const QString chunk = hl.text.mid(cursor, sEnd - cursor);
                            QFont spanFont = baseCodeFont;
                            spanFont.setBold(sp.bold);
                            spanFont.setItalic(sp.italic);
                            painter->setFont(spanFont);
                            painter->setPen(sp.color.isValid() ? sp.color : theme.foreground);
                            painter->drawText(QPointF(x, baselineY), chunk);
                            x += QFontMetricsF(spanFont).horizontalAdvance(chunk);
                            cursor = sEnd;
                        }
                    }
                    if (cursor < hl.text.size()) {
                        const QString tail = hl.text.mid(cursor);
                        painter->setFont(baseCodeFont);
                        painter->setPen(theme.foreground);
                        painter->drawText(QPointF(x, baselineY), tail);
                    }
                }
                baselineY += lineH;
            }
        }
    }

    // Outer card border
    const QColor borderCol = selected ? app.resolvedSelectionColor(pal) : theme.border;
    painter->setPen(QPen(borderCol, selected ? 2.0 : 1.15,
                         selected ? Qt::SolidLine : Qt::SolidLine));
    painter->setBrush(Qt::NoBrush);
    painter->drawPath(cardPath);

    painter->restore();
}

QVariant CodeBlockGraphicsItem::itemChange(GraphicsItemChange change, const QVariant &value) {
    if (change == ItemPositionChange && !m_ghost) {
        return snapToStep(value.toPointF(), m_gridStep);
    }
    return QGraphicsItem::itemChange(change, value);
}

ResultTableGraphicsItem::ResultTableGraphicsItem(core::ResultTableInstance instance,
                                                 const simulation::SimulationDataset *dataset,
                                                 const plotting::CalculationContext *context,
                                                 int gridStep,
                                                 bool ghost)
    : m_instance(std::move(instance)), m_gridStep(gridStep), m_ghost(ghost) {
    refreshResults(dataset, context);
    setPos(m_instance.position);
    m_dragStartPos = pos();
    if (!m_ghost) {
        setFlag(QGraphicsItem::ItemIsSelectable, true);
        setFlag(QGraphicsItem::ItemIsMovable, true);
        setFlag(QGraphicsItem::ItemSendsGeometryChanges, true);
    }
    setZValue(m_ghost ? 10.0 : 1.6);
}

void ResultTableGraphicsItem::refreshResults(const simulation::SimulationDataset *dataset,
                                             const plotting::CalculationContext *context) {
    static const simulation::SimulationDataset kEmptyDs;
    static const plotting::CalculationContext kEmptyCtx;
    m_evaluated = plotting::CalculationEngine::evaluateResultTable(
        m_instance, dataset ? *dataset : kEmptyDs, context ? *context : kEmptyCtx,
        /*clampSweepRows=*/true);
    computeLayout();
    update();
}

void ResultTableGraphicsItem::computeLayout() {
    prepareGeometryChange();
    const QFontMetricsF titleFm(codeBlockTitleFont());
    const QFontMetricsF cellFm(codeBlockBodyFont());

    const int cols = std::max(1, static_cast<int>(m_evaluated.columnHeaders.size()));
    m_colWidths.fill(70.0, cols);
    for (int c = 0; c < m_evaluated.columnHeaders.size(); ++c) {
        m_colWidths[c] =
            std::max<qreal>(m_colWidths[c], cellFm.horizontalAdvance(m_evaluated.columnHeaders.at(c)) + 18.0);
    }
    for (const auto &row : m_evaluated.rows) {
        for (int c = 0; c < row.size() && c < cols; ++c) {
            m_colWidths[c] =
                std::max<qreal>(m_colWidths[c], cellFm.horizontalAdvance(row.at(c)) + 18.0);
        }
    }

    qreal totalW = 0.0;
    for (qreal w : m_colWidths) totalW += w;
    const QString dispTitle =
        m_instance.title.trimmed().isEmpty() ? QStringLiteral("Calculations") : m_instance.title.trimmed();
    totalW = std::max({220.0, totalW, titleFm.horizontalAdvance(dispTitle) + 90.0});
    if (cols > 0) {
        qreal sumW = 0.0;
        for (qreal w : m_colWidths) sumW += w;
        if (totalW > sumW) {
            m_colWidths.last() += (totalW - sumW);
        }
    }

    constexpr qreal kTitleH = 24.0;
    constexpr qreal kColHdrH = 20.0;
    const qreal rowH = std::max<qreal>(18.0, cellFm.lineSpacing() + 4.0);
    const int nRows = std::max(1, static_cast<int>(m_evaluated.rows.size()));
    const qreal totalH = kTitleH + kColHdrH + nRows * rowH + 6.0;
    m_cardRect = QRectF(0.0, 0.0, std::ceil(totalW), std::ceil(totalH));
}

QRectF ResultTableGraphicsItem::boundingRect() const {
    return m_cardRect.adjusted(-2.5, -2.5, 2.5, 2.5);
}

void ResultTableGraphicsItem::paint(QPainter *painter,
                                    const QStyleOptionGraphicsItem *option,
                                    QWidget *widget) {
    const QPalette pal = activePalette(widget);
    const SchematicAppearance app = activeAppearance(widget);
    const bool selected = !m_ghost && (option->state & QStyle::State_Selected);
    const CodeCardTheme theme = fallbackCodeTheme(pal, &app);

    painter->save();
    if (m_ghost) {
        painter->setOpacity(0.58);
    }

    constexpr qreal kRadius = 6.0;
    constexpr qreal kTitleH = 24.0;
    constexpr qreal kColHdrH = 20.0;

    QPainterPath cardPath;
    cardPath.addRoundedRect(m_cardRect, kRadius, kRadius);

    painter->setPen(Qt::NoPen);
    painter->setBrush(theme.background);
    painter->drawPath(cardPath);

    painter->save();
    painter->setClipPath(cardPath);

    // Title bar
    painter->setBrush(theme.headerBackground);
    painter->drawRect(QRectF(0.0, 0.0, m_cardRect.width(), kTitleH));

    // Σ badge
    const QFont badgeFont = codeBlockBadgeFont();
    painter->setFont(badgeFont);
    const QRectF iconRect(7.0, 4.5, 20.0, 15.0);
    QColor badgeBg = theme.accent;
    badgeBg.setAlphaF(0.18);
    painter->setPen(QPen(theme.accent, 0.9));
    painter->setBrush(badgeBg);
    painter->drawRoundedRect(iconRect, 3.0, 3.0);
    painter->setPen(theme.accent);
    painter->drawText(iconRect, Qt::AlignCenter, QStringLiteral("Σ"));

    // Title text
    painter->setFont(codeBlockTitleFont());
    painter->setPen(theme.foreground);
    const QString dispTitle =
        m_instance.title.trimmed().isEmpty() ? QStringLiteral("Calculations") : m_instance.title.trimmed();
    painter->drawText(QRectF(iconRect.right() + 6.0, 0.0, m_cardRect.width() - 40.0, kTitleH),
                      Qt::AlignVCenter | Qt::AlignLeft, dispTitle);

    // Column header strip
    QColor colHdrBg = theme.headerBackground;
    colHdrBg.setAlphaF(0.55);
    painter->setPen(Qt::NoPen);
    painter->setBrush(colHdrBg);
    painter->drawRect(QRectF(0.0, kTitleH, m_cardRect.width(), kColHdrH));

    QFont hdrFont = codeBlockBodyFont();
    hdrFont.setBold(true);
    painter->setFont(hdrFont);
    painter->setPen(theme.muted);
    qreal x = 0.0;
    for (int c = 0; c < m_evaluated.columnHeaders.size() && c < m_colWidths.size(); ++c) {
        const qreal w = m_colWidths.at(c);
        const int align = (c == 0) ? (Qt::AlignLeft | Qt::AlignVCenter)
                                   : (Qt::AlignRight | Qt::AlignVCenter);
        painter->drawText(QRectF(x + 8.0, kTitleH, w - 16.0, kColHdrH), align,
                          m_evaluated.columnHeaders.at(c));
        x += w;
    }

    // Divider line
    QColor divCol = theme.border;
    divCol.setAlphaF(0.5);
    painter->setPen(QPen(divCol, 1.0));
    painter->drawLine(QPointF(0.0, kTitleH + kColHdrH),
                      QPointF(m_cardRect.width(), kTitleH + kColHdrH));

    // Data rows
    const QFont cellFont = codeBlockBodyFont();
    const QFontMetricsF cellFm(cellFont);
    const qreal rowH = std::max<qreal>(18.0, cellFm.lineSpacing() + 4.0);
    qreal y = kTitleH + kColHdrH + 2.0;

    if (m_evaluated.rows.isEmpty()) {
        QFont italicF = cellFont;
        italicF.setItalic(true);
        painter->setFont(italicF);
        painter->setPen(theme.muted);
        painter->drawText(QRectF(8.0, y, m_cardRect.width() - 16.0, rowH),
                          Qt::AlignLeft | Qt::AlignVCenter,
                          QStringLiteral("Run F5 or double-click to add expressions..."));
    } else {
        QColor zebra = theme.headerBackground;
        zebra.setAlphaF(0.32);
        painter->setFont(cellFont);
        for (int r = 0; r < m_evaluated.rows.size(); ++r) {
            if (r % 2 == 1) {
                painter->setPen(Qt::NoPen);
                painter->setBrush(zebra);
                painter->drawRect(QRectF(0.0, y, m_cardRect.width(), rowH));
            }
            const auto &row = m_evaluated.rows.at(r);
            qreal cx = 0.0;
            for (int c = 0; c < row.size() && c < m_colWidths.size(); ++c) {
                const qreal w = m_colWidths.at(c);
                const int align = (c == 0) ? (Qt::AlignLeft | Qt::AlignVCenter)
                                           : (Qt::AlignRight | Qt::AlignVCenter);
                painter->setPen(c == 0 ? theme.accent : theme.foreground);
                painter->drawText(QRectF(cx + 8.0, y, w - 16.0, rowH), align, row.at(c));
                cx += w;
            }
            y += rowH;
        }
    }

    painter->restore();

    // Outer border
    painter->setPen(QPen(selected ? app.resolvedSelectionColor(pal) : theme.border,
                         selected ? 2.0 : 1.15));
    painter->setBrush(Qt::NoBrush);
    painter->drawPath(cardPath);
    painter->restore();
}

QVariant ResultTableGraphicsItem::itemChange(GraphicsItemChange change, const QVariant &value) {
    if (change == ItemPositionChange && !m_ghost) {
        return snapToStep(value.toPointF(), m_gridStep);
    }
    return QGraphicsItem::itemChange(change, value);
}

// =============================================================================
// SymbolicCardGraphicsItem (Live Display, Lcapy Output/Diagram & TeX Blocks)
// =============================================================================

SymbolicCardGraphicsItem::SymbolicCardGraphicsItem(core::SymbolicCardInstance instance,
                                                   int gridStep,
                                                   bool ghost)
    : m_instance(std::move(instance)), m_gridStep(gridStep), m_ghost(ghost) {
    setPos(m_instance.position);
    setZValue(ghost ? 10.0 : -0.4);
    if (!ghost) {
        setFlags(ItemIsSelectable | ItemIsMovable | ItemSendsGeometryChanges);
    }
    setCachedSvg(m_instance.cachedSvg);
}

SymbolicCardGraphicsItem::~SymbolicCardGraphicsItem() = default;

void SymbolicCardGraphicsItem::updateLiveContent(const QString &summaryText,
                                                 const QString &latex,
                                                 const QString &svg,
                                                 const QString &runtimeStatus) {
    m_instance.summaryText = summaryText;
    m_instance.latex = latex;
    m_instance.runtimeStatus = runtimeStatus;
    setCachedSvg(svg);
}

QString SymbolicCardGraphicsItem::defaultDisplayTitle() const {
    if (!m_instance.title.trimmed().isEmpty()) {
        return m_instance.title.trimmed();
    }
    if (m_instance.analysisType == QStringLiteral("tex_block")) {
        return QStringLiteral("TeX");
    }
    if (m_instance.analysisType == QStringLiteral("live_show")) {
        return QStringLiteral("Lcapy Output");
    }
    if (m_instance.analysisType == QStringLiteral("live_draw")) {
        return QStringLiteral("Lcapy Diagram");
    }
    if (m_instance.analysisType == QStringLiteral("live_vars")) {
        return QStringLiteral("Variables");
    }
    return QStringLiteral("Symbolic Result");
}

QString SymbolicCardGraphicsItem::metaTagText() const {
    if (m_instance.analysisType == QStringLiteral("tex_block")) {
        return QStringLiteral("TeX");
    }
    if (m_instance.analysisType == QStringLiteral("live_show")) {
        const QString f = m_instance.targetFilter.trimmed();
        return f.isEmpty() ? QStringLiteral("Live · show()") : QStringLiteral("show: %1").arg(f);
    }
    if (m_instance.analysisType == QStringLiteral("live_draw")) {
        const QString f = m_instance.targetFilter.trimmed();
        return f.isEmpty() ? QStringLiteral("Live · draw()") : QStringLiteral("draw: %1").arg(f);
    }
    if (m_instance.analysisType == QStringLiteral("live_vars")) {
        return QStringLiteral("Live · Vars");
    }
    if (m_instance.analysisType == QStringLiteral("diagram")) {
        return QStringLiteral("Diagram");
    }
    if (!m_instance.omegaValue.trimmed().isEmpty()) {
        return (m_instance.omegaUnit.compare(QStringLiteral("Hz"), Qt::CaseInsensitive) == 0)
                   ? QStringLiteral("f=%1 Hz").arg(m_instance.omegaValue.trimmed())
                   : QStringLiteral("ω=%1 rad/s").arg(m_instance.omegaValue.trimmed());
    }
    return m_instance.symbolicValues ? QStringLiteral("Symbolic") : QStringLiteral("Numeric");
}

QStringList SymbolicCardGraphicsItem::fallbackBodyLines() const {
    if (m_instance.isTexBlock()) {
        QStringList out;
        if (!m_instance.texCode.trimmed().isEmpty()) {
            out = m_instance.texCode.trimmed().split(QRegularExpression(QStringLiteral("\\r?\\n")));
            if (out.size() > 6) {
                out = out.mid(0, 6);
                out << QStringLiteral("...");
            }
        } else {
            out << QStringLiteral("Double-click to write LaTeX equation...");
        }
        return out;
    }
    if (!m_instance.summaryText.trimmed().isEmpty()) {
        return m_instance.summaryText.split(QLatin1Char('\n'));
    }
    if (!m_instance.runtimeStatus.trimmed().isEmpty()) {
        return {m_instance.runtimeStatus.trimmed()};
    }
    if (m_instance.analysisType == QStringLiteral("live_show")) {
        return {QStringLiteral("Press F5 (Lcapy) to display show() output...")};
    }
    if (m_instance.analysisType == QStringLiteral("live_draw")) {
        return {QStringLiteral("Press F5 (Lcapy) to display draw() diagram...")};
    }
    if (m_instance.analysisType == QStringLiteral("live_vars")) {
        const QString vars = m_instance.variablesText.trimmed();
        if (vars.isEmpty()) {
            return {QStringLiteral("Press F5 to display variables (all computed)...")};
        }
        return {QStringLiteral("Press F5 to display: %1").arg(vars.simplified())};
    }
    return {QStringLiteral("(empty)")};
}

bool SymbolicCardGraphicsItem::useFramelessSvg() const {
    return !m_instance.showFrame && !m_ghost && m_hasValidSvg &&
           m_instance.runtimeStatus.trimmed().isEmpty();
}

void SymbolicCardGraphicsItem::setCachedSvg(const QString &svg) {
    m_instance.cachedSvg = svg;
    m_hasValidSvg = false;
    m_svgTargetSize = QSizeF();
    m_renderedFgColor = QColor();
#ifdef QUCSSE_HAVE_QT_SVG
    if (!svg.trimmed().isEmpty()) {
        if (!m_svgRenderer) {
            m_svgRenderer = std::make_unique<QSvgRenderer>();
        }
        if (m_svgRenderer->load(svg.toUtf8()) && m_svgRenderer->isValid()) {
            const QSizeF defSize = m_svgRenderer->defaultSize();
            if (defSize.width() > 1.0 && defSize.height() > 1.0) {
                const qreal baseScale = 1.18;
                const qreal maxW = 580.0;
                const qreal scale =
                    (defSize.width() * baseScale > maxW) ? (maxW / defSize.width()) : baseScale;
                m_svgTargetSize = QSizeF(defSize.width() * scale, defSize.height() * scale);
                m_hasValidSvg = true;
            }
        }
    }
#endif
    computeLayout();
    update();
}

void SymbolicCardGraphicsItem::computeLayout() {
    prepareGeometryChange();
    const QFontMetricsF titleFm(codeBlockTitleFont());
    const QFontMetricsF bodyFm(codeBlockBodyFont());

    if (useFramelessSvg()) {
        constexpr qreal kPad = 8.0;
        m_cardRect = QRectF(0.0, 0.0, std::ceil(m_svgTargetSize.width() + kPad * 2.0),
                            std::ceil(m_svgTargetSize.height() + kPad * 2.0));
        return;
    }

    const QString dispTitle = defaultDisplayTitle();
    const QString metaTag = metaTagText();

    constexpr qreal kTitleH = 24.0;
    constexpr qreal kPadX = 12.0;
    constexpr qreal kPadY = 10.0;
    const qreal badgeW = m_instance.isTexBlock() ? 30.0 : 22.0;
    const qreal headerMinW = badgeW + 18.0 + titleFm.horizontalAdvance(dispTitle) + 18.0 +
                             bodyFm.horizontalAdvance(metaTag) + 14.0;

    qreal bodyW = 240.0;
    qreal bodyH = 28.0;
    if (m_hasValidSvg) {
        bodyW = std::max<qreal>(220.0, m_svgTargetSize.width() + kPadX * 2.0);
        bodyH = std::max<qreal>(32.0, m_svgTargetSize.height() + kPadY * 2.0);
    } else {
        const QStringList lines = fallbackBodyLines();
        qreal maxLineW = 200.0;
        for (const QString &ln : lines) {
            maxLineW =
                std::max<qreal>(maxLineW, std::min<qreal>(540.0, bodyFm.horizontalAdvance(ln)));
        }
        const qreal lineH = std::max<qreal>(16.0, bodyFm.lineSpacing() + 3.0);
        bodyW = maxLineW + kPadX * 2.0;
        bodyH = std::max<qreal>(1, lines.size()) * lineH + kPadY * 2.0;
    }

    const bool hasStatusFooter =
        !m_instance.runtimeStatus.trimmed().isEmpty() &&
        (m_hasValidSvg || !m_instance.summaryText.trimmed().isEmpty() || m_instance.isTexBlock());
    const qreal statusH = hasStatusFooter ? std::max<qreal>(18.0, bodyFm.lineSpacing() + 6.0) : 0.0;

    const qreal totalW = std::max({240.0, headerMinW, bodyW});
    const qreal totalH = kTitleH + bodyH + statusH;
    m_cardRect = QRectF(0.0, 0.0, std::ceil(totalW), std::ceil(totalH));
}

QRectF SymbolicCardGraphicsItem::boundingRect() const {
    return m_cardRect.adjusted(-2.5, -2.5, 2.5, 2.5);
}

void SymbolicCardGraphicsItem::paint(QPainter *painter,
                                     const QStyleOptionGraphicsItem *option,
                                     QWidget *widget) {
    const QPalette pal = activePalette(widget);
    const SchematicAppearance app = activeAppearance(widget);
    const bool selected = !m_ghost && (option->state & QStyle::State_Selected);
    const CodeCardTheme theme = fallbackCodeTheme(pal, &app);

#ifdef QUCSSE_HAVE_QT_SVG
    // Dynamically re-tint cached SVGs to match active light/dark theme without recompiling LaTeX
    if (m_hasValidSvg && m_svgRenderer && !m_instance.cachedSvg.isEmpty()) {
        const QColor desiredFg =
            useFramelessSvg() ? app.resolvedTextColor(pal) : theme.foreground;
        if (desiredFg.isValid() && desiredFg != m_renderedFgColor) {
            const QByteArray tinted = tintSvgForColor(m_instance.cachedSvg, desiredFg);
            if (m_svgRenderer->load(tinted) && m_svgRenderer->isValid()) {
                m_renderedFgColor = desiredFg;
            }
        }
    }
#endif

    painter->save();
    if (m_ghost) {
        painter->setOpacity(0.58);
    }

    if (useFramelessSvg()) {
#ifdef QUCSSE_HAVE_QT_SVG
        if (m_svgRenderer && m_svgRenderer->isValid()) {
            const QPointF topLeft(
                (m_cardRect.width() - m_svgTargetSize.width()) * 0.5,
                (m_cardRect.height() - m_svgTargetSize.height()) * 0.5);
            m_svgRenderer->render(painter, QRectF(topLeft, m_svgTargetSize));
        }
#endif
        if (selected) {
            painter->setPen(QPen(app.resolvedSelectionColor(pal), 1.6, Qt::DashLine));
            painter->setBrush(Qt::NoBrush);
            painter->drawRoundedRect(m_cardRect, 4.0, 4.0);
        }
        painter->restore();
        return;
    }

    constexpr qreal kRadius = 6.0;
    constexpr qreal kTitleH = 24.0;

    QPainterPath cardPath;
    cardPath.addRoundedRect(m_cardRect, kRadius, kRadius);

    painter->setPen(Qt::NoPen);
    painter->setBrush(theme.background);
    painter->drawPath(cardPath);

    painter->save();
    painter->setClipPath(cardPath);

    // Header strip
    painter->setBrush(theme.headerBackground);
    painter->drawRect(QRectF(0.0, 0.0, m_cardRect.width(), kTitleH));

    // Left type badge ("TeX", "fx", or "λ")
    painter->setFont(codeBlockBadgeFont());
    const bool isTex = m_instance.isTexBlock();
    const bool isVars = (m_instance.analysisType == QStringLiteral("live_vars"));
    const QRectF badgeRect(7.0, 4.5, isTex ? 28.0 : 20.0, 15.0);
    const QColor badgeCol =
        isTex ? QColor(235, 178, 86) : (isVars ? QColor(126, 206, 134) : QColor(196, 138, 245));
    QColor badgeBg = badgeCol;
    badgeBg.setAlphaF(0.18);
    painter->setPen(QPen(badgeCol, 0.9));
    painter->setBrush(badgeBg);
    painter->drawRoundedRect(badgeRect, 3.0, 3.0);
    painter->setPen(badgeCol);
    const QString badgeTxt =
        isTex ? QStringLiteral("TeX") : (isVars ? QStringLiteral("fx") : QStringLiteral("λ"));
    painter->drawText(badgeRect, Qt::AlignCenter, badgeTxt);

    // Title
    painter->setFont(codeBlockTitleFont());
    painter->setPen(theme.foreground);
    const QString dispTitle = defaultDisplayTitle();
    const QString metaTag = metaTagText();
    const QFontMetricsF metaFm(codeBlockBodyFont());
    const qreal metaW = metaFm.horizontalAdvance(metaTag) + 18.0;
    painter->drawText(
        QRectF(badgeRect.right() + 6.0, 0.0,
               std::max<qreal>(30.0, m_cardRect.width() - badgeRect.right() - metaW - 8.0),
               kTitleH),
        Qt::AlignVCenter | Qt::AlignLeft, dispTitle);

    // Meta tag (right aligned)
    painter->setFont(codeBlockBodyFont());
    painter->setPen(theme.muted);
    painter->drawText(QRectF(0.0, 0.0, m_cardRect.width() - 10.0, kTitleH),
                      Qt::AlignVCenter | Qt::AlignRight, metaTag);

    // Divider
    QColor divCol = theme.border;
    divCol.setAlphaF(0.5);
    painter->setPen(QPen(divCol, 1.0));
    painter->drawLine(QPointF(0.0, kTitleH), QPointF(m_cardRect.width(), kTitleH));

    const bool hasStatusFooter =
        !m_instance.runtimeStatus.trimmed().isEmpty() &&
        (m_hasValidSvg || !m_instance.summaryText.trimmed().isEmpty() || m_instance.isTexBlock());
    const QFont bodyFont = codeBlockBodyFont();
    const QFontMetricsF fm(bodyFont);
    const qreal statusH = hasStatusFooter ? std::max<qreal>(18.0, fm.lineSpacing() + 6.0) : 0.0;

    // Body: rendered SVG or clean monospace fallback
    const QRectF bodyRect(0.0, kTitleH, m_cardRect.width(),
                          m_cardRect.height() - kTitleH - statusH);
#ifdef QUCSSE_HAVE_QT_SVG
    if (m_hasValidSvg && m_svgRenderer && m_svgRenderer->isValid()) {
        const QPointF topLeft(
            bodyRect.left() + (bodyRect.width() - m_svgTargetSize.width()) * 0.5,
            bodyRect.top() + (bodyRect.height() - m_svgTargetSize.height()) * 0.5);
        m_svgRenderer->render(painter, QRectF(topLeft, m_svgTargetSize));
    } else
#endif
    {
        const qreal lineH = std::max<qreal>(16.0, fm.lineSpacing() + 3.0);
        const QStringList lines = fallbackBodyLines();
        const bool isPlaceholder =
            m_instance.summaryText.trimmed().isEmpty() &&
            (!m_instance.isTexBlock() || m_instance.texCode.trimmed().isEmpty());
        QFont drawFont = bodyFont;
        if (isPlaceholder) {
            drawFont.setItalic(true);
        }
        painter->setFont(drawFont);
        qreal y = bodyRect.top() + 8.0;
        for (const QString &line : lines) {
            const qsizetype eqIdx = !isPlaceholder && !m_instance.isTexBlock()
                                        ? line.indexOf(QStringLiteral(" = "))
                                        : -1;
            if (eqIdx > 0) {
                const QString lhs = line.left(eqIdx + 3);
                const QString rhs = line.mid(eqIdx + 3);
                const qreal lhsW = fm.horizontalAdvance(lhs);
                painter->setPen(theme.accent);
                painter->drawText(QRectF(12.0, y, lhsW + 4.0, lineH),
                                  Qt::AlignLeft | Qt::AlignVCenter, lhs);
                painter->setPen(theme.foreground);
                const qreal availW = std::max<qreal>(40.0, m_cardRect.width() - 24.0 - lhsW);
                painter->drawText(QRectF(12.0 + lhsW, y, availW, lineH),
                                  Qt::AlignLeft | Qt::AlignVCenter,
                                  fm.elidedText(rhs, Qt::ElideRight, static_cast<int>(availW)));
            } else {
                const bool isErr = isPlaceholder && !m_instance.runtimeStatus.trimmed().isEmpty();
                painter->setPen(isErr ? QColor(224, 118, 108)
                                      : (isPlaceholder ? theme.muted : theme.foreground));
                const qreal availW = std::max<qreal>(40.0, m_cardRect.width() - 24.0);
                painter->drawText(QRectF(12.0, y, availW, lineH), Qt::AlignLeft | Qt::AlignVCenter,
                                  fm.elidedText(line, Qt::ElideRight, static_cast<int>(availW)));
            }
            y += lineH;
        }
    }

    if (hasStatusFooter) {
        const QRectF footRect(0.0, m_cardRect.height() - statusH, m_cardRect.width(), statusH);
        painter->setPen(QPen(divCol, 0.8));
        painter->drawLine(footRect.topLeft(), footRect.topRight());
        QFont sf = bodyFont;
        sf.setItalic(true);
        painter->setFont(sf);
        painter->setPen(QColor(224, 118, 108));
        const QString msg = m_instance.runtimeStatus.trimmed().simplified();
        painter->drawText(
            footRect.adjusted(10.0, 0.0, -10.0, 0.0), Qt::AlignLeft | Qt::AlignVCenter,
            QFontMetricsF(sf).elidedText(msg, Qt::ElideRight,
                                         static_cast<int>(std::max<qreal>(40.0, footRect.width() - 20.0))));
    }

    painter->restore();

    // Outer border
    painter->setPen(QPen(selected ? app.resolvedSelectionColor(pal) : theme.border,
                         selected ? 2.0 : 1.15));
    painter->setBrush(Qt::NoBrush);
    painter->drawPath(cardPath);
    painter->restore();
}

QVariant SymbolicCardGraphicsItem::itemChange(GraphicsItemChange change, const QVariant &value) {
    if (change == ItemPositionChange && !m_ghost) {
        return snapToStep(value.toPointF(), m_gridStep);
    }
    return QGraphicsItem::itemChange(change, value);
}

} // namespace qucsse::schematic
