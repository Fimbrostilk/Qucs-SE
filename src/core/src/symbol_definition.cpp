#include "qucsse/core/symbol_definition.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <cmath>
#include <limits>

namespace qucsse::core {

namespace {

int normalizeRotation(int rotationDeg) {
    int r = rotationDeg % 360;
    if (r < 0) {
        r += 360;
    }
    return ((r + 45) / 90 * 90) % 360;
}

} // namespace

QPointF transformSymbolPoint(const QPointF &localPoint,
                             const QPointF &origin,
                             int rotationDeg,
                             bool mirrorX) {
    const double x = mirrorX ? -localPoint.x() : localPoint.x();
    const double y = localPoint.y();

    double rx = x;
    double ry = y;
    switch (normalizeRotation(rotationDeg)) {
    case 90:
        rx = -y;
        ry = x;
        break;
    case 180:
        rx = -x;
        ry = -y;
        break;
    case 270:
        rx = y;
        ry = -x;
        break;
    case 0:
    default:
        break;
    }

    return QPointF(origin.x() + rx, origin.y() + ry);
}

QRectF SymbolDefinition::boundingRect() const {
    double minX = std::numeric_limits<double>::max();
    double minY = std::numeric_limits<double>::max();
    double maxX = std::numeric_limits<double>::lowest();
    double maxY = std::numeric_limits<double>::lowest();

    auto includePoint = [&](const QPointF &pt) {
        minX = std::min(minX, pt.x());
        minY = std::min(minY, pt.y());
        maxX = std::max(maxX, pt.x());
        maxY = std::max(maxY, pt.y());
    };

    auto includeRect = [&](const QRectF &r) {
        includePoint(r.topLeft());
        includePoint(r.bottomRight());
    };

    for (const auto &pin : pins) {
        includePoint(pin.position);
    }

    for (const auto &prim : primitives) {
        switch (prim.type) {
        case PrimitiveType::Line:
            includePoint(prim.p1);
            includePoint(prim.p2);
            break;
        case PrimitiveType::Rect:
        case PrimitiveType::Ellipse:
        case PrimitiveType::Arc:
            includeRect(prim.rect);
            break;
        case PrimitiveType::Polyline:
            for (const auto &pt : prim.points) {
                includePoint(pt);
            }
            break;
        case PrimitiveType::Text:
            includePoint(prim.p1);
            break;
        }
    }

    if (minX > maxX || minY > maxY) {
        return QRectF(-20.0, -20.0, 40.0, 40.0);
    }
    return QRectF(QPointF(minX, minY), QPointF(maxX, maxY)).adjusted(-3.0, -3.0, 3.0, 3.0);
}

std::optional<SymbolDefinition> SymbolDefinition::fromJson(const QJsonObject &obj,
                                                           QString *errorMessage) {
    SymbolDefinition sym;
    sym.schemaVersion = obj.value(QStringLiteral("schemaVersion")).toInt(1);
    sym.id = obj.value(QStringLiteral("id")).toString().trimmed();
    sym.name = obj.value(QStringLiteral("name")).toString().trimmed();
    sym.category = obj.value(QStringLiteral("category")).toString(QStringLiteral("General"));
    sym.style = obj.value(QStringLiteral("style")).toString(QStringLiteral("american"));
    sym.isGround = obj.value(QStringLiteral("isGround")).toBool(false);
    sym.isPowerRail = obj.value(QStringLiteral("isPowerRail")).toBool(false);
    sym.defaultNetName = obj.value(QStringLiteral("defaultNetName")).toString().trimmed();

    if (sym.id.isEmpty() || sym.name.isEmpty()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Symbol missing required 'id' or 'name' field.");
        }
        return std::nullopt;
    }

    const QJsonObject spiceObj = obj.value(QStringLiteral("spice")).toObject();
    sym.spice.prefix = spiceObj.value(QStringLiteral("prefix")).toString();
    sym.spice.lineTemplate = spiceObj.value(QStringLiteral("template")).toString();
    const QJsonObject defaultsObj = spiceObj.value(QStringLiteral("defaultParams")).toObject();
    for (auto it = defaultsObj.constBegin(); it != defaultsObj.constEnd(); ++it) {
        sym.spice.defaultParams.insert(it.key(), it.value().toString());
    }
    const QJsonArray modelsArr = spiceObj.value(QStringLiteral("defaultModels")).toArray();
    for (const QJsonValue &mv : modelsArr) {
        const QString line = mv.toString();
        if (!line.trimmed().isEmpty()) {
            sym.spice.defaultModels.push_back(line);
        }
    }

