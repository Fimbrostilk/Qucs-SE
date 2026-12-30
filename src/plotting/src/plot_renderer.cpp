#include "qucsse/plotting/plot_renderer.h"

#include "plot_renderer_internal.h"
#include "qucsse/plotting/si_formatter.h"
#include "qucsse/plotting/trace_measurements.h"

#include <QFont>
#include <QFontMetricsF>
#include <QObject>
#include <QPainter>
#include <QPainterPath>
#include <QPen>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace qucsse::plotting {

namespace {

using detail::safeLog10;
using detail::toQtPenStyle;

QList<double> computeLinearTicks(double minVal, double maxVal, int targetCount) {
    QList<double> ticks;
    const double span = maxVal - minVal;
    if (!std::isfinite(span) || span <= 1e-30) {
        ticks << minVal;
        return ticks;
    }

    const double rawStep = span / std::max(2, targetCount);
    const double exp10 = std::pow(10.0, std::floor(std::log10(rawStep)));
    const double frac = rawStep / exp10;
    double niceFrac = 1.0;
    if (frac <= 1.5) {
        niceFrac = 1.0;
    } else if (frac <= 3.0) {
        niceFrac = 2.0;
    } else if (frac <= 7.0) {
        niceFrac = 5.0;
    } else {
        niceFrac = 10.0;
    }
    const double step = niceFrac * exp10;

    const double start = std::ceil(minVal / step - 1e-9) * step;
    for (double v = start; v <= maxVal + step * 1e-6; v += step) {
        ticks.push_back(std::abs(v) < step * 1e-9 ? 0.0 : v);
        if (ticks.size() > 64) {
            break;
        }
    }
    return ticks;
}

void computeLogTicks(double minVal,
                     double maxVal,
                     QList<double> &majorTicks,
                     QList<double> &minorTicks) {
    const double logMin = safeLog10(minVal);
    const double logMax = safeLog10(maxVal);
    const int dStart = static_cast<int>(std::floor(logMin));
    const int dEnd = static_cast<int>(std::ceil(logMax));

    for (int d = dStart; d <= dEnd && (dEnd - dStart) <= 30; ++d) {
        const double decade = std::pow(10.0, static_cast<double>(d));
        if (decade >= minVal * 0.9999 && decade <= maxVal * 1.0001) {
            majorTicks.push_back(decade);
        }
        for (int m = 2; m <= 9; ++m) {
            const double mv = m * decade;
            if (mv > minVal && mv < maxVal) {
                minorTicks.push_back(mv);
            }
        }
    }
}

void drawMarker(QPainter *painter, MarkerStyle style, const QPointF &pt, qreal r) {
    switch (style) {
    case MarkerStyle::None:
        return;
    case MarkerStyle::Circle:
        painter->drawEllipse(pt, r, r);
        return;
    case MarkerStyle::Square:
        painter->drawRect(QRectF(pt.x() - r, pt.y() - r, 2.0 * r, 2.0 * r));
        return;
    case MarkerStyle::Diamond: {
        QPolygonF poly;
        poly << QPointF(pt.x(), pt.y() - r) << QPointF(pt.x() + r, pt.y())
             << QPointF(pt.x(), pt.y() + r) << QPointF(pt.x() - r, pt.y());
        painter->drawPolygon(poly);
        return;
    }
    case MarkerStyle::Cross:
        painter->drawLine(QPointF(pt.x() - r, pt.y() - r), QPointF(pt.x() + r, pt.y() + r));
        painter->drawLine(QPointF(pt.x() - r, pt.y() + r), QPointF(pt.x() + r, pt.y() - r));
        return;
    }
}

bool isMonotonicX(const QVector<double> &xs) {
    if (xs.size() < 2) {
        return true;
    }
    const bool ascending = (xs.last() >= xs.first());
    for (qsizetype i = 1; i < xs.size(); ++i) {
        if (ascending ? (xs.at(i) < xs.at(i - 1)) : (xs.at(i) > xs.at(i - 1))) {
            return false;
        }
    }
    return true;
}

void resolveRanges(const PlotFigureConfig &config,
                   const EvaluatedFigure &evaluated,
                   PlotRenderLayout &layout) {
    const int paneCount = static_cast<int>(config.panes.size());
    layout.xRanges.resize(paneCount);
    layout.xLogs.resize(paneCount);
    layout.yRanges.resize(paneCount);
    layout.yLogs.resize(paneCount);

    for (int p = 0; p < paneCount; ++p) {
        const auto &pCfg = config.panes.at(p);
        const auto &xAx = config.effectiveXAxis(p);
        const bool xLog = xAx.logScale;
        layout.xLogs[p] = xLog;

        double xMin = std::numeric_limits<double>::max();
        double xMax = std::numeric_limits<double>::lowest();

        if (xAx.autoRange) {
            if (p < evaluated.panes.size()) {
                const auto &pEval = evaluated.panes.at(p);
                for (int t = 0; t < pCfg.traces.size() && t < pEval.traces.size(); ++t) {
                    if (!pCfg.traces.at(t).visible || !pEval.traces.at(t).valid) {
                        continue;
                    }
                    for (double x : pEval.traces.at(t).x) {
                        if (!std::isfinite(x) || (xLog && x <= 0.0)) {
                            continue;
                        }
                        xMin = std::min(xMin, x);
                        xMax = std::max(xMax, x);
                    }
                }
            }
            if (xMin > xMax) {
                xMin = xLog ? 1.0 : 0.0;
                xMax = xLog ? 1e6 : 1.0;
            } else if (std::abs(xMax - xMin) < 1e-30) {
                if (xLog) {
                    xMin = std::max(1e-12, xMin * 0.5);
                    xMax = xMax * 2.0;
                } else {
                    xMin -= 0.5;
                    xMax += 0.5;
                }
            }
        } else {
            xMin = xAx.minVal;
            xMax = xAx.maxVal;
            if (xLog) {
                xMin = std::max(1e-18, xMin);
                xMax = std::max(xMin * 10.0, xMax);
            } else if (xMax <= xMin) {
                xMax = xMin + 1.0;
            }
        }

        layout.xRanges[p] = {xMin, xMax};

        const bool yLog = pCfg.yAxis.logScale;
        layout.yLogs[p] = yLog;

        double yMin = std::numeric_limits<double>::max();
        double yMax = std::numeric_limits<double>::lowest();

        if (pCfg.yAxis.autoRange && p < evaluated.panes.size()) {
            const auto &pEval = evaluated.panes.at(p);
            for (int t = 0; t < pCfg.traces.size() && t < pEval.traces.size(); ++t) {
                if (!pCfg.traces.at(t).visible || !pEval.traces.at(t).valid) {
                    continue;
                }
                const auto &tr = pEval.traces.at(t);
                for (qsizetype i = 0; i < tr.x.size(); ++i) {
                    const double x = tr.x.at(i);
                    const double y = tr.y.at(i);
                    if (!std::isfinite(x) || !std::isfinite(y) || x < xMin || x > xMax ||
                        (yLog && y <= 0.0)) {
                        continue;
                    }
                    yMin = std::min(yMin, y);
                    yMax = std::max(yMax, y);
                }
            }
            if (yMin > yMax) {
                yMin = yLog ? 1e-3 : -1.0;
                yMax = yLog ? 1e3 : 1.0;
            } else if (std::abs(yMax - yMin) < 1e-12) {
                if (yLog) {
                    yMin = std::max(1e-18, yMin * 0.5);
                    yMax = yMax * 2.0;
                } else {
                    const double pad = std::max(0.5, std::abs(yMin) * 0.1);
                    yMin -= pad;
                    yMax += pad;
                }
            } else if (!yLog) {
                const double pad = (yMax - yMin) * 0.07;
                yMin -= pad;
                yMax += pad;
            }
        } else {
            yMin = pCfg.yAxis.minVal;
            yMax = pCfg.yAxis.maxVal;
            if (yLog) {
                yMin = std::max(1e-18, yMin);
                yMax = std::max(yMin * 10.0, yMax);
            } else if (yMax <= yMin) {
                yMax = yMin + 1.0;
            }
        }
        layout.yRanges[p] = {yMin, yMax};
    }

    if (paneCount > 0) {
        layout.xMin = layout.xRanges.first().first;
        layout.xMax = layout.xRanges.first().second;
        layout.xLog = layout.xLogs.first();
    }
}

void drawPaneGrid(QPainter *painter,
                  const QRectF &pr,
                  int paneIdx,
                  const PlotFigureConfig &config,
                  const PlotRenderLayout &layout,
                  const PlotPaletteColors &colors,
                  const QList<double> &xMajorTicks,
                  const QList<double> &xMinorTicks,
                  const QList<double> &yMajorTicks,
                  const QList<double> &yMinorTicks) {
    const auto &paneCfg = config.panes.at(paneIdx);
    const auto &xAx = config.effectiveXAxis(paneIdx);
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, false);
    painter->setClipRect(pr);

