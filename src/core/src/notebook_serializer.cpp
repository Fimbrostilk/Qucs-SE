#include "qucsse/core/notebook_serializer.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>

namespace qucsse::core {

namespace {

QJsonArray splitLinesKeepNewline(const QString &text) {
    QJsonArray arr;
    if (text.isEmpty()) {
        return arr;
    }
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (int i = 0; i < lines.size(); ++i) {
        QString line = lines.at(i);
        if (i + 1 < lines.size()) {
            line += QLatin1Char('\n');
        }
        arr.append(line);
    }
    return arr;
}

QString joinSourceValue(const QJsonValue &val) {
    if (val.isString()) {
        return val.toString();
    }
    if (val.isArray()) {
        QString out;
        for (const QJsonValue &lineVal : val.toArray()) {
            out += lineVal.toString();
        }
        return out;
    }
    return {};
}

QString cellTypeToString(NotebookCellType type) {
    switch (type) {
    case NotebookCellType::Markdown: return QStringLiteral("markdown");
    case NotebookCellType::Raw: return QStringLiteral("raw");
    case NotebookCellType::Code:
    default: return QStringLiteral("code");
    }
}

NotebookCellType cellTypeFromString(const QString &str) {
    const QString low = str.trimmed().toLower();
    if (low == QStringLiteral("markdown")) return NotebookCellType::Markdown;
    if (low == QStringLiteral("raw")) return NotebookCellType::Raw;
    return NotebookCellType::Code;
}

QJsonObject outputToJson(const NotebookOutput &out) {
    QJsonObject obj;
    obj.insert(QStringLiteral("output_type"), out.outputType);

    if (out.outputType == QStringLiteral("stream")) {
        obj.insert(QStringLiteral("name"),
                   out.streamName.isEmpty() ? QStringLiteral("stdout") : out.streamName);
        obj.insert(QStringLiteral("text"), splitLinesKeepNewline(out.text));
    } else if (out.outputType == QStringLiteral("error")) {
        obj.insert(QStringLiteral("ename"), out.errorName);
        obj.insert(QStringLiteral("evalue"), out.errorValue);
        QJsonArray tbArr;
        for (const QString &line : out.traceback) {
            tbArr.append(line);
        }
        obj.insert(QStringLiteral("traceback"), tbArr);
    } else {
        QJsonObject dataObj;
        for (auto it = out.mimeData.cbegin(); it != out.mimeData.cend(); ++it) {
            const QString &mime = it.key();
            if (mime == QStringLiteral("image/png") || mime == QStringLiteral("image/jpeg")) {
                dataObj.insert(mime, it.value());
            } else {
                dataObj.insert(mime, splitLinesKeepNewline(it.value()));
            }
        }
        obj.insert(QStringLiteral("data"), dataObj);
        obj.insert(QStringLiteral("metadata"), out.metadata);
        if (out.outputType == QStringLiteral("execute_result")) {
            if (out.executionCount >= 0) {
                obj.insert(QStringLiteral("execution_count"), out.executionCount);
            } else {
                obj.insert(QStringLiteral("execution_count"), QJsonValue::Null);
            }
        }
    }
    return obj;
}

NotebookOutput outputFromJson(const QJsonObject &obj) {
    NotebookOutput out;
    out.outputType = obj.value(QStringLiteral("output_type")).toString(QStringLiteral("stream"));

    if (out.outputType == QStringLiteral("stream")) {
        out.streamName = obj.value(QStringLiteral("name")).toString(QStringLiteral("stdout"));
        out.text = joinSourceValue(obj.value(QStringLiteral("text")));
    } else if (out.outputType == QStringLiteral("error")) {
        out.errorName = obj.value(QStringLiteral("ename")).toString();
        out.errorValue = obj.value(QStringLiteral("evalue")).toString();
        for (const QJsonValue &v : obj.value(QStringLiteral("traceback")).toArray()) {
            out.traceback.push_back(v.toString());
        }
    } else {
        const QJsonObject dataObj = obj.value(QStringLiteral("data")).toObject();
        for (auto it = dataObj.constBegin(); it != dataObj.constEnd(); ++it) {
            out.mimeData.insert(it.key(), joinSourceValue(it.value()));
        }
        out.metadata = obj.value(QStringLiteral("metadata")).toObject();
        const QJsonValue ec = obj.value(QStringLiteral("execution_count"));
        out.executionCount = ec.isDouble() ? ec.toInt(-1) : -1;
    }
    return out;
}

} // namespace

QJsonObject NotebookSerializer::toJsonObject(const NotebookDocument &doc, bool stripOutputs) {
    QJsonObject root;
    root.insert(QStringLiteral("nbformat"), doc.nbformat > 0 ? doc.nbformat : 4);
    root.insert(QStringLiteral("nbformat_minor"), doc.nbformatMinor >= 0 ? doc.nbformatMinor : 5);
    root.insert(QStringLiteral("metadata"), doc.metadata);

    QJsonArray cellsArr;
    for (const auto &cell : doc.cells) {
        QJsonObject co;
        co.insert(QStringLiteral("id"), cell.id.isEmpty() ? NotebookCell::generateId() : cell.id);
        co.insert(QStringLiteral("cell_type"), cellTypeToString(cell.cellType));
        co.insert(QStringLiteral("metadata"), cell.metadata);
        co.insert(QStringLiteral("source"), splitLinesKeepNewline(cell.source));

        if (cell.cellType == NotebookCellType::Code) {
            if (!stripOutputs && cell.executionCount >= 0) {
                co.insert(QStringLiteral("execution_count"), cell.executionCount);
            } else {
                co.insert(QStringLiteral("execution_count"), QJsonValue::Null);
            }
            QJsonArray outsArr;
            if (!stripOutputs) {
                for (const auto &o : cell.outputs) {
                    outsArr.append(outputToJson(o));
                }
            }
            co.insert(QStringLiteral("outputs"), outsArr);
        }
        cellsArr.append(co);
    }
    root.insert(QStringLiteral("cells"), cellsArr);
    return root;
}

QByteArray NotebookSerializer::toJsonBytes(const NotebookDocument &doc, bool stripOutputs) {
    return QJsonDocument(toJsonObject(doc, stripOutputs)).toJson(QJsonDocument::Indented);
}

std::optional<NotebookDocument> NotebookSerializer::fromJsonObject(const QJsonObject &obj,
                                                                   QString *errorMessage) {
    const int nbformat = obj.value(QStringLiteral("nbformat")).toInt(0);
    if (nbformat < 4) {
        if (errorMessage) {
            *errorMessage =
                QStringLiteral("Unsupported Jupyter notebook format version: %1 (expected 4+)")
                    .arg(nbformat);
        }
        return std::nullopt;
    }

    NotebookDocument doc;
    doc.nbformat = nbformat;
    doc.nbformatMinor = obj.value(QStringLiteral("nbformat_minor")).toInt(5);
    doc.metadata = obj.value(QStringLiteral("metadata")).toObject();

    for (const QJsonValue &val : obj.value(QStringLiteral("cells")).toArray()) {
        if (!val.isObject()) {
            continue;
        }
        const QJsonObject co = val.toObject();
        NotebookCell cell;
        cell.id = co.value(QStringLiteral("id")).toString();
        if (cell.id.isEmpty()) {
            cell.id = NotebookCell::generateId();
        }
        cell.cellType = cellTypeFromString(co.value(QStringLiteral("cell_type")).toString());
        cell.source = joinSourceValue(co.value(QStringLiteral("source")));
        cell.metadata = co.value(QStringLiteral("metadata")).toObject();

        if (cell.cellType == NotebookCellType::Code) {
            const QJsonValue ec = co.value(QStringLiteral("execution_count"));
            cell.executionCount = ec.isDouble() ? ec.toInt(-1) : -1;
            for (const QJsonValue &ov : co.value(QStringLiteral("outputs")).toArray()) {
                if (ov.isObject()) {
                    cell.outputs.push_back(outputFromJson(ov.toObject()));
                }
            }
        }
        doc.cells.push_back(std::move(cell));
    }

    return doc;
}

std::optional<NotebookDocument> NotebookSerializer::fromJsonBytes(const QByteArray &bytes,
                                                                  QString *errorMessage) {
    QJsonParseError err;
    const QJsonDocument jdoc = QJsonDocument::fromJson(bytes, &err);
    if (err.error != QJsonParseError::NoError || !jdoc.isObject()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Invalid JSON in .ipynb: %1").arg(err.errorString());
        }
        return std::nullopt;
    }
    return fromJsonObject(jdoc.object(), errorMessage);
}

bool NotebookSerializer::saveToFile(const QString &filePath,
                                    const NotebookDocument &doc,
                                    bool stripOutputs,
                                    QString *errorMessage) {
    const QFileInfo fi(filePath);
    if (!fi.absolutePath().isEmpty()) {
        QDir().mkpath(fi.absolutePath());
    }
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorMessage) {
            *errorMessage =
                QStringLiteral("Failed to write notebook '%1': %2").arg(filePath, file.errorString());
        }
        return false;
    }
    const QByteArray bytes = toJsonBytes(doc, stripOutputs);
    if (file.write(bytes) != bytes.size()) {
        if (errorMessage) {
            *errorMessage =
                QStringLiteral("Incomplete write to notebook '%1': %2")
                    .arg(filePath, file.errorString());
        }
        return false;
    }
    return true;
}

std::optional<NotebookDocument> NotebookSerializer::loadFromFile(const QString &filePath,
                                                                 QString *errorMessage) {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorMessage) {
            *errorMessage =
                QStringLiteral("Failed to read notebook '%1': %2").arg(filePath, file.errorString());
        }
        return std::nullopt;
    }
    return fromJsonBytes(file.readAll(), errorMessage);
}

} // namespace qucsse::core
