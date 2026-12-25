#pragma once

#include <QColor>
#include <QPalette>
#include <QString>

namespace qucsse::schematic {

enum class GridStyle {
    Dots = 0,
    Lines = 1,
    None = 2,
};

struct SchematicAppearance {
    // Invalid QColor means "automatically derive from active OS QPalette"
    QColor background;
    GridStyle gridStyle = GridStyle::Dots;
    QColor gridColor;
    QColor wireColor;
    double wireWidth = 2.0;
    QColor junctionColor;
    QColor symbolColor;
    double symbolWidthScale = 1.0;
    QColor textColor;
    QColor netLabelColor;
    QColor selectionColor;
    QColor crosshairColor;

    // Optional card overrides (Code / TeX / Live Display).
    // When false, cards follow Kate / OS theme automatically.
    bool overrideCardColors = false;
    QColor cardBackground;
    QColor cardHeaderBackground;
    QColor cardBorder;
    QColor cardText;

    QColor resolvedBackground(const QPalette &pal) const {
        return background.isValid() ? background : pal.color(QPalette::Base);
    }
    QColor resolvedGridColor(const QPalette &pal) const {
        return gridColor.isValid() ? gridColor : pal.color(QPalette::Text);
    }
    QColor resolvedWireColor(const QPalette &pal) const {
        return wireColor.isValid() ? wireColor : pal.color(QPalette::Link);
    }
    QColor resolvedJunctionColor(const QPalette &pal) const {
        return junctionColor.isValid() ? junctionColor : resolvedWireColor(pal);
    }
    QColor resolvedSymbolColor(const QPalette &pal) const {
        return symbolColor.isValid() ? symbolColor : pal.color(QPalette::WindowText);
    }
    QColor resolvedTextColor(const QPalette &pal) const {
        return textColor.isValid() ? textColor : pal.color(QPalette::WindowText);
    }
    QColor resolvedNetLabelColor(const QPalette &pal) const {
        return netLabelColor.isValid() ? netLabelColor : resolvedWireColor(pal);
    }
    QColor resolvedSelectionColor(const QPalette &pal) const {
        return selectionColor.isValid() ? selectionColor : pal.color(QPalette::Highlight);
    }
    QColor resolvedCrosshairColor(const QPalette &pal) const {
        return crosshairColor.isValid() ? crosshairColor : resolvedSelectionColor(pal);
    }

    static SchematicAppearance systemThemePreset() { return SchematicAppearance{}; }

    static SchematicAppearance darkCadPreset() {
        SchematicAppearance a;
        a.background = QColor(QStringLiteral("#11141c"));
        a.gridStyle = GridStyle::Dots;
        a.gridColor = QColor(QStringLiteral("#64748b"));
        a.wireColor = QColor(QStringLiteral("#60a5fa"));
        a.wireWidth = 2.0;
        a.junctionColor = QColor(QStringLiteral("#93c5fd"));
        a.symbolColor = QColor(QStringLiteral("#e2e8f0"));
        a.symbolWidthScale = 1.0;
        a.textColor = QColor(QStringLiteral("#f1f5f9"));
        a.netLabelColor = QColor(QStringLiteral("#38bdf8"));
        a.selectionColor = QColor(QStringLiteral("#a78bfa"));
        a.crosshairColor = QColor(QStringLiteral("#a78bfa"));
        a.overrideCardColors = true;
        a.cardBackground = QColor(QStringLiteral("#181c27"));
        a.cardHeaderBackground = QColor(QStringLiteral("#222838"));
        a.cardBorder = QColor(QStringLiteral("#334155"));
        a.cardText = QColor(QStringLiteral("#e2e8f0"));
        return a;
    }

    static SchematicAppearance lightPaperPreset() {
        SchematicAppearance a;
        a.background = QColor(QStringLiteral("#ffffff"));
        a.gridStyle = GridStyle::Dots;
        a.gridColor = QColor(QStringLiteral("#94a3b8"));
        a.wireColor = QColor(QStringLiteral("#1d4ed8"));
        a.wireWidth = 2.0;
        a.junctionColor = QColor(QStringLiteral("#1e40af"));
        a.symbolColor = QColor(QStringLiteral("#0f172a"));
        a.symbolWidthScale = 1.0;
        a.textColor = QColor(QStringLiteral("#0f172a"));
        a.netLabelColor = QColor(QStringLiteral("#0369a1"));
        a.selectionColor = QColor(QStringLiteral("#7c3aed"));
        a.crosshairColor = QColor(QStringLiteral("#7c3aed"));
        a.overrideCardColors = true;
        a.cardBackground = QColor(QStringLiteral("#f8fafc"));
        a.cardHeaderBackground = QColor(QStringLiteral("#e2e8f0"));
        a.cardBorder = QColor(QStringLiteral("#cbd5e1"));
        a.cardText = QColor(QStringLiteral("#0f172a"));
        return a;
    }

    bool operator==(const SchematicAppearance &other) const = default;
};

} // namespace qucsse::schematic