    const QJsonObject ctikzObj = obj.value(QStringLiteral("circuitikz")).toObject();
    sym.circuitikz.element = ctikzObj.value(QStringLiteral("element")).toString();
    sym.circuitikz.lcapyPrefix = ctikzObj.value(QStringLiteral("lcapyPrefix")).toString();

    if (obj.contains(QStringLiteral("labelOffset"))) {
        const QJsonObject lo = obj.value(QStringLiteral("labelOffset")).toObject();
        sym.labelOffset = QPointF(lo.value(QStringLiteral("x")).toDouble(0.0),
                                  lo.value(QStringLiteral("y")).toDouble(-20.0));
    }
    if (obj.contains(QStringLiteral("valueOffset"))) {
        const QJsonObject vo = obj.value(QStringLiteral("valueOffset")).toObject();
        sym.valueOffset = QPointF(vo.value(QStringLiteral("x")).toDouble(0.0),
                                  vo.value(QStringLiteral("y")).toDouble(22.0));
    }

    const QJsonArray pinsArr = obj.value(QStringLiteral("pins")).toArray();
    for (const QJsonValue &val : pinsArr) {
        const QJsonObject po = val.toObject();
        SymbolPin pin;
        pin.name = po.value(QStringLiteral("name")).toString();
        pin.position = QPointF(po.value(QStringLiteral("x")).toDouble(),
                               po.value(QStringLiteral("y")).toDouble());
        pin.direction = po.value(QStringLiteral("direction")).toString();
        if (!pin.name.isEmpty()) {
            sym.pins.push_back(std::move(pin));
        }
    }

    const QJsonArray primsArr = obj.value(QStringLiteral("primitives")).toArray();
    for (const QJsonValue &val : primsArr) {
        const QJsonObject po = val.toObject();
        const QString typeStr = po.value(QStringLiteral("type")).toString();
        SymbolPrimitive prim;
        prim.role = po.value(QStringLiteral("role")).toString(QStringLiteral("component"));
        prim.filled = po.value(QStringLiteral("filled")).toBool(false);
        prim.strokeWidth = po.value(QStringLiteral("strokeWidth")).toDouble(0.0);

        if (typeStr == QStringLiteral("line")) {
            prim.type = PrimitiveType::Line;
            prim.p1 = QPointF(po.value(QStringLiteral("x1")).toDouble(),
                              po.value(QStringLiteral("y1")).toDouble());
            prim.p2 = QPointF(po.value(QStringLiteral("x2")).toDouble(),
                              po.value(QStringLiteral("y2")).toDouble());
        } else if (typeStr == QStringLiteral("rect")) {
            prim.type = PrimitiveType::Rect;
            prim.rect = QRectF(po.value(QStringLiteral("x")).toDouble(),
                               po.value(QStringLiteral("y")).toDouble(),
                               po.value(QStringLiteral("width")).toDouble(),
                               po.value(QStringLiteral("height")).toDouble());
        } else if (typeStr == QStringLiteral("ellipse")) {
            prim.type = PrimitiveType::Ellipse;
            prim.rect = QRectF(po.value(QStringLiteral("x")).toDouble(),
                               po.value(QStringLiteral("y")).toDouble(),
                               po.value(QStringLiteral("width")).toDouble(),
                               po.value(QStringLiteral("height")).toDouble());
        } else if (typeStr == QStringLiteral("polyline")) {
            prim.type = PrimitiveType::Polyline;
            prim.closed = po.value(QStringLiteral("closed")).toBool(false);
            const QJsonArray pts = po.value(QStringLiteral("points")).toArray();
            for (const QJsonValue &ptVal : pts) {
                const QJsonArray pair = ptVal.toArray();
                if (pair.size() >= 2) {
                    prim.points.push_back(QPointF(pair.at(0).toDouble(), pair.at(1).toDouble()));
                }
            }
        } else if (typeStr == QStringLiteral("arc")) {
            prim.type = PrimitiveType::Arc;
            prim.rect = QRectF(po.value(QStringLiteral("x")).toDouble(),
                               po.value(QStringLiteral("y")).toDouble(),
                               po.value(QStringLiteral("width")).toDouble(),
                               po.value(QStringLiteral("height")).toDouble());
            prim.startAngleDeg = po.value(QStringLiteral("startAngle")).toDouble();
            prim.spanAngleDeg = po.value(QStringLiteral("spanAngle")).toDouble();
        } else if (typeStr == QStringLiteral("text")) {
            prim.type = PrimitiveType::Text;
            prim.p1 = QPointF(po.value(QStringLiteral("x")).toDouble(),
                              po.value(QStringLiteral("y")).toDouble());
            prim.text = po.value(QStringLiteral("text")).toString();
            prim.fontSize = po.value(QStringLiteral("fontSize")).toDouble(10.0);
        } else {
            continue;
        }

        sym.primitives.push_back(std::move(prim));
    }

