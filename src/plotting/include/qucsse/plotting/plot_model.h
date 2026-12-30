#pragma once

#include "qucsse/plotting/expression_engine.h"

#include <QColor>
#include <QList>
#include <QPalette>
#include <QPointF>
#include <QString>

namespace qucsse::plotting {

enum class LineStyle {
    Solid,
    Dash,
    Dot,
    DashDot,
};

enum class MarkerStyle {
    None,
    Circle,
    Square,
    Diamond,
    Cross,
};

enum class ThemePreset {
    SystemTheme,
    PublicationLight,
    DarkOscilloscope,
};

enum class PlotType {
    Cartesian,
    Polar,
    Smith,
    Fft,
};

struct PlotPaletteColors {
    QColor background;
    QColor plotBackground;
    QColor border;
    QColor text;
    QColor majorGrid;
    QColor minorGrid;
    QColor legendBg;
    QColor cursor1;
    QColor cursor2;
    QList<QColor> traceCycle;
};

struct TraceConfig {
    QString id;
    QString expression;
    QString label;
    QColor color;
    double lineWidth = 2.0;
    LineStyle lineStyle = LineStyle::Solid;
    MarkerStyle markerStyle = MarkerStyle::None;
    bool visible = true;

    QString displayLabel() const { return label.isEmpty() ? expression : label; }
};

struct AxisConfig {
    QString label;
    QString unit;
    bool logScale = false;
    bool autoRange = true;
    double minVal = 0.0;
    double maxVal = 1.0;
    bool showMajorGrid = true;
    bool showMinorGrid = true;
};

struct PlotPaneConfig {
    QString title;
    QString sourcePlotName; // Empty = inherit PlotFigureConfig::sourcePlotName
    QString xExpression;    // Empty = default sweep variable for this pane's source
    AxisConfig xAxis;
    bool hasCustomXAxis = false;
    AxisConfig yAxis;
    QList<TraceConfig> traces;
    bool showLegend = true;
};

struct PlotMarker {
    QString id;
    int paneIndex = 0;
    int traceIndex = 0;
    double xValue = 0.0;
    QPointF labelOffset{28.0, -34.0};
    QString customLabel;
};

struct PlotFigureConfig {
    QString id;
    QString title;
    QString sourcePlotName;
    PlotType plotType = PlotType::Cartesian;
    QString xExpression; // Empty = default sweep variable (time/frequency/etc.)
    AxisConfig xAxis;
    QList<PlotPaneConfig> panes;
    QList<PlotMarker> markers;
    ThemePreset themePreset = ThemePreset::SystemTheme;
    bool isBodeCoupled = false;
    double smithZ0 = 50.0;
    bool smithInputIsImpedance = false;

    const AxisConfig &effectiveXAxis(int paneIndex) const {
        if (paneIndex >= 0 && paneIndex < panes.size() && panes.at(paneIndex).hasCustomXAxis) {
            return panes.at(paneIndex).xAxis;
        }
        return xAxis;
    }
    AxisConfig &mutableXAxis(int paneIndex) {
        if (paneIndex >= 0 && paneIndex < panes.size()) {
            auto &pane = panes[paneIndex];
            if (!pane.hasCustomXAxis) {
                pane.xAxis = xAxis;
                pane.hasCustomXAxis = true;
            }
            return pane.xAxis;
        }
        return xAxis;
    }
    QString effectiveSourcePlotName(int paneIndex) const {
        if (paneIndex >= 0 && paneIndex < panes.size() &&
            !panes.at(paneIndex).sourcePlotName.isEmpty()) {
            return panes.at(paneIndex).sourcePlotName;
        }
        return sourcePlotName;
    }
    QString effectiveXExpression(int paneIndex) const {
        if (paneIndex >= 0 && paneIndex < panes.size() &&
            (panes.at(paneIndex).hasCustomXAxis || !panes.at(paneIndex).xExpression.isEmpty())) {
            return panes.at(paneIndex).xExpression;
        }
        return xExpression;
    }

    static QString generateId(const QString &prefix = QStringLiteral("plot"));
    static PlotPaletteColors resolveColors(ThemePreset preset, const QPalette &systemPalette);
    static QColor defaultTraceColor(int index, ThemePreset preset, const QPalette &systemPalette);
    static PlotFigureConfig createEmptyFigure(PlotType type,
                                              const QString &sourcePlotName,
                                              const QPalette &systemPalette,
                                              const simulation::SimulationPlot *sourcePlot = nullptr);
    static PlotFigureConfig createDefaultForPlot(const simulation::SimulationPlot &plot,
                                                 const QPalette &systemPalette,
                                                 const QStringList &initialExpressions = {});
    static PlotFigureConfig createBodeFigure(const simulation::SimulationPlot &plot,
                                             const QString &baseExpression,
                                             const QPalette &systemPalette);
    static PlotFigureConfig createPolarFigure(const simulation::SimulationPlot &plot,
                                              const QString &expression,
                                              const QPalette &systemPalette);
    static PlotFigureConfig createSmithFigure(const simulation::SimulationPlot &plot,
                                              const QString &expression,
                                              const QPalette &systemPalette,
                                              double z0 = 50.0);
    static PlotFigureConfig createFftFigure(const simulation::SimulationPlot &plot,
                                            const QString &expression,
                                            const QPalette &systemPalette);
};

struct EvaluatedPane {
    QList<EvaluatedTrace> traces;
};

struct EvaluatedFigure {
    QList<EvaluatedPane> panes;

    static EvaluatedFigure evaluate(
        const PlotFigureConfig &config,
        const simulation::SimulationPlot *plot,
        const simulation::SimulationDataset *dataset = nullptr,
        const QMap<QString, EvaluatedTrace> *extraVars = nullptr);
};

} // namespace qucsse::plotting
