#pragma once

#include "qucsse/plotting/plot_renderer.h"

#include <QFont>
#include <QPainter>
#include <QRectF>

#include <algorithm>
#include <cmath>

namespace qucsse::plotting::detail {

inline double safeLog10(double v) {
    return std::log10(std::max(v, 1e-30));
}

inline Qt::PenStyle toQtPenStyle(LineStyle style) {
    switch (style) {
    case LineStyle::Solid:
        return Qt::SolidLine;
    case LineStyle::Dash:
        return Qt::DashLine;
    case LineStyle::Dot:
        return Qt::DotLine;
    case LineStyle::DashDot:
        return Qt::DashDotLine;
    }
    return Qt::SolidLine;
}

void drawLegendBox(QPainter *painter,
                   const QRectF &containerRect,
                   const PlotPaneConfig &paneCfg,
                   const PlotPaletteColors &colors,
                   const QFont &tickFont,
                   qreal inset = 8.0);

RenderedMarkerHit drawMarkerCallout(QPainter *painter,
                                    const QRectF &boundsRect,
                                    const QPointF &anchorPos,
                                    const QPointF &labelOffset,
                                    const QStringList &lines,
                                    const QColor &traceColor,
                                    const PlotPaletteColors &colors,
                                    const QFont &tickFont,
                                    const QString &markerId,
                                    int markerIndex,
                                    bool selected);

PlotRenderLayout renderPolarOrSmith(QPainter *painter,
                                    const QRectF &targetRect,
                                    const PlotFigureConfig &config,
                                    const EvaluatedFigure &evaluated,
                                    const PlotPaletteColors &colors,
                                    const CursorOverlayState &cursors);

} // namespace qucsse::plotting::detail
