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
};

class NetlistGenerator {
public:
    static NetlistResult generate(const SchematicDocument &doc, const SymbolLibrary &library);
};

} // namespace qucsse::core