    if (xAx.showMinorGrid && !xMinorTicks.isEmpty()) {
        painter->setPen(QPen(colors.minorGrid, 1.0));
        for (double xv : xMinorTicks) {
            const qreal sx = layout.dataToScreenX(xv, pr, paneIdx);
            painter->drawLine(QPointF(sx, pr.top()), QPointF(sx, pr.bottom()));
        }
    }
    if (paneCfg.yAxis.showMinorGrid && !yMinorTicks.isEmpty()) {
        painter->setPen(QPen(colors.minorGrid, 1.0));
        for (double yv : yMinorTicks) {
            const qreal sy = layout.dataToScreenY(yv, paneIdx);
            painter->drawLine(QPointF(pr.left(), sy), QPointF(pr.right(), sy));
        }
    }

    if (xAx.showMajorGrid) {
        painter->setPen(QPen(colors.majorGrid, 1.0, Qt::DotLine));
        for (double xv : xMajorTicks) {
            const qreal sx = layout.dataToScreenX(xv, pr, paneIdx);
            painter->drawLine(QPointF(sx, pr.top()), QPointF(sx, pr.bottom()));
        }
    }
    if (paneCfg.yAxis.showMajorGrid) {
        painter->setPen(QPen(colors.majorGrid, 1.0, Qt::DotLine));
        for (double yv : yMajorTicks) {
            const qreal sy = layout.dataToScreenY(yv, paneIdx);
            painter->drawLine(QPointF(pr.left(), sy), QPointF(pr.right(), sy));
        }
    }
    painter->restore();
}

