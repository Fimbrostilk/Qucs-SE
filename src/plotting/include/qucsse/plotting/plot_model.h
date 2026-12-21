#pragma once

#include "qucsse/plotting/expression_engine.h"

#include <QColor>
#include <QList>
#include <QPalette>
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
    AxisConfig yAxis;
    QList<TraceConfig> traces;
    bool showLegend = true;
};

struct PlotFigureConfig {
    QString id;
    QString title;
    QString sourcePlotName;
    QString xExpression; // Empty = default sweep variable (time/frequency/etc.)
    AxisConfig xAxis;
    QList<PlotPaneConfig> panes;
    ThemePreset themePreset = ThemePreset::SystemTheme;
    bool isBodeCoupled = false;

    static QString generateId(const QString &prefix = QStringLiteral("plot"));
    static PlotPaletteColors resolveColors(ThemePreset preset, const QPalette &systemPalette);
    static QColor defaultTraceColor(int index, ThemePreset preset, const QPalette &systemPalette);
    static PlotFigureConfig createDefaultForPlot(const simulation::SimulationPlot &plot,
                                                 const QPalette &systemPalette,
                                                 const QStringList &initialExpressions = {});
    static PlotFigureConfig createBodeFigure(const simulation::SimulationPlot &plot,
                                             const QString &baseExpression,
                                             const QPalette &systemPalette);
};

struct EvaluatedPane {
    QList<EvaluatedTrace> traces;
};

struct EvaluatedFigure {
    QList<EvaluatedPane> panes;

    static EvaluatedFigure evaluate(const PlotFigureConfig &config,
                                    const simulation::SimulationPlot *plot);
};

} // namespace qucsse::plotting
