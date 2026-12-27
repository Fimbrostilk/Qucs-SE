#include "qucsse/schematic/symbol_renderer.h"

#include <QApplication>
#include <QFont>
#include <QImage>
#include <QPainter>
#include <QPen>
#include <QPixmap>
#include <QPolygonF>

#include <algorithm>

namespace qucsse::schematic {

namespace {

QColor roleColor(const QString &role,
                 const QPalette &palette,
                 bool selected,
                 const SchematicAppearance *appearance) {
    if (selected) {
        return appearance ? appearance->resolvedSelectionColor(palette)
                          : palette.color(QPalette::Highlight);
    }
    if (role == QStringLiteral("pin")) {
        return appearance ? appearance->resolvedWireColor(palette) : palette.color(QPalette::Link);
    }
    if (role == QStringLiteral("accent")) {
        return appearance ? appearance->resolvedSelectionColor(palette)
                          : palette.color(QPalette::Highlight);
    }
    return appearance ? appearance->resolvedSymbolColor(palette)
                      : palette.color(QPalette::WindowText);
}

void paintSymbolGeometry(QPainter *painter,
                         const core::SymbolDefinition &symbol,
                         const QPalette &palette,
                         bool selected,
                         bool ghost,
                         bool iconMode,
                         double iconScale,
                         const SchematicAppearance *appearance) {
    painter->save();
    if (ghost) {
        painter->setOpacity(0.55);
    }

    const double widthScale =
        (!iconMode && appearance) ? std::clamp(appearance->symbolWidthScale, 0.5, 2.5) : 1.0;

    for (const auto &prim : symbol.primitives) {
        const QColor color = roleColor(prim.role, palette, selected, appearance);
        const bool pureFill = prim.filled && prim.strokeWidth > 0.0 && prim.strokeWidth <= 0.5;

        if (pureFill && !selected) {
            painter->setPen(Qt::NoPen);
        } else {
            const double baseWidth = ((prim.strokeWidth > 0.0) ? prim.strokeWidth : 1.8) * widthScale;
            double width = selected ? (baseWidth + 0.6) : baseWidth;
            if (iconMode && iconScale > 0.0) {
                // Keep icon strokes bold and legible when scaled down into palette thumbnails
                const double targetLogicalPx = (baseWidth >= 2.4) ? 1.85 : 1.45;
                width = std::max(width, targetLogicalPx / iconScale);
            }
            QPen pen(color, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            painter->setPen(pen);
        }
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
            if (iconMode && prim.fontSize < 7.5) {
                // Tiny auxiliary labels (e.g. V+/V-) blur inside small 38px thumbnails
                break;
            }
            QFont f = qApp ? QApplication::font() : painter->font();
            f.setPointSizeF(prim.fontSize);
            painter->setFont(f);
            painter->drawText(prim.p1, prim.text);
            break;
        }
        }
    }

    // Subtle terminal dots on schematic canvas (omitted in compact palette thumbnails for clarity)
    if (!iconMode) {
        const QColor pinColor =
            selected ? (appearance ? appearance->resolvedSelectionColor(palette)
                                   : palette.color(QPalette::Highlight))
                     : (appearance ? appearance->resolvedWireColor(palette)
                                   : palette.color(QPalette::Link));
        const QColor pinFill =
            appearance ? appearance->resolvedBackground(palette) : palette.color(QPalette::Base);
        painter->setPen(QPen(pinColor, 1.2));
        painter->setBrush(pinFill);
        for (const auto &pin : symbol.pins) {
            painter->drawEllipse(pin.position, 2.6, 2.6);
        }
    }

    painter->restore();
}

} // namespace

void SymbolRenderer::paintSymbol(QPainter *painter,
                                 const core::SymbolDefinition &symbol,
                                 const QPalette &palette,
                                 bool selected,
                                 bool ghost,
                                 const SchematicAppearance *appearance) {
    paintSymbolGeometry(painter, symbol, palette, selected, ghost, false, 1.0, appearance);
}

QIcon SymbolRenderer::renderIcon(const core::SymbolDefinition &symbol,
                                 const QPalette &palette,
                                 int size) {
    const QRectF bounds = symbol.boundingRect();
    const double maxDim = std::max(bounds.width(), bounds.height());
    const double scale = (maxDim > 1.0) ? ((size - 6.0) / maxDim) : 1.0;

    QIcon icon;
    // Generate crisp HiDPI pixmaps (1x, 2x, 3x) with true alpha so icons stay sharp on Wayland/fractional scaling
    for (int dpr : {1, 2, 3}) {
        const int physSize = size * dpr;
        QImage image(physSize, physSize, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);

        QPainter painter(&image);
        if (qApp) {
            painter.setFont(QApplication::font());
        }
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter.scale(static_cast<double>(dpr), static_cast<double>(dpr));
        painter.translate(size / 2.0, size / 2.0);
        painter.scale(scale, scale);
        painter.translate(-bounds.center());

        paintSymbolGeometry(&painter, symbol, palette, false, false, true, scale, nullptr);
        painter.end();

        QPixmap pixmap = QPixmap::fromImage(image);
        pixmap.setDevicePixelRatio(static_cast<qreal>(dpr));
        icon.addPixmap(pixmap);
    }

    return icon;
}

} // namespace qucsse::schematic