void drawTraceMarkers(QPainter *painter,
                      const QRectF &pr,
                      int paneIdx,
                      const TraceConfig &trCfg,
                      const EvaluatedTrace &trEval,
                      const PlotRenderLayout &layout,
                      int pixelCols) {
    if (trCfg.markerStyle == MarkerStyle::None || trEval.x.isEmpty()) {
        return;
    }
    const bool xLog = layout.xLogForPane(paneIdx);
    const qsizetype step =
        std::max<qsizetype>(1, trEval.x.size() / std::max(1, pixelCols / 12));
    painter->setBrush(trCfg.color);
    for (qsizetype i = 0; i < trEval.x.size(); i += step) {
        const double xv = trEval.x.at(i);
        const double yv = trEval.y.at(i);
        if (!std::isfinite(xv) || !std::isfinite(yv) || (xLog && xv <= 0.0) ||
            (layout.yLogs.at(paneIdx) && yv <= 0.0)) {
            continue;
        }
        drawMarker(painter, trCfg.markerStyle,
                   QPointF(layout.dataToScreenX(xv, pr, paneIdx), layout.dataToScreenY(yv, paneIdx)),
                   3.2);
    }
}

void drawPaneTraces(QPainter *painter,
                    const QRectF &pr,
                    int paneIdx,
                    const PlotPaneConfig &paneCfg,
                    const EvaluatedFigure &evaluated,
                    const PlotRenderLayout &layout) {
    if (paneIdx >= evaluated.panes.size()) {
        return;
    }
    const auto &evalPane = evaluated.panes.at(paneIdx);
    const int pixelCols = std::max(1, static_cast<int>(std::ceil(pr.width())));
    const bool xLog = layout.xLogForPane(paneIdx);
    const double xMin = layout.xMinForPane(paneIdx);
    const double xMax = layout.xMaxForPane(paneIdx);

    for (int t = 0; t < paneCfg.traces.size() && t < evalPane.traces.size(); ++t) {
        const auto &trCfg = paneCfg.traces.at(t);
        const auto &trEval = evalPane.traces.at(t);
        if (!trCfg.visible || !trEval.valid || trEval.x.isEmpty()) {
            continue;
        }

        const QPen pen(trCfg.color, trCfg.lineWidth, toQtPenStyle(trCfg.lineStyle), Qt::RoundCap,
                       Qt::RoundJoin);
        painter->setPen(pen);
        painter->setBrush(Qt::NoBrush);

        // Only use column min-max decimation when X is monotonic (preserves XY/Lissajous curves)
        const bool decimate = (trEval.x.size() > pixelCols * 3) && isMonotonicX(trEval.x);
        QPainterPath path;
        bool penDown = false;

        if (!decimate) {
            for (qsizetype i = 0; i < trEval.x.size(); ++i) {
                const double xv = trEval.x.at(i);
                const double yv = trEval.y.at(i);
                if (!std::isfinite(xv) || !std::isfinite(yv) || (xLog && xv <= 0.0) ||
                    (layout.yLogs.at(paneIdx) && yv <= 0.0)) {
                    penDown = false;
                    continue;
                }
                const QPointF pt(layout.dataToScreenX(xv, pr, paneIdx),
                                 layout.dataToScreenY(yv, paneIdx));
                if (!penDown) {
                    path.moveTo(pt);
                    penDown = true;
                } else {
                    path.lineTo(pt);
                }
            }
            painter->drawPath(path);
        } else {
            // Min-max per-pixel column envelope with edge extension so segments reach plot border
            struct Bucket {
                bool used = false;
                double minSy = 0.0;
                double maxSy = 0.0;
            };
            std::vector<Bucket> buckets(static_cast<size_t>(pixelCols));

            bool hasLeftEdge = false;
            QPointF leftEdgePt;
            bool hasRightEdge = false;
            QPointF rightEdgePt;

            for (qsizetype i = 0; i < trEval.x.size(); ++i) {
                const double xv = trEval.x.at(i);
                const double yv = trEval.y.at(i);
                if (!std::isfinite(xv) || !std::isfinite(yv) || (xLog && xv <= 0.0) ||
                    (layout.yLogs.at(paneIdx) && yv <= 0.0)) {
                    continue;
                }
                const qreal sx = layout.dataToScreenX(xv, pr, paneIdx);
                const qreal sy = layout.dataToScreenY(yv, paneIdx);
                if (xv < xMin) {
                    hasLeftEdge = true;
                    leftEdgePt = QPointF(sx, sy);
                    continue;
                }
                if (xv > xMax) {
                    if (!hasRightEdge) {
                        hasRightEdge = true;
                        rightEdgePt = QPointF(sx, sy);
                    }
                    continue;
                }
                const int col = std::clamp(static_cast<int>(sx - pr.left()), 0, pixelCols - 1);
                auto &b = buckets[static_cast<size_t>(col)];
                if (!b.used) {
                    b.used = true;
                    b.minSy = sy;
                    b.maxSy = sy;
                } else {
                    b.minSy = std::min(b.minSy, sy);
                    b.maxSy = std::max(b.maxSy, sy);
                }
            }

            if (hasLeftEdge) {
                path.moveTo(leftEdgePt);
                penDown = true;
            }
            for (int col = 0; col < pixelCols; ++col) {
                const auto &b = buckets[static_cast<size_t>(col)];
                if (!b.used) {
                    continue;
                }
                const qreal sx = pr.left() + col;
                if (!penDown) {
                    path.moveTo(sx, b.minSy);
                    if (b.maxSy != b.minSy) {
                        path.lineTo(sx, b.maxSy);
                    }
                    penDown = true;
                } else {
                    path.lineTo(sx, b.minSy);
                    if (b.maxSy != b.minSy) {
                        path.lineTo(sx, b.maxSy);
                    }
                }
            }
            if (hasRightEdge && penDown) {
                path.lineTo(rightEdgePt);
            }
            painter->drawPath(path);
        }

        drawTraceMarkers(painter, pr, paneIdx, trCfg, trEval, layout, pixelCols);
    }
}

