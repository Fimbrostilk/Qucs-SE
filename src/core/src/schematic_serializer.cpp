#include "qucsse/core/schematic_serializer.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>

namespace qucsse::core {

QJsonObject SchematicSerializer::toJsonObject(const SchematicDocument &doc) {
    QJsonObject root;
    root.insert(QStringLiteral("schemaVersion"), 1);
    root.insert(QStringLiteral("title"), doc.title());
    root.insert(QStringLiteral("gridStep"), doc.gridStep());

    QJsonArray compsArr;
    for (const auto &comp : doc.components()) {
        QJsonObject co;
        co.insert(QStringLiteral("id"), comp.id);
        co.insert(QStringLiteral("designator"), comp.designator);
        co.insert(QStringLiteral("symbolId"), comp.symbolId);
        co.insert(QStringLiteral("x"), comp.position.x());
        co.insert(QStringLiteral("y"), comp.position.y());
        co.insert(QStringLiteral("rotation"), comp.rotationDeg);
        co.insert(QStringLiteral("mirrorX"), comp.mirrorX);
        if (!comp.textOffset.isNull()) {
            QJsonObject to;
            to.insert(QStringLiteral("x"), comp.textOffset.x());
            to.insert(QStringLiteral("y"), comp.textOffset.y());
            co.insert(QStringLiteral("textOffset"), to);
        }
        if (!comp.showDesignator) {
            co.insert(QStringLiteral("showDesignator"), false);
        }
        if (!comp.showValue) {
            co.insert(QStringLiteral("showValue"), false);
        }
        if (!comp.showAnnotation) {
            co.insert(QStringLiteral("showAnnotation"), false);
        }
        if (!comp.annotation.isEmpty()) {
            co.insert(QStringLiteral("annotation"), comp.annotation);
        }
        if (comp.waveformBadge != QStringLiteral("auto") && !comp.waveformBadge.isEmpty()) {
            co.insert(QStringLiteral("waveformBadge"), comp.waveformBadge);
        }

        QJsonObject paramsObj;
        for (auto it = comp.parameters.cbegin(); it != comp.parameters.cend(); ++it) {
            paramsObj.insert(it.key(), it.value());
        }
        co.insert(QStringLiteral("parameters"), paramsObj);
        compsArr.append(co);
    }
    root.insert(QStringLiteral("components"), compsArr);

    QJsonArray wiresArr;
    for (const auto &wire : doc.wires()) {
        QJsonObject wo;
        wo.insert(QStringLiteral("id"), wire.id);
        wo.insert(QStringLiteral("x1"), wire.start.x());
        wo.insert(QStringLiteral("y1"), wire.start.y());
        wo.insert(QStringLiteral("x2"), wire.end.x());
        wo.insert(QStringLiteral("y2"), wire.end.y());
        wiresArr.append(wo);
    }
    root.insert(QStringLiteral("wires"), wiresArr);

    QJsonArray labelsArr;
    for (const auto &lbl : doc.labels()) {
        QJsonObject lo;
        lo.insert(QStringLiteral("id"), lbl.id);
        lo.insert(QStringLiteral("name"), lbl.name);
        lo.insert(QStringLiteral("x"), lbl.position.x());
        lo.insert(QStringLiteral("y"), lbl.position.y());
        QJsonObject to;
        to.insert(QStringLiteral("x"), lbl.textOffset.x());
        to.insert(QStringLiteral("y"), lbl.textOffset.y());
        lo.insert(QStringLiteral("textOffset"), to);
        labelsArr.append(lo);
    }
    root.insert(QStringLiteral("labels"), labelsArr);

    QJsonArray dirArr;
    for (const QString &d : doc.spiceDirectives()) {
        dirArr.append(d);
    }
    root.insert(QStringLiteral("directives"), dirArr);

    if (!doc.embeddedPlots().isEmpty()) {
        QJsonArray epArr;
        for (const auto &ep : doc.embeddedPlots()) {
            QJsonObject eo;
            eo.insert(QStringLiteral("id"), ep.id);
            eo.insert(QStringLiteral("x"), ep.position.x());
            eo.insert(QStringLiteral("y"), ep.position.y());
            eo.insert(QStringLiteral("width"), ep.size.width());
            eo.insert(QStringLiteral("height"), ep.size.height());
            eo.insert(QStringLiteral("figure"), ep.figureJson);
            epArr.append(eo);
        }
        root.insert(QStringLiteral("embeddedPlots"), epArr);
    }

    if (!doc.workspacePlots().isEmpty()) {
        QJsonArray wpArr;
        for (const auto &wp : doc.workspacePlots()) {
            wpArr.append(wp);
        }
        root.insert(QStringLiteral("workspacePlots"), wpArr);
    }

    return root;
}

QByteArray SchematicSerializer::toJsonBytes(const SchematicDocument &doc) {
    return QJsonDocument(toJsonObject(doc)).toJson(QJsonDocument::Indented);
}

std::optional<SchematicDocument> SchematicSerializer::fromJsonObject(const QJsonObject &obj,
                                                                     QString *errorMessage) {
    const int version = obj.value(QStringLiteral("schemaVersion")).toInt(0);
    if (version != 1) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Unsupported schematic schemaVersion: %1").arg(version);
        }
        return std::nullopt;
    }

    SchematicDocument doc(obj.value(QStringLiteral("title")).toString(QStringLiteral("Untitled")));
    doc.setGridStep(obj.value(QStringLiteral("gridStep")).toInt(20));

    for (const QJsonValue &val : obj.value(QStringLiteral("components")).toArray()) {
        const QJsonObject co = val.toObject();
        ComponentInstance comp;
        comp.id = co.value(QStringLiteral("id")).toString();
        comp.designator = co.value(QStringLiteral("designator")).toString();
        comp.symbolId = co.value(QStringLiteral("symbolId")).toString();
        comp.position = QPointF(co.value(QStringLiteral("x")).toDouble(),
                                co.value(QStringLiteral("y")).toDouble());
        comp.rotationDeg = co.value(QStringLiteral("rotation")).toInt(0);
        comp.mirrorX = co.value(QStringLiteral("mirrorX")).toBool(false);
        if (co.contains(QStringLiteral("textOffset"))) {
            const QJsonObject to = co.value(QStringLiteral("textOffset")).toObject();
            comp.textOffset = QPointF(to.value(QStringLiteral("x")).toDouble(),
                                      to.value(QStringLiteral("y")).toDouble());
        }
        comp.showDesignator = co.value(QStringLiteral("showDesignator")).toBool(true);
        comp.showValue = co.value(QStringLiteral("showValue")).toBool(true);
        comp.showAnnotation = co.value(QStringLiteral("showAnnotation")).toBool(true);
        comp.annotation = co.value(QStringLiteral("annotation")).toString();
        comp.waveformBadge =
            co.value(QStringLiteral("waveformBadge")).toString(QStringLiteral("auto"));

        const QJsonObject paramsObj = co.value(QStringLiteral("parameters")).toObject();
        for (auto it = paramsObj.begin(); it != paramsObj.end(); ++it) {
            comp.parameters.insert(it.key(), it.value().toString());
        }
        doc.addComponent(std::move(comp));
    }

    for (const QJsonValue &val : obj.value(QStringLiteral("wires")).toArray()) {
        const QJsonObject wo = val.toObject();
        WireSegment wire;
        wire.id = wo.value(QStringLiteral("id")).toString();
        wire.start = QPointF(wo.value(QStringLiteral("x1")).toDouble(),
                             wo.value(QStringLiteral("y1")).toDouble());
        wire.end = QPointF(wo.value(QStringLiteral("x2")).toDouble(),
                           wo.value(QStringLiteral("y2")).toDouble());
        doc.addWire(std::move(wire));
    }

    for (const QJsonValue &val : obj.value(QStringLiteral("labels")).toArray()) {
        const QJsonObject lo = val.toObject();
        NetLabel lbl;
        lbl.id = lo.value(QStringLiteral("id")).toString();
        lbl.name = lo.value(QStringLiteral("name")).toString();
        lbl.position = QPointF(lo.value(QStringLiteral("x")).toDouble(),
                               lo.value(QStringLiteral("y")).toDouble());
        if (lo.contains(QStringLiteral("textOffset"))) {
            const QJsonObject to = lo.value(QStringLiteral("textOffset")).toObject();
            lbl.textOffset = QPointF(to.value(QStringLiteral("x")).toDouble(14.0),
                                     to.value(QStringLiteral("y")).toDouble(-14.0));
        }
        doc.addLabel(std::move(lbl));
    }

    for (const QJsonValue &val : obj.value(QStringLiteral("directives")).toArray()) {
        const QString d = val.toString();
        if (!d.isEmpty()) {
            doc.addSpiceDirective(d);
        }
    }

    for (const QJsonValue &val : obj.value(QStringLiteral("embeddedPlots")).toArray()) {
        const QJsonObject eo = val.toObject();
        EmbeddedPlotInstance ep;
        ep.id = eo.value(QStringLiteral("id")).toString();
        ep.position = QPointF(eo.value(QStringLiteral("x")).toDouble(),
                              eo.value(QStringLiteral("y")).toDouble());
        ep.size = QSizeF(eo.value(QStringLiteral("width")).toDouble(380.0),
                         eo.value(QStringLiteral("height")).toDouble(260.0));
        ep.figureJson = eo.value(QStringLiteral("figure")).toObject();
        doc.addEmbeddedPlot(std::move(ep));
    }

    QList<QJsonObject> wsPlots;
    for (const QJsonValue &val : obj.value(QStringLiteral("workspacePlots")).toArray()) {
        if (val.isObject()) {
            wsPlots.push_back(val.toObject());
        }
    }
    if (!wsPlots.isEmpty()) {
        doc.setWorkspacePlots(std::move(wsPlots));
    }

    return doc;
}

