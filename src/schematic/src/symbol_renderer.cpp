#include "qucsse/schematic/symbol_renderer.h"

#include <QFont>
#include <QPainter>
#include <QPen>
#include <QPixmap>
#include <QPolygonF>

#include <algorithm>

namespace qucsse::schematic {

namespace {

QColor roleColor(const QString &role, const QPalette &palette, bool selected) {
    if (selected) {
        return palette.color(QPalette::Highlight);
    }
    if (role == QStringLiteral("pin")) {
        return palette.color(QPalette::Link);
    }
    if (role == QStringLiteral("accent")) {
        return palette.color(QPalette::Highlight);
    }
    return palette.color(QPalette::WindowText);
}

} // namespace

void SymbolRenderer::paintSymbol(QPainter *painter,
                                 const core::SymbolDefinition &symbol,
                                 const QPalette &palette,
                                 bool selected,
                                 bool ghost) {
    painter->save();
    if (ghost) {
        painter->setOpacity(0.55);
    }

    for (const auto &prim : symbol.primitives) {
        QColor color = roleColor(prim.role, palette, selected);
        const double baseWidth = (prim.strokeWidth > 0.0) ? prim.strokeWidth : 1.8;
        const double width = selected ? (baseWidth + 0.6) : baseWidth;
        QPen pen(color, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        painter->setPen(pen);
        painter->setBrush(prim.filled ? QBrush(color) : Qt::NoBrush);

        switch (prim.type) {
        case core::PrimitiveType::Line:
            painter->drawLine(prim.p1, prim.p2);
            break;
        case core::PrimitiveType::Rect:
            painter->drawRect(prim.rect);
            break;
        case core::PrimitiveType::Ellipse:
            painter->drawEllipse(prim.rect);
            break;
        case core::PrimitiveType::Polyline: {
            QPolygonF poly(prim.points);
            if (prim.closed) {
                painter->drawPolygon(poly);
            } else {
                painter->drawPolyline(poly);
            }
            break;
        }
        case core::PrimitiveType::Arc:
            painter->drawArc(prim.rect,
                             static_cast<int>(prim.startAngleDeg * 16.0),
                             static_cast<int>(prim.spanAngleDeg * 16.0));
            break;
        case core::PrimitiveType::Text: {
            QFont f = painter->font();
            f.setPointSizeF(prim.fontSize);
            painter->setFont(f);
            painter->drawText(prim.p1, prim.text);
            break;
        }
        }
    }

    // Subtle terminal dots on pins
    QColor pinColor = selected ? palette.color(QPalette::Highlight) : palette.color(QPalette::Link);
    painter->setPen(QPen(pinColor, 1.2));
    painter->setBrush(palette.color(QPalette::Base));
    for (const auto &pin : symbol.pins) {
        painter->drawEllipse(pin.position, 2.6, 2.6);
    }

    painter->restore();
}

QIcon SymbolRenderer::renderIcon(const core::SymbolDefinition &symbol,
                                 const QPalette &palette,
                                 int size) {
    QPixmap pixmap(size, size);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF bounds = symbol.boundingRect();
    const double maxDim = std::max(bounds.width(), bounds.height());
    const double scale = (maxDim > 1.0) ? ((size - 8.0) / maxDim) : 1.0;

    painter.translate(size / 2.0, size / 2.0);
    painter.scale(scale, scale);
    painter.translate(-bounds.center());

    paintSymbol(&painter, symbol, palette, false, false);
    return QIcon(pixmap);
}

} // namespace qucsse::schematic