void drawPaneCursors(QPainter *painter,
                     const QRectF &pr,
                     int paneIdx,
                     const PlotFigureConfig &config,
                     const EvaluatedFigure &evaluated,
                     const PlotRenderLayout &layout,
                     const PlotPaletteColors &colors,
                     const CursorOverlayState &cursors,
                     const QFont &tickFont) {
    if (!cursors.enabled) {
        return;
    }
    const int activeP = std::clamp(cursors.activePaneIndex, 0,
                                   std::max(0, static_cast<int>(config.panes.size()) - 1));
    if (paneIdx != activeP) {
        // Only mirror cursors across panes that share the same X domain & scale
        const bool sameScale = (layout.xLogForPane(paneIdx) == layout.xLogForPane(activeP));
        const bool sameSource =
            (config.effectiveSourcePlotName(paneIdx).compare(
                 config.effectiveSourcePlotName(activeP), Qt::CaseInsensitive) == 0);
        const bool sameXExpr =
            (config.effectiveXExpression(paneIdx) == config.effectiveXExpression(activeP));
        if (!sameScale || !sameSource || !sameXExpr) {
            return;
        }
    }

    auto drawCursor = [&](double xVal, const QColor &col, Qt::PenStyle ps, const QString &tag) {
        const qreal sx = layout.dataToScreenX(xVal, pr, paneIdx);
        if (sx < pr.left() - 1.0 || sx > pr.right() + 1.0) {
            return;
        }
        painter->setPen(QPen(col, 1.4, ps));
        painter->drawLine(QPointF(sx, pr.top()), QPointF(sx, pr.bottom()));

        if (paneIdx == activeP) {
            painter->setFont(tickFont);
            painter->setBrush(col);
            const QRectF tagRect(sx + 3.0, pr.top() + 3.0, 22.0, 15.0);
            painter->drawRoundedRect(tagRect, 2.0, 2.0);
            painter->setPen(colors.plotBackground);
            painter->drawText(tagRect, Qt::AlignCenter, tag);
        }

        if (paneIdx == activeP && paneIdx < evaluated.panes.size() &&
            cursors.activeTraceIndex >= 0 &&
            cursors.activeTraceIndex < evaluated.panes.at(paneIdx).traces.size()) {
            double yAt = 0.0;
            if (TraceMeasurements::sampleAtX(
                    evaluated.panes.at(paneIdx).traces.at(cursors.activeTraceIndex), xVal, yAt)) {
                const qreal sy = layout.dataToScreenY(yAt, paneIdx);
                painter->setPen(QPen(col, 1.8));
                painter->setBrush(colors.plotBackground);
                painter->drawEllipse(QPointF(sx, sy), 4.2, 4.2);
            }
        }
    };

    drawCursor(cursors.x1, colors.cursor1, Qt::SolidLine, QStringLiteral("C1"));
    drawCursor(cursors.x2, colors.cursor2, Qt::DashLine, QStringLiteral("C2"));
}

