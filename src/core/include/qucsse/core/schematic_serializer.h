#pragma once

#include "qucsse/core/schematic_document.h"

#include <QByteArray>
#include <QJsonObject>
#include <QString>

#include <optional>

namespace qucsse::core {

class SchematicSerializer {
public:
    static QJsonObject toJsonObject(const SchematicDocument &doc);
    static QByteArray toJsonBytes(const SchematicDocument &doc);

    static std::optional<SchematicDocument> fromJsonObject(const QJsonObject &obj,
                                                           QString *errorMessage = nullptr);
    static std::optional<SchematicDocument> fromJsonBytes(const QByteArray &bytes,
                                                          QString *errorMessage = nullptr);

    static bool saveToFile(const SchematicDocument &doc,
                           const QString &filePath,
                           QString *errorMessage = nullptr);
    static std::optional<SchematicDocument> loadFromFile(const QString &filePath,
                                                         QString *errorMessage = nullptr);
};

} // namespace qucsse::core
