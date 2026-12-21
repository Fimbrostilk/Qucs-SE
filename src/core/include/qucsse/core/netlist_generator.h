#pragma once

#include "qucsse/core/schematic_document.h"
#include "qucsse/core/symbol_library.h"

#include <QMap>
#include <QString>
#include <QStringList>

namespace qucsse::core {

struct NetlistResult {
    QString netlist;
    QStringList warnings;
    QMap<QString, QMap<QString, QString>> componentPinNets; // compId -> (pinName -> netName)
    QMap<QString, QString> wireNets;                      // wireId -> netName
    QMap<QString, QString> labelNets;                     // labelId -> netName
};

class NetlistGenerator {
public:
    static NetlistResult generate(const SchematicDocument &doc, const SymbolLibrary &library);
    static QString resolveNetAtPoint(const SchematicDocument &doc,
                                     const SymbolLibrary &library,
                                     const QPointF &scenePos,
                                     double tolerance = 12.0);
};

} // namespace qucsse::core