void drawPaneAxesAndLabels(QPainter *painter,
                           const QRectF &targetRect,
                           const QRectF &pr,
                           int paneIdx,
                           int paneCount,
                           qreal leftMargin,
                           const PlotFigureConfig &config,
                           const PlotRenderLayout &layout,
                           const PlotPaletteColors &colors,
                           const QList<double> &xMajorTicks,
                           const QList<double> &yMajorTicks,
                           const QFont &tickFont,
                           const QFont &labelFont) {
    const auto &paneCfg = config.panes.at(paneIdx);

    // Pane border
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, false);
    painter->setPen(QPen(colors.border, 1.0));
    painter->setBrush(Qt::NoBrush);
    painter->drawRect(pr);
    painter->restore();

    // Pane title
    if (!paneCfg.title.isEmpty()) {
        painter->setFont(labelFont);
        painter->setPen(colors.text);
        painter->drawText(QRectF(pr.left(), pr.top() - 20.0, pr.width(), 18.0), Qt::AlignCenter,
                          paneCfg.title);
    }

    // Y axis tick labels
    painter->setFont(tickFont);
    painter->setPen(colors.text);
    for (double yv : yMajorTicks) {
        const qreal sy = layout.dataToScreenY(yv, paneIdx);
        if (sy < pr.top() - 4.0 || sy > pr.bottom() + 4.0) {
            continue;
        }
        const QString txt = SiFormatter::formatTick(yv, layout.yLogs.at(paneIdx));
        painter->drawText(QRectF(targetRect.left() + 18.0, sy - 8.0, leftMargin - 24.0, 16.0),
                          Qt::AlignRight | Qt::AlignVCenter, txt);
    }

    // Y axis label (rotated vertical on far left)
    if (!paneCfg.yAxis.label.isEmpty() || !paneCfg.yAxis.unit.isEmpty()) {
        const QString yTitle =
            paneCfg.yAxis.unit.isEmpty()
                ? paneCfg.yAxis.label
                : (paneCfg.yAxis.label.isEmpty()
                       ? paneCfg.yAxis.unit
                       : QStringLiteral("%1 (%2)").arg(paneCfg.yAxis.label, paneCfg.yAxis.unit));
        painter->save();
        painter->setFont(tickFont);
        painter->setPen(colors.text);
        painter->translate(targetRect.left() + 13.0, pr.center().y());
        painter->rotate(-90.0);
        const qreal yLabelSpan = std::max<qreal>(pr.height(), 160.0);
        painter->drawText(QRectF(-yLabelSpan / 2.0, -9.0, yLabelSpan, 18.0), Qt::AlignCenter,
                          yTitle);
        painter->restore();
    }

    // X axis tick labels & title for every pane independently
    const auto &xAx = config.effectiveXAxis(paneIdx);
    const bool xLog = layout.xLogForPane(paneIdx);
    const double xMin = layout.xMinForPane(paneIdx);
    const double xMax = layout.xMaxForPane(paneIdx);
    double xOffset = 0.0;
    if (!xLog) {
        const double xSpan = xMax - xMin;
        const double xRef = std::max(std::abs(xMin), std::abs(xMax));
        if (xRef > 1e-12 && xSpan > 0.0 && (xSpan / xRef) < 0.02) {
            const double stepPow = std::pow(10.0, std::ceil(std::log10(xSpan)));
            xOffset = std::floor(xMin / stepPow) * stepPow;
        }
    }

    painter->setFont(tickFont);
    painter->setPen(colors.text);
    for (double xv : xMajorTicks) {
        const qreal sx = layout.dataToScreenX(xv, pr, paneIdx);
        if (sx < pr.left() - 2.0 || sx > pr.right() + 2.0) {
            continue;
        }
        const QString txt = SiFormatter::formatTick(xv - xOffset, xLog);
        painter->drawText(QRectF(sx - 34.0, pr.bottom() + 3.0, 68.0, 15.0), Qt::AlignCenter, txt);
    }

    if (!xAx.label.isEmpty() || !xAx.unit.isEmpty() || std::abs(xOffset) > 1e-18) {
        QString xTitle =
            xAx.unit.isEmpty()
                ? xAx.label
                : (xAx.label.isEmpty()
                       ? xAx.unit
                       : QStringLiteral("%1 (%2)").arg(xAx.label, xAx.unit));
        if (std::abs(xOffset) > 1e-18) {
            const QString offStr = SiFormatter::format(xOffset, xAx.unit, 4);
            xTitle += QStringLiteral("  [+%1]").arg(offStr);
        }
        painter->setFont(labelFont);
        painter->drawText(QRectF(pr.left(), pr.bottom() + 18.0, pr.width(), 17.0), Qt::AlignCenter,
                          xTitle);
    }
    Q_UNUSED(paneCount);
}

} // namespace

