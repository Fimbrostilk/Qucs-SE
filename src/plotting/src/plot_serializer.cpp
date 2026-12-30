#include "qucsse/plotting/plot_serializer.h"

#include <QJsonArray>

#include <algorithm>
#include <cmath>

namespace qucsse::plotting {

namespace {

QString plotTypeToString(PlotType t) {
    switch (t) {
    case PlotType::Cartesian:
        return QStringLiteral("cartesian");
    case PlotType::Polar:
        return QStringLiteral("polar");
    case PlotType::Smith:
        return QStringLiteral("smith");
    case PlotType::Fft:
        return QStringLiteral("fft");
    }
    return QStringLiteral("cartesian");
}

PlotType stringToPlotType(const QString &s) {
    const QString l = s.trimmed().toLower();
    if (l == QStringLiteral("polar")) {
        return PlotType::Polar;
    }
    if (l == QStringLiteral("smith")) {
        return PlotType::Smith;
    }
    if (l == QStringLiteral("fft")) {
        return PlotType::Fft;
    }
    return PlotType::Cartesian;
}

QString themePresetToString(ThemePreset p) {
    switch (p) {
    case ThemePreset::SystemTheme:
        return QStringLiteral("system");
    case ThemePreset::PublicationLight:
        return QStringLiteral("publication");
    case ThemePreset::DarkOscilloscope:
        return QStringLiteral("oscilloscope");
    }
    return QStringLiteral("system");
}

ThemePreset stringToThemePreset(const QString &s) {
    const QString l = s.trimmed().toLower();
    if (l == QStringLiteral("publication")) {
        return ThemePreset::PublicationLight;
    }
    if (l == QStringLiteral("oscilloscope")) {
        return ThemePreset::DarkOscilloscope;
    }
    return ThemePreset::SystemTheme;
}

QJsonObject axisToJson(const AxisConfig &a) {
    QJsonObject o;
    o.insert(QStringLiteral("label"), a.label);
    o.insert(QStringLiteral("unit"), a.unit);
    o.insert(QStringLiteral("logScale"), a.logScale);
    o.insert(QStringLiteral("autoRange"), a.autoRange);
    o.insert(QStringLiteral("minVal"), a.minVal);
    o.insert(QStringLiteral("maxVal"), a.maxVal);
    o.insert(QStringLiteral("showMajorGrid"), a.showMajorGrid);
    o.insert(QStringLiteral("showMinorGrid"), a.showMinorGrid);
    return o;
}

AxisConfig axisFromJson(const QJsonObject &o) {
    AxisConfig a;
    a.label = o.value(QStringLiteral("label")).toString();
    a.unit = o.value(QStringLiteral("unit")).toString();
    a.logScale = o.value(QStringLiteral("logScale")).toBool(false);
    a.autoRange = o.value(QStringLiteral("autoRange")).toBool(true);
    a.minVal = o.value(QStringLiteral("minVal")).toDouble(0.0);
    a.maxVal = o.value(QStringLiteral("maxVal")).toDouble(1.0);
    a.showMajorGrid = o.value(QStringLiteral("showMajorGrid")).toBool(true);
    a.showMinorGrid = o.value(QStringLiteral("showMinorGrid")).toBool(true);
    return a;
}

} // namespace

QJsonObject PlotSerializer::toJson(const PlotFigureConfig &config) {
    QJsonObject root;
    root.insert(QStringLiteral("id"), config.id);
    root.insert(QStringLiteral("title"), config.title);
    root.insert(QStringLiteral("sourcePlotName"), config.sourcePlotName);
    root.insert(QStringLiteral("plotType"), plotTypeToString(config.plotType));
    root.insert(QStringLiteral("xExpression"), config.xExpression);
    root.insert(QStringLiteral("xAxis"), axisToJson(config.xAxis));
    root.insert(QStringLiteral("themePreset"), themePresetToString(config.themePreset));
    root.insert(QStringLiteral("isBodeCoupled"), config.isBodeCoupled);
    root.insert(QStringLiteral("smithZ0"), config.smithZ0);
    root.insert(QStringLiteral("smithInputIsImpedance"), config.smithInputIsImpedance);

    QJsonArray panesArr;
    for (int p = 0; p < config.panes.size(); ++p) {
        const auto &pane = config.panes.at(p);
        QJsonObject po;
        po.insert(QStringLiteral("title"), pane.title);
        const QString effSrc = config.effectiveSourcePlotName(p);
        if (!effSrc.isEmpty()) {
            po.insert(QStringLiteral("sourcePlotName"), effSrc);
        }
        const QString effXExpr = config.effectiveXExpression(p);
        if (!effXExpr.isEmpty()) {
            po.insert(QStringLiteral("xExpression"), effXExpr);
        }
        po.insert(QStringLiteral("xAxis"), axisToJson(config.effectiveXAxis(p)));
        po.insert(QStringLiteral("yAxis"), axisToJson(pane.yAxis));
        po.insert(QStringLiteral("showLegend"), pane.showLegend);

        QJsonArray trArr;
        for (const auto &tr : pane.traces) {
            QJsonObject to;
            to.insert(QStringLiteral("id"), tr.id);
            to.insert(QStringLiteral("expression"), tr.expression);
            to.insert(QStringLiteral("label"), tr.label);
            to.insert(QStringLiteral("color"), tr.color.name(QColor::HexArgb));
            to.insert(QStringLiteral("lineWidth"), tr.lineWidth);
            to.insert(QStringLiteral("lineStyle"), static_cast<int>(tr.lineStyle));
            to.insert(QStringLiteral("markerStyle"), static_cast<int>(tr.markerStyle));
            to.insert(QStringLiteral("visible"), tr.visible);
            trArr.append(to);
        }
        po.insert(QStringLiteral("traces"), trArr);
        panesArr.append(po);
    }
    root.insert(QStringLiteral("panes"), panesArr);

    if (!config.markers.isEmpty()) {
        QJsonArray markersArr;
        for (const auto &m : config.markers) {
            QJsonObject mo;
            mo.insert(QStringLiteral("id"), m.id);
            mo.insert(QStringLiteral("paneIndex"), m.paneIndex);
            mo.insert(QStringLiteral("traceIndex"), m.traceIndex);
            mo.insert(QStringLiteral("xValue"), m.xValue);
            mo.insert(QStringLiteral("offsetX"), m.labelOffset.x());
            mo.insert(QStringLiteral("offsetY"), m.labelOffset.y());
            if (!m.customLabel.isEmpty()) {
                mo.insert(QStringLiteral("customLabel"), m.customLabel);
            }
            markersArr.append(mo);
        }
        root.insert(QStringLiteral("markers"), markersArr);
    }

    return root;
}

std::optional<PlotFigureConfig> PlotSerializer::fromJson(const QJsonObject &obj) {
    if (obj.isEmpty()) {
        return std::nullopt;
    }

    PlotFigureConfig cfg;
    cfg.id = obj.value(QStringLiteral("id")).toString();
    if (cfg.id.isEmpty()) {
        cfg.id = PlotFigureConfig::generateId(QStringLiteral("fig"));
    }
    cfg.title = obj.value(QStringLiteral("title")).toString(QStringLiteral("Plot"));
    cfg.sourcePlotName = obj.value(QStringLiteral("sourcePlotName")).toString();
    cfg.plotType = stringToPlotType(obj.value(QStringLiteral("plotType")).toString());
    cfg.xExpression = obj.value(QStringLiteral("xExpression")).toString();
    cfg.xAxis = axisFromJson(obj.value(QStringLiteral("xAxis")).toObject());
    cfg.themePreset = stringToThemePreset(obj.value(QStringLiteral("themePreset")).toString());
    cfg.isBodeCoupled = obj.value(QStringLiteral("isBodeCoupled")).toBool(false);
    const double rawZ0 = obj.value(QStringLiteral("smithZ0")).toDouble(50.0);
    cfg.smithZ0 = (std::isfinite(rawZ0) && rawZ0 > 0.0) ? rawZ0 : 50.0;
    cfg.smithInputIsImpedance = obj.value(QStringLiteral("smithInputIsImpedance")).toBool(false);

    for (const QJsonValue &pv : obj.value(QStringLiteral("panes")).toArray()) {
        const QJsonObject po = pv.toObject();
        PlotPaneConfig pane;
        pane.title = po.value(QStringLiteral("title")).toString();
        pane.sourcePlotName = po.contains(QStringLiteral("sourcePlotName"))
                                  ? po.value(QStringLiteral("sourcePlotName")).toString()
                                  : cfg.sourcePlotName;
        pane.xExpression = po.contains(QStringLiteral("xExpression"))
                               ? po.value(QStringLiteral("xExpression")).toString()
                               : cfg.xExpression;
        pane.xAxis = po.contains(QStringLiteral("xAxis"))
                         ? axisFromJson(po.value(QStringLiteral("xAxis")).toObject())
                         : cfg.xAxis;
        pane.hasCustomXAxis = true;
        pane.yAxis = axisFromJson(po.value(QStringLiteral("yAxis")).toObject());
        pane.showLegend = po.value(QStringLiteral("showLegend")).toBool(true);

        for (const QJsonValue &tv : po.value(QStringLiteral("traces")).toArray()) {
            const QJsonObject to = tv.toObject();
            TraceConfig tr;
            tr.id = to.value(QStringLiteral("id")).toString();
            if (tr.id.isEmpty()) {
                tr.id = PlotFigureConfig::generateId(QStringLiteral("tr"));
            }
            tr.expression = to.value(QStringLiteral("expression")).toString();
            tr.label = to.value(QStringLiteral("label")).toString();
            tr.color = QColor(to.value(QStringLiteral("color")).toString(QStringLiteral("#005AB5")));
            tr.lineWidth = std::clamp(to.value(QStringLiteral("lineWidth")).toDouble(2.0), 0.2, 12.0);
            const int rawLineStyle = to.value(QStringLiteral("lineStyle")).toInt(0);
            tr.lineStyle = static_cast<LineStyle>(std::clamp(rawLineStyle, 0, 3));
            const int rawMarkerStyle = to.value(QStringLiteral("markerStyle")).toInt(0);
            tr.markerStyle = static_cast<MarkerStyle>(std::clamp(rawMarkerStyle, 0, 4));
            tr.visible = to.value(QStringLiteral("visible")).toBool(true);
            pane.traces.push_back(std::move(tr));
        }
        cfg.panes.push_back(std::move(pane));
    }

    for (const QJsonValue &mv : obj.value(QStringLiteral("markers")).toArray()) {
        const QJsonObject mo = mv.toObject();
        PlotMarker m;
        m.id = mo.value(QStringLiteral("id")).toString();
        if (m.id.isEmpty()) {
            m.id = PlotFigureConfig::generateId(QStringLiteral("mk"));
        }
        m.paneIndex = std::max(0, mo.value(QStringLiteral("paneIndex")).toInt(0));
        m.traceIndex = std::max(0, mo.value(QStringLiteral("traceIndex")).toInt(0));
        m.xValue = mo.value(QStringLiteral("xValue")).toDouble(0.0);
        m.labelOffset = QPointF(mo.value(QStringLiteral("offsetX")).toDouble(28.0),
                                mo.value(QStringLiteral("offsetY")).toDouble(-34.0));
        m.customLabel = mo.value(QStringLiteral("customLabel")).toString();
        if (std::isfinite(m.xValue)) {
            cfg.markers.push_back(std::move(m));
        }
    }

    return cfg;
}

} // namespace qucsse::plotting
