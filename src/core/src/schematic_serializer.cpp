#include "qucsse/core/schematic_serializer.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>

#include <algorithm>
#include <cmath>

namespace qucsse::core {

namespace {

QString complexFormatToString(ComplexFormat fmt) {
    switch (fmt) {
    case ComplexFormat::Polar: return QStringLiteral("polar");
    case ComplexFormat::Rectangular: return QStringLiteral("rect");
    case ComplexFormat::Both: return QStringLiteral("both");
    case ComplexFormat::DbAngle: return QStringLiteral("db_angle");
    case ComplexFormat::Auto:
    default: return QStringLiteral("auto");
    }
}

ComplexFormat complexFormatFromString(const QString &s, ComplexFormat fallback) {
    const QString low = s.trimmed().toLower();
    if (low == QStringLiteral("polar")) return ComplexFormat::Polar;
    if (low == QStringLiteral("rect") || low == QStringLiteral("rectangular")) return ComplexFormat::Rectangular;
    if (low == QStringLiteral("both")) return ComplexFormat::Both;
    if (low == QStringLiteral("db_angle") || low == QStringLiteral("db")) return ComplexFormat::DbAngle;
    if (low == QStringLiteral("auto")) return ComplexFormat::Auto;
    return fallback;
}

} // namespace

QJsonObject SchematicSerializer::toJsonObject(const SchematicDocument &doc) {
    QJsonObject root;
    root.insert(QStringLiteral("schemaVersion"), 1);
    root.insert(QStringLiteral("title"), doc.title());
    root.insert(QStringLiteral("gridStep"), doc.gridStep());
    root.insert(QStringLiteral("simulationEngine"), doc.simulationEngine());
    if (!doc.notebookPath().trimmed().isEmpty()) {
        root.insert(QStringLiteral("notebookPath"), doc.notebookPath().trimmed());
    }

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

    if (!doc.spiceDirectives().isEmpty()) {
        QJsonArray dirArr;
        for (const QString &d : doc.spiceDirectives()) {
            dirArr.append(d);
        }
        root.insert(QStringLiteral("directives"), dirArr);
    }

    if (!doc.codeBlocks().isEmpty()) {
        QJsonArray cbArr;
        for (const auto &cb : doc.codeBlocks()) {
            QJsonObject bo;
            bo.insert(QStringLiteral("id"), cb.id);
            bo.insert(QStringLiteral("title"), cb.title);
            bo.insert(QStringLiteral("kind"), cb.kind);
            bo.insert(QStringLiteral("code"), cb.code);
            bo.insert(QStringLiteral("x"), cb.position.x());
            bo.insert(QStringLiteral("y"), cb.position.y());
            bo.insert(QStringLiteral("showCode"), cb.showCode);
            bo.insert(QStringLiteral("enabled"), cb.enabled);
            bo.insert(QStringLiteral("placement"),
                      cb.placement == CodeBlockPlacement::Header ? QStringLiteral("header")
                                                                 : QStringLiteral("footer"));
            bo.insert(QStringLiteral("order"), cb.order);
            if (!cb.wrapperParams.isEmpty()) {
                QJsonObject wpObj;
                for (auto it = cb.wrapperParams.cbegin(); it != cb.wrapperParams.cend(); ++it) {
                    wpObj.insert(it.key(), it.value());
                }
                bo.insert(QStringLiteral("wrapperParams"), wpObj);
            }
            cbArr.append(bo);
        }
        root.insert(QStringLiteral("codeBlocks"), cbArr);
    }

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

    if (!doc.symbolicCards().isEmpty()) {
        QJsonArray scArr;
        for (const auto &sc : doc.symbolicCards()) {
            QJsonObject so;
            so.insert(QStringLiteral("id"), sc.id);
            so.insert(QStringLiteral("title"), sc.title);
            so.insert(QStringLiteral("analysisType"), sc.analysisType);
            if (!sc.nodePos.isEmpty()) {
                so.insert(QStringLiteral("nodePos"), sc.nodePos);
            }
            if (!sc.nodeNeg.isEmpty()) {
                so.insert(QStringLiteral("nodeNeg"), sc.nodeNeg);
            }
            if (!sc.inPos.isEmpty()) {
                so.insert(QStringLiteral("inPos"), sc.inPos);
            }
            if (!sc.inNeg.isEmpty()) {
                so.insert(QStringLiteral("inNeg"), sc.inNeg);
            }
            so.insert(QStringLiteral("symbolicValues"), sc.symbolicValues);
            so.insert(QStringLiteral("removePortSources"), sc.removePortSources);
            if (!sc.omegaValue.isEmpty()) {
                so.insert(QStringLiteral("omegaValue"), sc.omegaValue);
                so.insert(QStringLiteral("omegaUnit"), sc.omegaUnit);
            }
            so.insert(QStringLiteral("summaryText"), sc.summaryText);
            if (!sc.latex.isEmpty()) {
                so.insert(QStringLiteral("latex"), sc.latex);
            }
            if (!sc.targetFilter.isEmpty()) {
                so.insert(QStringLiteral("targetFilter"), sc.targetFilter);
            }
            if (!sc.variablesText.isEmpty()) {
                so.insert(QStringLiteral("variablesText"), sc.variablesText);
            }
            if (!sc.texCode.isEmpty()) {
                so.insert(QStringLiteral("texCode"), sc.texCode);
            }
            if (sc.texAdvancedMode) {
                so.insert(QStringLiteral("texAdvancedMode"), true);
            }
            if (!sc.texPreamble.isEmpty()) {
                so.insert(QStringLiteral("texPreamble"), sc.texPreamble);
            }
            if (!sc.showFrame) {
                so.insert(QStringLiteral("showFrame"), false);
            }
            if (sc.analysisType == QStringLiteral("live_vars")) {
                so.insert(QStringLiteral("complexFormat"), complexFormatToString(sc.complexFormat));
                so.insert(QStringLiteral("precision"), sc.precision);
            }
            if (!sc.cachedSvg.trimmed().isEmpty()) {
                const QByteArray compressed = qCompress(sc.cachedSvg.toUtf8(), 9);
                so.insert(QStringLiteral("cachedSvgZ"),
                          QString::fromLatin1(compressed.toBase64()));
                const QString hash =
                    sc.cachedSvgHash.isEmpty() ? sc.computeSourceHash() : sc.cachedSvgHash;
                so.insert(QStringLiteral("cachedSvgHash"), hash);
            }
            so.insert(QStringLiteral("x"), sc.position.x());
            so.insert(QStringLiteral("y"), sc.position.y());
            if (sc.size.isValid() && sc.size.width() > 0.0 && sc.size.height() > 0.0) {
                so.insert(QStringLiteral("width"), sc.size.width());
                so.insert(QStringLiteral("height"), sc.size.height());
            }
            scArr.append(so);
        }
        root.insert(QStringLiteral("symbolicCards"), scArr);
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
    doc.setSimulationEngine(
        obj.value(QStringLiteral("simulationEngine")).toString(QStringLiteral("ngspice")));
    doc.setNotebookPath(obj.value(QStringLiteral("notebookPath")).toString().trimmed());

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
        for (auto it = paramsObj.constBegin(); it != paramsObj.constEnd(); ++it) {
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

    QStringList legacyDirectives;
    for (const QJsonValue &val : obj.value(QStringLiteral("directives")).toArray()) {
        const QString d = val.toString();
        if (!d.isEmpty()) {
            legacyDirectives.push_back(d);
        }
    }

    for (const QJsonValue &val : obj.value(QStringLiteral("codeBlocks")).toArray()) {
        const QJsonObject bo = val.toObject();
        CodeBlockInstance cb;
        cb.id = bo.value(QStringLiteral("id")).toString();
        cb.title = bo.value(QStringLiteral("title")).toString(QStringLiteral("SPICE Directives"));
        cb.kind = bo.value(QStringLiteral("kind")).toString(QStringLiteral("spice_code"));
        cb.code = bo.value(QStringLiteral("code")).toString();
        if (cb.kind == QStringLiteral("equations")) {
            // Migrate legacy Equations blocks into commented SPICE code blocks so no text is lost.
            cb.kind = QStringLiteral("spice_code");
            QStringList commented;
            commented << QStringLiteral("* [Migrated legacy Equations block — use native SPICE .control / .meas]");
            const QStringList lines = cb.code.split(QLatin1Char('\n'));
            for (const QString &raw : lines) {
                QString line = raw;
                if (line.endsWith(QLatin1Char('\r'))) {
                    line.chop(1);
                }
                if (line.trimmed().isEmpty()) {
                    commented << QString();
                } else if (line.trimmed().startsWith(QLatin1Char('*'))) {
                    commented << line;
                } else {
                    commented << QStringLiteral("* %1").arg(line);
                }
            }
            cb.code = commented.join(QLatin1Char('\n'));
        }
        cb.position = QPointF(bo.value(QStringLiteral("x")).toDouble(),
                              bo.value(QStringLiteral("y")).toDouble());
        cb.showCode = bo.value(QStringLiteral("showCode")).toBool(true);
        cb.enabled = bo.value(QStringLiteral("enabled")).toBool(true);
        const QString placeStr = bo.value(QStringLiteral("placement")).toString().toLower();
        cb.placement = (placeStr == QStringLiteral("header")) ? CodeBlockPlacement::Header
                                                              : CodeBlockPlacement::Footer;
        cb.order = bo.value(QStringLiteral("order")).toInt(0);
        const QJsonObject wpObj = bo.value(QStringLiteral("wrapperParams")).toObject();
        for (auto it = wpObj.constBegin(); it != wpObj.constEnd(); ++it) {
            cb.wrapperParams.insert(it.key(), it.value().toString());
        }
        doc.addCodeBlock(std::move(cb));
    }

    // Automatic migration: legacy document-level `directives` become a visible CodeBlockInstance
    // so older .qse.json files seamlessly adopt the new on-canvas code block workflow.
    if (!legacyDirectives.isEmpty()) {
        if (doc.codeBlocks().isEmpty()) {
            double minX = -120.0;
            double maxY = 80.0;
            bool hasBounds = false;
            for (const auto &c : doc.components()) {
                if (!hasBounds) {
                    minX = c.position.x();
                    maxY = c.position.y();
                    hasBounds = true;
                } else {
                    minX = std::min(minX, c.position.x());
                    maxY = std::max(maxY, c.position.y());
                }
            }
            for (const auto &w : doc.wires()) {
                if (!hasBounds) {
                    minX = std::min(w.start.x(), w.end.x());
                    maxY = std::max(w.start.y(), w.end.y());
                    hasBounds = true;
                } else {
                    minX = std::min({minX, w.start.x(), w.end.x()});
                    maxY = std::max({maxY, w.start.y(), w.end.y()});
                }
            }
            const double step = static_cast<double>(std::max(5, doc.gridStep()));
            const double snapX = std::round(minX / step) * step;
            const double snapY = std::round((maxY + 60.0) / step) * step;

            CodeBlockInstance migrated;
            migrated.id = QStringLiteral("code-migrated");
            migrated.title = QStringLiteral("SPICE Directives");
            migrated.kind = QStringLiteral("spice_code");
            migrated.code = legacyDirectives.join(QLatin1Char('\n'));
            migrated.position = QPointF(snapX, snapY);
            migrated.showCode = true;
            migrated.enabled = true;
            migrated.placement = CodeBlockPlacement::Footer;
            migrated.order = 0;
            doc.addCodeBlock(std::move(migrated));
        } else {
            doc.setSpiceDirectives(legacyDirectives);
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

    // Migrate legacy `resultTables` into unified `live_vars` Results Display cards.
    for (const QJsonValue &val : obj.value(QStringLiteral("resultTables")).toArray()) {
        const QJsonObject ro = val.toObject();
        SymbolicCardInstance sc;
        sc.id = ro.value(QStringLiteral("id")).toString();
        sc.title = ro.value(QStringLiteral("title")).toString(QStringLiteral("Results Display"));
        sc.analysisType = QStringLiteral("live_vars");
        sc.position = QPointF(ro.value(QStringLiteral("x")).toDouble(),
                              ro.value(QStringLiteral("y")).toDouble());
        const double w = ro.value(QStringLiteral("width")).toDouble(0.0);
        const double h = ro.value(QStringLiteral("height")).toDouble(0.0);
        if (w > 0.0 && h > 0.0) {
            sc.size = QSizeF(w, h);
        }
        sc.complexFormat = complexFormatFromString(
            ro.value(QStringLiteral("complexFormat")).toString(), ComplexFormat::Both);
        sc.precision = std::clamp(ro.value(QStringLiteral("precision")).toInt(4), 2, 8);
        const QString defAnalysis = ro.value(QStringLiteral("defaultAnalysis")).toString().trimmed();
        QStringList varLines;
        for (const QJsonValue &rv : ro.value(QStringLiteral("rows")).toArray()) {
            const QJsonObject rObj = rv.toObject();
            const QString label = rObj.value(QStringLiteral("label")).toString().trimmed();
            QString expr = rObj.value(QStringLiteral("expression")).toString().trimmed();
            if (expr.isEmpty()) {
                continue;
            }
            if (!defAnalysis.isEmpty() && !expr.contains(QLatin1Char('.')) &&
                expr.contains(QLatin1Char('('))) {
                expr = QStringLiteral("%1.%2").arg(defAnalysis, expr);
            }
            if (!label.isEmpty() && label.compare(expr, Qt::CaseInsensitive) != 0) {
                varLines << QStringLiteral("%1 = %2").arg(label, expr);
            } else {
                varLines << expr;
            }
        }
        sc.variablesText = varLines.join(QLatin1Char('\n'));
        doc.addSymbolicCard(std::move(sc));
    }

    for (const QJsonValue &val : obj.value(QStringLiteral("symbolicCards")).toArray()) {
        const QJsonObject so = val.toObject();
        SymbolicCardInstance sc;
        sc.id = so.value(QStringLiteral("id")).toString();
        sc.title = so.value(QStringLiteral("title")).toString(QStringLiteral("Symbolic Result"));
        sc.analysisType =
            so.value(QStringLiteral("analysisType")).toString(QStringLiteral("impedance"));
        sc.nodePos = so.value(QStringLiteral("nodePos")).toString();
        sc.nodeNeg = so.value(QStringLiteral("nodeNeg")).toString(QStringLiteral("0"));
        sc.inPos = so.value(QStringLiteral("inPos")).toString();
        sc.inNeg = so.value(QStringLiteral("inNeg")).toString(QStringLiteral("0"));
        sc.symbolicValues = so.value(QStringLiteral("symbolicValues")).toBool(true);
        sc.removePortSources = so.value(QStringLiteral("removePortSources")).toBool(true);
        sc.omegaValue = so.value(QStringLiteral("omegaValue")).toString();
        sc.omegaUnit = so.value(QStringLiteral("omegaUnit")).toString(QStringLiteral("rad/s"));
        sc.summaryText = so.value(QStringLiteral("summaryText")).toString();
        sc.latex = so.value(QStringLiteral("latex")).toString();
        sc.targetFilter = so.value(QStringLiteral("targetFilter")).toString();
        sc.variablesText = so.value(QStringLiteral("variablesText")).toString();
        sc.texCode = so.value(QStringLiteral("texCode")).toString();
        sc.texAdvancedMode = so.value(QStringLiteral("texAdvancedMode")).toBool(false);
        sc.texPreamble = so.value(QStringLiteral("texPreamble")).toString();
        sc.showFrame = so.value(QStringLiteral("showFrame")).toBool(true);
        sc.complexFormat = complexFormatFromString(
            so.value(QStringLiteral("complexFormat")).toString(), ComplexFormat::Both);
        sc.precision = std::clamp(so.value(QStringLiteral("precision")).toInt(4), 2, 8);
        const QString svgZ = so.value(QStringLiteral("cachedSvgZ")).toString();
        if (!svgZ.isEmpty()) {
            const QByteArray raw = qUncompress(QByteArray::fromBase64(svgZ.toLatin1()));
            if (!raw.isEmpty()) {
                sc.cachedSvg = QString::fromUtf8(raw);
            }
        }
        sc.cachedSvgHash = so.value(QStringLiteral("cachedSvgHash")).toString();
        sc.position = QPointF(so.value(QStringLiteral("x")).toDouble(),
                              so.value(QStringLiteral("y")).toDouble());
        const double scW = so.value(QStringLiteral("width")).toDouble(0.0);
        const double scH = so.value(QStringLiteral("height")).toDouble(0.0);
        if (scW > 0.0 && scH > 0.0) {
            sc.size = QSizeF(scW, scH);
        }
        doc.addSymbolicCard(std::move(sc));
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
    const QFileInfo fi(filePath);
    if (!fi.absolutePath().isEmpty()) {
        QDir().mkpath(fi.absolutePath());
    }
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Could not open %1 for writing: %2")
                                .arg(filePath, file.errorString());
        }
        return false;
    }

    const QByteArray bytes = toJsonBytes(doc);
    if (file.write(bytes) != bytes.size()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Failed writing schematic to %1: %2")
                                .arg(filePath, file.errorString());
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
            *errorMessage = QStringLiteral("Could not open %1 for reading: %2")
                                .arg(filePath, file.errorString());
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