double PlotRenderLayout::dataToScreenX(double x, const QRectF &paneRect, int paneIndex) const {
    const double minX = xMinForPane(paneIndex);
    const double maxX = xMaxForPane(paneIndex);
    if (xLogForPane(paneIndex)) {
        const double lMin = safeLog10(minX);
        const double lMax = safeLog10(maxX);
        const double span = std::max(1e-12, lMax - lMin);
        return paneRect.left() + ((safeLog10(x) - lMin) / span) * paneRect.width();
    }
    const double span = std::max(1e-30, maxX - minX);
    return paneRect.left() + ((x - minX) / span) * paneRect.width();
}

double PlotRenderLayout::screenToDataX(double sx, const QRectF &paneRect, int paneIndex) const {
    const double minX = xMinForPane(paneIndex);
    const double maxX = xMaxForPane(paneIndex);
    const double t = (sx - paneRect.left()) / std::max(1.0, paneRect.width());
    if (xLogForPane(paneIndex)) {
        const double lMin = safeLog10(minX);
        const double lMax = safeLog10(maxX);
        return std::pow(10.0, lMin + t * (lMax - lMin));
    }
    return minX + t * (maxX - minX);
}

double PlotRenderLayout::dataToScreenY(double y, int paneIndex) const {
    const QRectF &r = paneRects.at(paneIndex);
    const double yMin = yRanges.at(paneIndex).first;
    const double yMax = yRanges.at(paneIndex).second;
    if (yLogs.at(paneIndex)) {
        const double lMin = safeLog10(yMin);
        const double lMax = safeLog10(yMax);
        const double span = std::max(1e-12, lMax - lMin);
        return r.bottom() - ((safeLog10(y) - lMin) / span) * r.height();
    }
    const double span = std::max(1e-30, yMax - yMin);
    return r.bottom() - ((y - yMin) / span) * r.height();
}

