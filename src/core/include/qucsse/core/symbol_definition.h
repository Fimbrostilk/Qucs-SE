#pragma once

#include <QByteArray>
#include <QList>
#include <QMap>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QStringList>

#include <optional>

class QJsonObject;

namespace qucsse::core {

enum class PrimitiveType {
    Line,
    Rect,
    Ellipse,
    Polyline,
    Arc,
    Text,
};

struct SymbolPrimitive {
    PrimitiveType type = PrimitiveType::Line;
    QString role = QStringLiteral("component");
    QPointF p1;
    QPointF p2;
    QRectF rect;
    QList<QPointF> points;
    bool closed = false;
    bool filled = false;
    double strokeWidth = 0.0;
    double startAngleDeg = 0.0;
    double spanAngleDeg = 0.0;
    QString text;
    double fontSize = 10.0;
};

struct SymbolPin {
    QString name;
    QPointF position;
    QString direction;
};

struct SpiceTemplate {
    QString prefix;
    QString lineTemplate;
    QMap<QString, QString> defaultParams;
    QStringList defaultModels;
};

struct CircuitikzMapping {
    QString element;
    QString lcapyPrefix;
};

struct SymbolDefinition {
    int schemaVersion = 1;
    QString id;
    QString name;
    QString category;
    QString style = QStringLiteral("american");
    bool isGround = false;
    bool isPowerRail = false;
    QString defaultNetName;
    SpiceTemplate spice;
    CircuitikzMapping circuitikz;
    QPointF labelOffset{0.0, -20.0};
    QPointF valueOffset{0.0, 22.0};
    QList<SymbolPin> pins;
    QList<SymbolPrimitive> primitives;
    QString sourceFilePath;

    QRectF boundingRect() const;
    QJsonObject toJson() const;
    QByteArray toJsonBytes() const;
    bool saveToFile(const QString &filePath, QString *errorMessage = nullptr) const;

    static std::optional<SymbolDefinition> fromJson(const QJsonObject &obj,
                                                    QString *errorMessage = nullptr);
    static std::optional<SymbolDefinition> loadFromFile(const QString &filePath,
                                                        QString *errorMessage = nullptr);
};

QPointF transformSymbolPoint(const QPointF &localPoint,
                             const QPointF &origin,
                             int rotationDeg,
                             bool mirrorX);

} // namespace qucsse::core
