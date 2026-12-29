#pragma once

#include "qucsse/schematic/code_syntax_highlighter.h"
#include "qucsse/schematic/schematic_appearance.h"
#include "qucsse/schematic/schematic_canvas.h"

#include <QApplication>
#include <QColor>
#include <QFont>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPointF>
#include <QRectF>
#include <QWidget>

#include <cmath>

namespace qucsse::schematic::detail {

inline QPalette activePalette(QWidget *widget) {
    return widget ? widget->palette() : QApplication::palette();
}

inline SchematicAppearance activeAppearance(QWidget *widget) {
    if (widget) {
        if (auto *canvas = qobject_cast<SchematicCanvas *>(widget->parentWidget())) {
            return canvas->appearance();
        }
    }
    return SchematicAppearance{};
}

inline QPointF snapToStep(const QPointF &pt, int step) {
    const double s = static_cast<double>(step);
    return QPointF(std::round(pt.x() / s) * s, std::round(pt.y() / s) * s);
}

inline QFont cardTitleFont() {
    QFont f = QApplication::font();
    f.setPointSizeF(8.5);
    f.setBold(true);
    return f;
}

inline QFont cardBadgeFont() {
    QFont f = QApplication::font();
    f.setPointSizeF(7.2);
    f.setBold(true);
    return f;
}

inline QFont cardBodyFont() {
    QFont f = QApplication::font();
    f.setPointSizeF(8.5);
    return f;
}

// Theme-adaptive semantic badge/status colors (high contrast on both dark and light card themes)
inline QColor equationsBadgeColor(const CodeCardTheme &theme) {
    return (theme.background.lightness() < 128) ? QColor(126, 206, 134) : QColor(30, 126, 52);
}

inline QColor lcapyBadgeColor(const CodeCardTheme &theme) {
    return (theme.background.lightness() < 128) ? QColor(196, 138, 245) : QColor(115, 52, 168);
}

inline QColor texBadgeColor(const CodeCardTheme &theme) {
    return (theme.background.lightness() < 128) ? QColor(235, 178, 86) : QColor(168, 102, 12);
}

inline QColor errorStatusColor(const CodeCardTheme &theme) {
    return (theme.background.lightness() < 128) ? QColor(232, 124, 114) : QColor(180, 38, 38);
}

inline CodeCardTheme resolvedCardTheme(const QPalette &pal,
                                       const SchematicAppearance &app,
                                       const ICodeSyntaxProvider *syntaxProvider = nullptr) {
    CodeCardTheme t;
    if (syntaxProvider) {
        t = syntaxProvider->theme(pal);
    } else {
        const QColor base = pal.color(QPalette::Base);
        const bool isDark = base.lightness() < 128;
        t.background = base;
        t.headerBackground = isDark ? base.lighter(126) : base.darker(106);
        t.border = pal.color(QPalette::Mid);
        t.foreground = pal.color(QPalette::Text);
        t.accent = pal.color(QPalette::Highlight);
        t.muted = pal.color(QPalette::PlaceholderText);
        if (!t.muted.isValid() || t.muted == t.background) {
            t.muted = isDark ? QColor(145, 155, 168) : QColor(102, 112, 124);
        }
    }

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

inline void drawHeaderBadge(QPainter *painter,
                            const QRectF &rect,
                            const QString &text,
                            const QColor &color) {
    painter->setFont(cardBadgeFont());
    QColor fill = color;
    fill.setAlphaF(0.18);
    painter->setPen(QPen(color, 0.9));
    painter->setBrush(fill);
    painter->drawRoundedRect(rect, 3.0, 3.0);
    painter->setPen(color);
    painter->drawText(rect, Qt::AlignCenter, text);
}

} // namespace qucsse::schematic::detail