double PlotRenderLayout::screenToDataY(double sy, int paneIndex) const {
    const QRectF &r = paneRects.at(paneIndex);
    const double t = (r.bottom() - sy) / std::max(1.0, r.height());
    const double yMin = yRanges.at(paneIndex).first;
    const double yMax = yRanges.at(paneIndex).second;
    if (yLogs.at(paneIndex)) {
        const double lMin = safeLog10(yMin);
        const double lMax = safeLog10(yMax);
        return std::pow(10.0, lMin + t * (lMax - lMin));
    }
    return yMin + t * (yMax - yMin);
}

int PlotRenderLayout::paneAtY(double sy) const {
    for (int i = 0; i < paneRects.size(); ++i) {
        if (sy >= paneRects.at(i).top() - 8.0 && sy <= paneRects.at(i).bottom() + 8.0) {
            return i;
        }
    }
    return -1;
}

PlotRenderLayout PlotRenderer::render(QPainter *painter,
                                      const QRectF &targetRect,
                                      const PlotFigureConfig &config,
                                      const EvaluatedFigure &evaluated,
                                      const QPalette &systemPalette,
                                      const CursorOverlayState &cursors,
                                      const QRectF &zoomSelectionRect) {
    PlotRenderLayout layout;
    const PlotPaletteColors colors =
        PlotFigureConfig::resolveColors(config.themePreset, systemPalette);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->fillRect(targetRect, colors.background);

    const int paneCount = static_cast<int>(config.panes.size());
    if (paneCount == 0 || targetRect.width() < 80.0 || targetRect.height() < 60.0) {
        painter->setPen(colors.text);
        painter->drawText(targetRect, Qt::AlignCenter,
                          QObject::tr("Run simulation (F5) or add traces to display waveforms."));
        painter->restore();
        return layout;
    }

    if (config.plotType == PlotType::Polar || config.plotType == PlotType::Smith) {
        layout =
            detail::renderPolarOrSmith(painter, targetRect, config, evaluated, colors, cursors);
        painter->restore();
        return layout;
    }

    resolveRanges(config, evaluated, layout);

    const qreal leftMargin = 70.0;
    const qreal rightMargin = 18.0;
    const qreal topMargin = 26.0;
    const qreal bottomMargin = 40.0;
    const qreal paneGap = (paneCount > 1) ? ((targetRect.height() < 340.0) ? 48.0 : 58.0) : 24.0;

    const qreal availH =
        std::max<qreal>(40.0, targetRect.height() - topMargin - bottomMargin -
                                  paneGap * (paneCount - 1));
    const qreal paneH = availH / static_cast<qreal>(paneCount);
    const qreal plotW = std::max<qreal>(40.0, targetRect.width() - leftMargin - rightMargin);

    layout.paneRects.reserve(paneCount);
    for (int p = 0; p < paneCount; ++p) {
        const qreal yTop = targetRect.top() + topMargin + p * (paneH + paneGap);
        layout.paneRects.push_back(QRectF(targetRect.left() + leftMargin, yTop, plotW, paneH));
    }

    QFont tickFont = painter->font();
    tickFont.setPointSizeF(8.5);
    QFont labelFont = painter->font();
    labelFont.setPointSizeF(9.0);
    labelFont.setBold(true);

    for (int p = 0; p < paneCount; ++p) {
        const QRectF &pr = layout.paneRects.at(p);
        const auto &paneCfg = config.panes.at(p);

        painter->fillRect(pr, colors.plotBackground);

        QList<double> xMajorTicks;
        QList<double> xMinorTicks;
        if (layout.xLogForPane(p)) {
            computeLogTicks(layout.xMinForPane(p), layout.xMaxForPane(p), xMajorTicks, xMinorTicks);
        } else {
            xMajorTicks = computeLinearTicks(layout.xMinForPane(p), layout.xMaxForPane(p),
                                             std::max(3, static_cast<int>(plotW / 95)));
        }

        QList<double> yMajorTicks;
        QList<double> yMinorTicks;
        const double yMin = layout.yRanges.at(p).first;
        const double yMax = layout.yRanges.at(p).second;
        if (layout.yLogs.at(p)) {
            computeLogTicks(yMin, yMax, yMajorTicks, yMinorTicks);
        } else {
            yMajorTicks =
                computeLinearTicks(yMin, yMax, std::max(3, static_cast<int>(pr.height() / 46)));
        }

        drawPaneGrid(painter, pr, p, config, layout, colors, xMajorTicks, xMinorTicks, yMajorTicks,
                     yMinorTicks);

        painter->save();
        painter->setClipRect(pr);
        drawPaneTraces(painter, pr, p, paneCfg, evaluated, layout);
        drawPaneCursors(painter, pr, p, config, evaluated, layout, colors, cursors, tickFont);

        if (paneCfg.traces.isEmpty()) {
            QColor hintCol = colors.text;
            hintCol.setAlphaF(0.45);
            painter->setFont(tickFont);
            painter->setPen(hintCol);
            painter->drawText(
                pr, Qt::AlignCenter,
                QObject::tr("Double-click a vector or enter an expression to plot."));
        }

        if (!zoomSelectionRect.isNull() && zoomSelectionRect.intersects(pr)) {
            QColor zCol = colors.cursor1;
            zCol.setAlphaF(0.18);
            painter->fillRect(zoomSelectionRect.intersected(pr), zCol);
            painter->setPen(QPen(colors.cursor1, 1.2, Qt::DashLine));
            painter->setBrush(Qt::NoBrush);
            painter->drawRect(zoomSelectionRect.intersected(pr));
        }
        painter->restore();

        drawPaneAxesAndLabels(painter, targetRect, pr, p, paneCount, leftMargin, config, layout,
                              colors, xMajorTicks, yMajorTicks, tickFont, labelFont);
        detail::drawLegendBox(painter, pr, paneCfg, colors, tickFont, 8.0);
    }

    // Draw persistent Qucs-S style curve markers on top of panes/axes so callouts stay legible
    for (int mi = 0; mi < config.markers.size(); ++mi) {
        const auto &mk = config.markers.at(mi);
        const int p = mk.paneIndex;
        const int t = mk.traceIndex;
        if (p < 0 || p >= paneCount || p >= evaluated.panes.size()) {
            continue;
        }
        const auto &paneCfg = config.panes.at(p);
        const auto &evalPane = evaluated.panes.at(p);
        if (t < 0 || t >= paneCfg.traces.size() || t >= evalPane.traces.size()) {
            continue;
        }
        const auto &trCfg = paneCfg.traces.at(t);
        const auto &trEval = evalPane.traces.at(t);
        if (!trCfg.visible || !trEval.valid || trEval.x.isEmpty()) {
            continue;
        }

        double yVal = 0.0;
        if (!TraceMeasurements::sampleAtX(trEval, mk.xValue, yVal) || !std::isfinite(yVal)) {
            continue;
        }
        if ((layout.xLogForPane(p) && mk.xValue <= 0.0) || (layout.yLogs.at(p) && yVal <= 0.0)) {
            continue;
        }

        const QRectF &pr = layout.paneRects.at(p);
        const qreal sx = layout.dataToScreenX(mk.xValue, pr, p);
        const qreal sy = layout.dataToScreenY(yVal, p);
        if (sx < pr.left() - 2.0 || sx > pr.right() + 2.0 ||
            sy < pr.top() - 2.0 || sy > pr.bottom() + 2.0) {
            continue;
        }

        const auto &xAx = config.effectiveXAxis(p);
        const QString xUnit = xAx.unit.isEmpty() ? trEval.xUnit : xAx.unit;
        const QString yUnit = paneCfg.yAxis.unit.isEmpty() ? trEval.yUnit : paneCfg.yAxis.unit;
        const QString header =
            mk.customLabel.trimmed().isEmpty() ? trCfg.displayLabel() : mk.customLabel.trimmed();
        QStringList lines;
        lines << header
              << QStringLiteral("X: %1").arg(SiFormatter::format(mk.xValue, xUnit, 4))
              << QStringLiteral("Y: %1").arg(SiFormatter::format(yVal, yUnit, 4));

        const bool selected = (!cursors.selectedMarkerId.isEmpty() &&
                               cursors.selectedMarkerId == mk.id);
        layout.markerHits.push_back(detail::drawMarkerCallout(
            painter, targetRect, QPointF(sx, sy), mk.labelOffset, lines, trCfg.color, colors,
            tickFont, mk.id, mi, selected));
    }

    painter->restore();
    return layout;
}

} // namespace qucsse::plotting
