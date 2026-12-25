#pragma once

#include "qucsse/core/symbol_definition.h"
#include "qucsse/schematic/schematic_appearance.h"

#include <QIcon>
#include <QPalette>

class QPainter;

namespace qucsse::schematic {

class SymbolRenderer {
public:
    static void paintSymbol(QPainter *painter,
                            const core::SymbolDefinition &symbol,
                            const QPalette &palette,
                            bool selected = false,
                            bool ghost = false,
                            const SchematicAppearance *appearance = nullptr);

    static QIcon renderIcon(const core::SymbolDefinition &symbol,
                            const QPalette &palette,
                            int size = 40);
};

} // namespace qucsse::schematic
