#include "qucsse/core/symbol_definition.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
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
    return QRectF(QPointF(minX, minY), QPointF(maxX, maxY)).adjusted(-6.0, -6.0, 6.0, 6.0);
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
    for (auto it = defaultsObj.begin(); it != defaultsObj.end(); ++it) {
        sym.spice.defaultParams.insert(it.key(), it.value().toString());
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

    return fromJson(doc.object(), errorMessage);
}

} // namespace qucsse::core
