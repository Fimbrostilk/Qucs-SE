#pragma once

#include "qucsse/core/symbol_definition.h"

#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

namespace qucsse::core {

struct SubcktDefinition {
    QString name;
    QStringList pins;
    QMap<QString, QString> defaultParams;
    QString rawText;
};

struct SubcktSymbolOptions {
    QString symbolId;
    QString displayName;
    QString category = QStringLiteral("Custom");
    QString includeFilePath;
    bool embedDefinition = false;
    bool splitLeftRight = true;
};

class SubcktParser {
public:
    static QList<SubcktDefinition> parseText(const QString &spiceText);
    static QList<SubcktDefinition> parseFile(const QString &filePath,
                                             QString *errorMessage = nullptr);
    static SymbolDefinition generateSymbol(const SubcktDefinition &subckt,
                                           const SubcktSymbolOptions &options = {});
};

} // namespace qucsse::core
