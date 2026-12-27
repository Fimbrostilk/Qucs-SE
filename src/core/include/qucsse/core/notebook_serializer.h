#pragma once

#include "qucsse/core/notebook_document.h"

#include <QByteArray>
#include <QJsonObject>
#include <QString>

#include <optional>

namespace qucsse::core {

class NotebookSerializer {
public:
    static QJsonObject toJsonObject(const NotebookDocument &doc, bool stripOutputs = false);
    static QByteArray toJsonBytes(const NotebookDocument &doc, bool stripOutputs = false);

    static std::optional<NotebookDocument> fromJsonObject(const QJsonObject &obj,
                                                          QString *errorMessage = nullptr);
    static std::optional<NotebookDocument> fromJsonBytes(const QByteArray &bytes,
                                                         QString *errorMessage = nullptr);

    static bool saveToFile(const QString &filePath,
                           const NotebookDocument &doc,
                           bool stripOutputs = false,
                           QString *errorMessage = nullptr);
    static std::optional<NotebookDocument> loadFromFile(const QString &filePath,
                                                        QString *errorMessage = nullptr);
};

} // namespace qucsse::core