std::optional<SchematicDocument> SchematicSerializer::fromJsonBytes(const QByteArray &bytes,
                                                                    QString *errorMessage) {
    QJsonParseError err{};
    const QJsonDocument jdoc = QJsonDocument::fromJson(bytes, &err);
    if (err.error != QJsonParseError::NoError || !jdoc.isObject()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Invalid schematic JSON: %1").arg(err.errorString());
        }
        return std::nullopt;
    }
    return fromJsonObject(jdoc.object(), errorMessage);
}

bool SchematicSerializer::saveToFile(const SchematicDocument &doc,
                                     const QString &filePath,
                                     QString *errorMessage) {
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Could not open %1 for writing.").arg(filePath);
        }
        return false;
    }

    const QByteArray bytes = toJsonBytes(doc);
    if (file.write(bytes) != bytes.size()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Failed writing schematic to %1.").arg(filePath);
        }
        return false;
    }
    return true;
}

std::optional<SchematicDocument> SchematicSerializer::loadFromFile(const QString &filePath,
                                                                   QString *errorMessage) {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Could not open %1 for reading.").arg(filePath);
        }
        return std::nullopt;
    }

    auto doc = fromJsonBytes(file.readAll(), errorMessage);
    if (doc.has_value()) {
        doc->setFilePath(filePath);
    }
    return doc;
}

} // namespace qucsse::core