    return sym;
}

std::optional<SymbolDefinition> SymbolDefinition::loadFromFile(const QString &filePath,
                                                               QString *errorMessage) {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Cannot open symbol file: %1").arg(filePath);
        }
        return std::nullopt;
    }

    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Invalid JSON in %1: %2")
                                .arg(filePath, parseError.errorString());
        }
        return std::nullopt;
    }

    auto sym = fromJson(doc.object(), errorMessage);
    if (sym.has_value()) {
        sym->sourceFilePath = QFileInfo(filePath).absoluteFilePath();
    }
    return sym;
}

QJsonObject SymbolDefinition::toJson() const {
    auto roundCoord = [](double v) { return std::round(v * 100.0) / 100.0; };

    QJsonObject obj;
    obj.insert(QStringLiteral("schemaVersion"), schemaVersion);
    obj.insert(QStringLiteral("id"), id);
    obj.insert(QStringLiteral("name"), name);
    obj.insert(QStringLiteral("category"), category);
    obj.insert(QStringLiteral("style"), style);
    obj.insert(QStringLiteral("isGround"), isGround);
    if (isPowerRail) {
        obj.insert(QStringLiteral("isPowerRail"), true);
    }
    if (!defaultNetName.isEmpty()) {
        obj.insert(QStringLiteral("defaultNetName"), defaultNetName);
    }

    QJsonObject spiceObj;
    spiceObj.insert(QStringLiteral("prefix"), spice.prefix);
    spiceObj.insert(QStringLiteral("template"), spice.lineTemplate);
    QJsonObject defaultParamsObj;
    for (auto it = spice.defaultParams.cbegin(); it != spice.defaultParams.cend(); ++it) {
        defaultParamsObj.insert(it.key(), it.value());
    }
    spiceObj.insert(QStringLiteral("defaultParams"), defaultParamsObj);
    if (!spice.defaultModels.isEmpty()) {
        QJsonArray modelsArr;
        for (const QString &m : spice.defaultModels) {
            modelsArr.append(m);
        }
        spiceObj.insert(QStringLiteral("defaultModels"), modelsArr);
    }
    obj.insert(QStringLiteral("spice"), spiceObj);

    QJsonObject ctikzObj;
    ctikzObj.insert(QStringLiteral("element"), circuitikz.element);
    ctikzObj.insert(QStringLiteral("lcapyPrefix"), circuitikz.lcapyPrefix);
    obj.insert(QStringLiteral("circuitikz"), ctikzObj);

    QJsonObject lo;
    lo.insert(QStringLiteral("x"), roundCoord(labelOffset.x()));
    lo.insert(QStringLiteral("y"), roundCoord(labelOffset.y()));
    obj.insert(QStringLiteral("labelOffset"), lo);

    QJsonObject vo;
    vo.insert(QStringLiteral("x"), roundCoord(valueOffset.x()));
    vo.insert(QStringLiteral("y"), roundCoord(valueOffset.y()));
    obj.insert(QStringLiteral("valueOffset"), vo);

    QJsonArray pinsArr;
    for (const auto &pin : pins) {
        QJsonObject po;
        po.insert(QStringLiteral("name"), pin.name);
        po.insert(QStringLiteral("x"), roundCoord(pin.position.x()));
        po.insert(QStringLiteral("y"), roundCoord(pin.position.y()));
        if (!pin.direction.isEmpty()) {
            po.insert(QStringLiteral("direction"), pin.direction);
        }
        pinsArr.append(po);
    }
    obj.insert(QStringLiteral("pins"), pinsArr);

    QJsonArray primsArr;
    for (const auto &prim : primitives) {
        QJsonObject po;
        switch (prim.type) {
        case PrimitiveType::Line:
            po.insert(QStringLiteral("type"), QStringLiteral("line"));
            po.insert(QStringLiteral("x1"), roundCoord(prim.p1.x()));
            po.insert(QStringLiteral("y1"), roundCoord(prim.p1.y()));
            po.insert(QStringLiteral("x2"), roundCoord(prim.p2.x()));
            po.insert(QStringLiteral("y2"), roundCoord(prim.p2.y()));
            break;
        case PrimitiveType::Rect:
            po.insert(QStringLiteral("type"), QStringLiteral("rect"));
            po.insert(QStringLiteral("x"), roundCoord(prim.rect.x()));
            po.insert(QStringLiteral("y"), roundCoord(prim.rect.y()));
            po.insert(QStringLiteral("width"), roundCoord(prim.rect.width()));
            po.insert(QStringLiteral("height"), roundCoord(prim.rect.height()));
            break;
        case PrimitiveType::Ellipse:
            po.insert(QStringLiteral("type"), QStringLiteral("ellipse"));
            po.insert(QStringLiteral("x"), roundCoord(prim.rect.x()));
            po.insert(QStringLiteral("y"), roundCoord(prim.rect.y()));
            po.insert(QStringLiteral("width"), roundCoord(prim.rect.width()));
            po.insert(QStringLiteral("height"), roundCoord(prim.rect.height()));
            break;
        case PrimitiveType::Polyline: {
            po.insert(QStringLiteral("type"), QStringLiteral("polyline"));
            QJsonArray pts;
            for (const auto &pt : prim.points) {
                QJsonArray pair;
                pair.append(roundCoord(pt.x()));
                pair.append(roundCoord(pt.y()));
                pts.append(pair);
            }
            po.insert(QStringLiteral("points"), pts);
            if (prim.closed) {
                po.insert(QStringLiteral("closed"), true);
            }
            break;
        }
        case PrimitiveType::Arc:
            po.insert(QStringLiteral("type"), QStringLiteral("arc"));
            po.insert(QStringLiteral("x"), roundCoord(prim.rect.x()));
            po.insert(QStringLiteral("y"), roundCoord(prim.rect.y()));
            po.insert(QStringLiteral("width"), roundCoord(prim.rect.width()));
            po.insert(QStringLiteral("height"), roundCoord(prim.rect.height()));
            po.insert(QStringLiteral("startAngle"), roundCoord(prim.startAngleDeg));
            po.insert(QStringLiteral("spanAngle"), roundCoord(prim.spanAngleDeg));
            break;
        case PrimitiveType::Text:
            po.insert(QStringLiteral("type"), QStringLiteral("text"));
            po.insert(QStringLiteral("x"), roundCoord(prim.p1.x()));
            po.insert(QStringLiteral("y"), roundCoord(prim.p1.y()));
            po.insert(QStringLiteral("text"), prim.text);
            po.insert(QStringLiteral("fontSize"), roundCoord(prim.fontSize));
            break;
        }
        if (prim.filled) {
            po.insert(QStringLiteral("filled"), true);
        }
        if (prim.strokeWidth > 0.0) {
            po.insert(QStringLiteral("strokeWidth"), roundCoord(prim.strokeWidth));
        }
        po.insert(QStringLiteral("role"), prim.role.isEmpty() ? QStringLiteral("component") : prim.role);
        primsArr.append(po);
    }
    obj.insert(QStringLiteral("primitives"), primsArr);

    return obj;
}

QByteArray SymbolDefinition::toJsonBytes() const {
    return QJsonDocument(toJson()).toJson(QJsonDocument::Indented);
}

bool SymbolDefinition::saveToFile(const QString &filePath, QString *errorMessage) const {
    const QFileInfo fi(filePath);
    if (!fi.absolutePath().isEmpty()) {
        QDir().mkpath(fi.absolutePath());
    }
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Cannot open file for writing: %1 (%2)")
                                .arg(filePath, file.errorString());
        }
        return false;
    }
    const QByteArray bytes = toJsonBytes();
    if (file.write(bytes) != bytes.size()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Failed writing symbol to %1").arg(filePath);
        }
        return false;
    }
    return true;
}

} // namespace qucsse::core
