#include "qucsse/plotting/plot_renderer.h"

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

namespace qucsse::plotting {

namespace {

constexpr double kPi = 3.14159265358979323846;

double safeLog10(double v) {
    return std::log10(std::max(v, 1e-30));
}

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

Qt::PenStyle toQtPenStyle(LineStyle style) {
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

void resolveRanges(const PlotFigureConfig &config,
                   const EvaluatedFigure &evaluated,
                   PlotRenderLayout &layout) {
    layout.xLog = config.xAxis.logScale;
    double xMin = std::numeric_limits<double>::max();
    double xMax = std::numeric_limits<double>::lowest();

    if (config.xAxis.autoRange) {
        for (int p = 0; p < config.panes.size() && p < evaluated.panes.size(); ++p) {
            const auto &pCfg = config.panes.at(p);
            const auto &pEval = evaluated.panes.at(p);
            for (int t = 0; t < pCfg.traces.size() && t < pEval.traces.size(); ++t) {
                if (!pCfg.traces.at(t).visible || !pEval.traces.at(t).valid) {
                    continue;
                }
                for (double x : pEval.traces.at(t).x) {
                    if (!std::isfinite(x)) {
                        continue;
                    }
                    if (layout.xLog && x <= 0.0) {
                        continue;
                    }
                    xMin = std::min(xMin, x);
                    xMax = std::max(xMax, x);
                }
            }
        }
        if (xMin > xMax) {
            xMin = layout.xLog ? 1.0 : 0.0;
            xMax = layout.xLog ? 1e6 : 1.0;
        } else if (std::abs(xMax - xMin) < 1e-30) {
            if (layout.xLog) {
                xMin = std::max(1e-12, xMin * 0.5);
                xMax = xMax * 2.0;
            } else {
                xMin -= 0.5;
                xMax += 0.5;
            }
        }
    } else {
        xMin = config.xAxis.minVal;
        xMax = config.xAxis.maxVal;
        if (layout.xLog) {
            xMin = std::max(1e-18, xMin);
            xMax = std::max(xMin * 10.0, xMax);
        } else if (xMax <= xMin) {
            xMax = xMin + 1.0;
        }
    }

    layout.xMin = xMin;
    layout.xMax = xMax;

    layout.yRanges.resize(config.panes.size());
    layout.yLogs.resize(config.panes.size());

    for (int p = 0; p < config.panes.size(); ++p) {
        const auto &pCfg = config.panes.at(p);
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
                    if (!std::isfinite(x) || !std::isfinite(y)) {
                        continue;
                    }
                    if (x < xMin || x > xMax) {
                        continue;
                    }
                    if (yLog && y <= 0.0) {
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
}

PlotRenderLayout renderPolarOrSmith(QPainter *painter,
                                    const QRectF &targetRect,
                                    const PlotFigureConfig &config,
                                    const EvaluatedFigure &evaluated,
                                    const PlotPaletteColors &colors) {
    PlotRenderLayout layout;
    const bool isSmith = (config.plotType == PlotType::Smith);
    const qreal topMargin = 28.0;
    const qreal pad = 26.0;
    const QRectF area = targetRect.adjusted(12.0, topMargin, -12.0, -12.0);
    layout.paneRects.push_back(area);
    layout.yRanges.push_back({-1.0, 1.0});
    layout.yLogs.push_back(false);

    const qreal R = std::max<qreal>(30.0, std::min(area.width(), area.height()) * 0.5 - pad);
    const QPointF center = area.center();

    QFont tickFont = painter->font();
    tickFont.setPointSizeF(8.0);
    QFont labelFont = painter->font();
    labelFont.setPointSizeF(9.5);
    labelFont.setBold(true);

    // Title
    if (!config.title.isEmpty()) {
        painter->setFont(labelFont);
        painter->setPen(colors.text);
        painter->drawText(QRectF(targetRect.left(), targetRect.top() + 4.0, targetRect.width(), 20.0),
                          Qt::AlignCenter, config.title);
    }

    // Background disk
    painter->setPen(QPen(colors.border, 1.4));
    painter->setBrush(colors.plotBackground);
    painter->drawEllipse(center, R, R);

    // Clip interior grid to the disk
    QPainterPath diskClip;
    diskClip.addEllipse(center, R, R);

    double polarMaxMag = 1.0;
    if (!isSmith) {
        double maxFound = 0.0;
        if (!config.panes.isEmpty() && !evaluated.panes.isEmpty()) {
            const auto &pCfg = config.panes.first();
            const auto &pEval = evaluated.panes.first();
            for (int t = 0; t < pCfg.traces.size() && t < pEval.traces.size(); ++t) {
                if (!pCfg.traces.at(t).visible || !pEval.traces.at(t).valid) {
                    continue;
                }
                const auto &tr = pEval.traces.at(t);
                if (tr.isComplex) {
                    for (const auto &c : tr.complexY) {
                        maxFound = std::max(maxFound, std::abs(c));
                    }
                } else {
                    for (double v : tr.y) {
                        maxFound = std::max(maxFound, std::abs(v));
                    }
                }
            }
        }
        if (maxFound > 1e-18) {
            const double exp10 = std::pow(10.0, std::floor(std::log10(maxFound)));
            const double frac = maxFound / exp10;
            double nice = 1.0;
            if (frac <= 1.0) {
                nice = 1.0;
            } else if (frac <= 2.0) {
                nice = 2.0;
            } else if (frac <= 5.0) {
                nice = 5.0;
            } else {
                nice = 10.0;
            }
            polarMaxMag = nice * exp10;
        }
    }

    painter->save();
    painter->setClipPath(diskClip);

    if (isSmith) {
        // Constant resistance circles: center (r/(r+1), 0), radius 1/(r+1)
        const double rValues[] = {0.2, 0.5, 1.0, 2.0, 5.0};
        painter->setBrush(Qt::NoBrush);
        for (double r : rValues) {
            const qreal rad = R / (r + 1.0);
            const qreal cx = center.x() + R * (r / (r + 1.0));
            painter->setPen(QPen(r == 1.0 ? colors.border : colors.majorGrid,
                                 r == 1.0 ? 1.1 : 0.9));
            painter->drawEllipse(QPointF(cx, center.y()), rad, rad);
        }

        // Constant reactance arcs: center (1, 1/x), radius 1/|x|
        const double xValues[] = {0.2, 0.5, 1.0, 2.0, 5.0};
        for (double x : xValues) {
            const qreal rad = R / x;
            painter->setPen(QPen(x == 1.0 ? colors.border : colors.minorGrid,
                                 x == 1.0 ? 1.0 : 0.9));
            painter->drawEllipse(QPointF(center.x() + R, center.y() - rad), rad, rad);
            painter->drawEllipse(QPointF(center.x() + R, center.y() + rad), rad, rad);
        }

        // Real axis
        painter->setPen(QPen(colors.border, 1.0));
        painter->drawLine(QPointF(center.x() - R, center.y()), QPointF(center.x() + R, center.y()));

        // Resistance labels along real axis
        painter->setFont(tickFont);
        painter->setPen(colors.text);
        for (double r : rValues) {
            const qreal gx = center.x() + R * ((r - 1.0) / (r + 1.0));
            painter->drawText(QRectF(gx - 14.0, center.y() + 2.0, 28.0, 14.0), Qt::AlignCenter,
                              QString::number(r, 'g', 2));
        }
    } else {
        // Polar concentric magnitude circles & 30-degree radial spokes
        painter->setBrush(Qt::NoBrush);
        painter->setPen(QPen(colors.majorGrid, 0.9, Qt::DotLine));
        for (int k = 1; k <= 3; ++k) {
            const qreal rr = R * (static_cast<qreal>(k) / 4.0);
            painter->drawEllipse(center, rr, rr);
        }
        for (int deg = 0; deg < 360; deg += 30) {
            const double rad = static_cast<double>(deg) * kPi / 180.0;
            painter->drawLine(center, QPointF(center.x() + R * std::cos(rad),
                                              center.y() - R * std::sin(rad)));
        }
        painter->setFont(tickFont);
        painter->setPen(colors.text);
        for (int k = 1; k <= 4; ++k) {
            const qreal rr = R * (static_cast<qreal>(k) / 4.0);
            const double val = polarMaxMag * (static_cast<double>(k) / 4.0);
            painter->drawText(QRectF(center.x() + rr - 22.0, center.y() + 2.0, 44.0, 14.0),
                              Qt::AlignCenter, SiFormatter::formatTick(val));
        }
    }

    // Plot complex curves inside disk (Smith clipped, Polar clipped to Rmax)
    if (!config.panes.isEmpty() && !evaluated.panes.isEmpty()) {
        const auto &pCfg = config.panes.first();
        const auto &pEval = evaluated.panes.first();
        for (int t = 0; t < pCfg.traces.size() && t < pEval.traces.size(); ++t) {
            const auto &trCfg = pCfg.traces.at(t);
            const auto &trEval = pEval.traces.at(t);
            if (!trCfg.visible || !trEval.valid) {
                continue;
            }

            QPainterPath path;
            bool penDown = false;
            QPointF firstPt;
            QPointF lastPt;
            bool hasPts = false;

            const qsizetype count =
                trEval.isComplex ? trEval.complexY.size() : trEval.y.size();
            for (qsizetype i = 0; i < count; ++i) {
                std::complex<double> val =
                    trEval.isComplex ? trEval.complexY.at(i)
                                     : std::complex<double>(trEval.y.at(i), 0.0);
                if (!std::isfinite(val.real()) || !std::isfinite(val.imag())) {
                    penDown = false;
                    continue;
                }

                if (isSmith && config.smithInputIsImpedance) {
                    const std::complex<double> z0(std::max(1e-6, config.smithZ0), 0.0);
                    val = (val - z0) / (val + z0);
                }

                const double scale = isSmith ? 1.0 : polarMaxMag;
                const QPointF pt(center.x() + R * (val.real() / scale),
                                 center.y() - R * (val.imag() / scale));
                if (!penDown) {
                    path.moveTo(pt);
                    penDown = true;
                } else {
                    path.lineTo(pt);
                }
                if (!hasPts) {
                    firstPt = pt;
                    hasPts = true;
                }
                lastPt = pt;
            }

            painter->setPen(QPen(trCfg.color, trCfg.lineWidth, toQtPenStyle(trCfg.lineStyle),
                                 Qt::RoundCap, Qt::RoundJoin));
            painter->setBrush(Qt::NoBrush);
            painter->drawPath(path);

            if (hasPts) {
                painter->setBrush(colors.plotBackground);
                painter->drawEllipse(firstPt, 3.5, 3.5);
                painter->setBrush(trCfg.color);
                painter->drawEllipse(lastPt, 3.5, 3.5);
            }
        }
    }
    painter->restore();

    // Outer rim labels (outside clip)
    painter->setFont(tickFont);
    painter->setPen(colors.text);
    if (isSmith) {
        const double xLabels[] = {0.5, 1.0, 2.0};
        for (double x : xLabels) {
            // Point on unit circle where constant-x arc intersects |Gamma|=1:
            // Gamma = (j*x - 1)/(j*x + 1) = (x^2 - 1)/(x^2 + 1) + j * 2x/(x^2 + 1)
            const double re = (x * x - 1.0) / (x * x + 1.0);
            const double im = (2.0 * x) / (x * x + 1.0);
            const qreal rOut = R + 14.0;
            painter->drawText(
                QRectF(center.x() + rOut * re - 18.0, center.y() - rOut * im - 7.0, 36.0, 14.0),
                Qt::AlignCenter, QStringLiteral("+j%1").arg(x, 0, 'g', 2));
            painter->drawText(
                QRectF(center.x() + rOut * re - 18.0, center.y() + rOut * im - 7.0, 36.0, 14.0),
                Qt::AlignCenter, QStringLiteral("-j%1").arg(x, 0, 'g', 2));
        }
        painter->drawText(QRectF(center.x() - R - 24.0, center.y() - 7.0, 20.0, 14.0),
                          Qt::AlignCenter, QStringLiteral("0"));
        painter->drawText(QRectF(center.x() + R + 4.0, center.y() - 7.0, 20.0, 14.0),
                          Qt::AlignCenter, QStringLiteral("∞"));
    } else {
        for (int deg = 0; deg < 360; deg += 30) {
            const double rad = static_cast<double>(deg) * kPi / 180.0;
            const qreal rOut = R + 14.0;
            const qreal lx = center.x() + rOut * std::cos(rad);
            const qreal ly = center.y() - rOut * std::sin(rad);
            painter->drawText(QRectF(lx - 18.0, ly - 7.0, 36.0, 14.0), Qt::AlignCenter,
                              QStringLiteral("%1°").arg(deg));
        }
    }

    // Outer border re-stroke for crispness
    painter->setPen(QPen(colors.border, 1.4));
    painter->setBrush(Qt::NoBrush);
    painter->drawEllipse(center, R, R);

    // Legend box
    if (!config.panes.isEmpty() && config.panes.first().showLegend) {
        QList<const TraceConfig *> visibleTraces;
        for (const auto &tr : config.panes.first().traces) {
            if (tr.visible) {
                visibleTraces.push_back(&tr);
            }
        }
        if (!visibleTraces.isEmpty()) {
            const QFontMetricsF fm(tickFont);
            qreal maxW = 0.0;
            for (const auto *tr : visibleTraces) {
                maxW = std::max(maxW, fm.horizontalAdvance(tr->displayLabel()));
            }
            const qreal rowH = fm.height() + 2.0;
            const qreal legW = 24.0 + maxW + 14.0;
            const qreal legH = visibleTraces.size() * rowH + 8.0;
            const QRectF legRect(area.right() - legW - 4.0, area.top() + 4.0, legW, legH);

            painter->setPen(QPen(colors.border, 0.8));
            painter->setBrush(colors.legendBg);
            painter->drawRoundedRect(legRect, 3.0, 3.0);

            qreal ly = legRect.top() + 4.0;
            for (const auto *tr : visibleTraces) {
                const qreal midY = ly + rowH / 2.0;
                painter->setPen(QPen(tr->color, std::max(2.0, tr->lineWidth),
                                     toQtPenStyle(tr->lineStyle)));
                painter->drawLine(QPointF(legRect.left() + 6.0, midY),
                                  QPointF(legRect.left() + 22.0, midY));
                painter->setPen(colors.text);
                painter->drawText(QRectF(legRect.left() + 27.0, ly, maxW + 6.0, rowH),
                                  Qt::AlignLeft | Qt::AlignVCenter, tr->displayLabel());
                ly += rowH;
            }
        }
    }

    return layout;
}

} // namespace

double PlotRenderLayout::dataToScreenX(double x, const QRectF &paneRect) const {
    if (xLog) {
        const double lMin = safeLog10(xMin);
        const double lMax = safeLog10(xMax);
        const double span = std::max(1e-12, lMax - lMin);
        return paneRect.left() + ((safeLog10(x) - lMin) / span) * paneRect.width();
    }
    const double span = std::max(1e-30, xMax - xMin);
    return paneRect.left() + ((x - xMin) / span) * paneRect.width();
}

double PlotRenderLayout::screenToDataX(double sx, const QRectF &paneRect) const {
    const double t = (sx - paneRect.left()) / std::max(1.0, paneRect.width());
    if (xLog) {
        const double lMin = safeLog10(xMin);
        const double lMax = safeLog10(xMax);
        return std::pow(10.0, lMin + t * (lMax - lMin));
    }
    return xMin + t * (xMax - xMin);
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
                          QObject::tr("Run NGSpice (F5) or add traces to display waveforms."));
        painter->restore();
        return layout;
    }

    if (config.plotType == PlotType::Polar || config.plotType == PlotType::Smith) {
        layout = renderPolarOrSmith(painter, targetRect, config, evaluated, colors);
        painter->restore();
        return layout;
    }

    resolveRanges(config, evaluated, layout);

    const qreal leftMargin = 70.0;
    const qreal rightMargin = 18.0;
    const qreal topMargin = 26.0;
    const qreal bottomMargin = 42.0;
    const qreal paneGap = 24.0;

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

    // Precompute X ticks shared across all panes
    QList<double> xMajorTicks;
    QList<double> xMinorTicks;
    if (layout.xLog) {
        computeLogTicks(layout.xMin, layout.xMax, xMajorTicks, xMinorTicks);
    } else {
        xMajorTicks =
            computeLinearTicks(layout.xMin, layout.xMax, std::max(3, static_cast<int>(plotW / 95)));
    }

    QFont tickFont = painter->font();
    tickFont.setPointSizeF(8.5);
    QFont labelFont = painter->font();
    labelFont.setPointSizeF(9.0);
    labelFont.setBold(true);

    // Draw each pane
    for (int p = 0; p < paneCount; ++p) {
        const QRectF &pr = layout.paneRects.at(p);
        const auto &paneCfg = config.panes.at(p);

        // Plot interior background
        painter->fillRect(pr, colors.plotBackground);

        // Compute Y ticks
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

        // Grid lines (crisp non-antialiased)
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, false);
        painter->setClipRect(pr);

        if (config.xAxis.showMinorGrid && !xMinorTicks.isEmpty()) {
            painter->setPen(QPen(colors.minorGrid, 1.0));
            for (double xv : xMinorTicks) {
                const qreal sx = layout.dataToScreenX(xv, pr);
                painter->drawLine(QPointF(sx, pr.top()), QPointF(sx, pr.bottom()));
            }
        }
        if (paneCfg.yAxis.showMinorGrid && !yMinorTicks.isEmpty()) {
            painter->setPen(QPen(colors.minorGrid, 1.0));
            for (double yv : yMinorTicks) {
                const qreal sy = layout.dataToScreenY(yv, p);
                painter->drawLine(QPointF(pr.left(), sy), QPointF(pr.right(), sy));
            }
        }

        if (config.xAxis.showMajorGrid) {
            painter->setPen(QPen(colors.majorGrid, 1.0, Qt::DotLine));
            for (double xv : xMajorTicks) {
                const qreal sx = layout.dataToScreenX(xv, pr);
                painter->drawLine(QPointF(sx, pr.top()), QPointF(sx, pr.bottom()));
            }
        }
        if (paneCfg.yAxis.showMajorGrid) {
            painter->setPen(QPen(colors.majorGrid, 1.0, Qt::DotLine));
            for (double yv : yMajorTicks) {
                const qreal sy = layout.dataToScreenY(yv, p);
                painter->drawLine(QPointF(pr.left(), sy), QPointF(pr.right(), sy));
            }
        }
        painter->restore();

        // Traces (clipped to plot rect, with fast min-max column decimation for huge vectors)
        painter->save();
        painter->setClipRect(pr);
        if (p < evaluated.panes.size()) {
            const auto &evalPane = evaluated.panes.at(p);
            const int pixelCols = std::max(1, static_cast<int>(std::ceil(pr.width())));

            for (int t = 0; t < paneCfg.traces.size() && t < evalPane.traces.size(); ++t) {
                const auto &trCfg = paneCfg.traces.at(t);
                const auto &trEval = evalPane.traces.at(t);
                if (!trCfg.visible || !trEval.valid || trEval.x.isEmpty()) {
                    continue;
                }

                QPen pen(trCfg.color, trCfg.lineWidth, toQtPenStyle(trCfg.lineStyle), Qt::RoundCap,
                         Qt::RoundJoin);
                painter->setPen(pen);
                painter->setBrush(Qt::NoBrush);

                const bool decimate = (trEval.x.size() > pixelCols * 3);
                QPainterPath path;
                bool penDown = false;

                if (!decimate) {
                    for (qsizetype i = 0; i < trEval.x.size(); ++i) {
                        const double xv = trEval.x.at(i);
                        const double yv = trEval.y.at(i);
                        if (!std::isfinite(xv) || !std::isfinite(yv) ||
                            (layout.xLog && xv <= 0.0) || (layout.yLogs.at(p) && yv <= 0.0)) {
                            penDown = false;
                            continue;
                        }
                        const QPointF pt(layout.dataToScreenX(xv, pr),
                                         layout.dataToScreenY(yv, p));
                        if (!penDown) {
                            path.moveTo(pt);
                            penDown = true;
                        } else {
                            path.lineTo(pt);
                        }
                    }
                    painter->drawPath(path);

                    if (trCfg.markerStyle != MarkerStyle::None) {
                        const qsizetype step =
                            std::max<qsizetype>(1, trEval.x.size() / std::max(1, pixelCols / 12));
                        painter->setBrush(trCfg.color);
                        for (qsizetype i = 0; i < trEval.x.size(); i += step) {
                            const double xv = trEval.x.at(i);
                            const double yv = trEval.y.at(i);
                            if (!std::isfinite(xv) || !std::isfinite(yv) ||
                                (layout.xLog && xv <= 0.0) || (layout.yLogs.at(p) && yv <= 0.0)) {
                                continue;
                            }
                            drawMarker(painter, trCfg.markerStyle,
                                       QPointF(layout.dataToScreenX(xv, pr),
                                               layout.dataToScreenY(yv, p)),
                                       3.2);
                        }
                    }
                } else {
                    // Min-max per-pixel column envelope preserves narrow glitches at 60 FPS
                    struct Bucket {
                        bool used = false;
                        double minSy = 0.0;
                        double maxSy = 0.0;
                    };
                    std::vector<Bucket> buckets(static_cast<size_t>(pixelCols));

                    for (qsizetype i = 0; i < trEval.x.size(); ++i) {
                        const double xv = trEval.x.at(i);
                        const double yv = trEval.y.at(i);
                        if (!std::isfinite(xv) || !std::isfinite(yv) || xv < layout.xMin ||
                            xv > layout.xMax || (layout.xLog && xv <= 0.0) ||
                            (layout.yLogs.at(p) && yv <= 0.0)) {
                            continue;
                        }
                        const qreal sx = layout.dataToScreenX(xv, pr);
                        const qreal sy = layout.dataToScreenY(yv, p);
                        const int col = std::clamp(static_cast<int>(sx - pr.left()), 0,
                                                   pixelCols - 1);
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
                    painter->drawPath(path);
                }
            }
        }

        // Dual cursors C1 and C2 synchronized across all panes
        if (cursors.enabled) {
            auto drawCursor = [&](double xVal, const QColor &col, Qt::PenStyle ps,
                                  const QString &tag) {
                const qreal sx = layout.dataToScreenX(xVal, pr);
                if (sx < pr.left() - 1.0 || sx > pr.right() + 1.0) {
                    return;
                }
                painter->setPen(QPen(col, 1.4, ps));
                painter->drawLine(QPointF(sx, pr.top()), QPointF(sx, pr.bottom()));

                if (p == 0) {
                    painter->setFont(tickFont);
                    painter->setBrush(col);
                    const QRectF tagRect(sx + 3.0, pr.top() + 3.0, 22.0, 15.0);
                    painter->drawRoundedRect(tagRect, 2.0, 2.0);
                    painter->setPen(colors.plotBackground);
                    painter->drawText(tagRect, Qt::AlignCenter, tag);
                }

                // Intersection marker on active pane/trace
                if (p == cursors.activePaneIndex && p < evaluated.panes.size() &&
                    cursors.activeTraceIndex >= 0 &&
                    cursors.activeTraceIndex < evaluated.panes.at(p).traces.size()) {
                    double yAt = 0.0;
                    if (TraceMeasurements::sampleAtX(
                            evaluated.panes.at(p).traces.at(cursors.activeTraceIndex), xVal, yAt)) {
                        const qreal sy = layout.dataToScreenY(yAt, p);
                        painter->setPen(QPen(col, 1.8));
                        painter->setBrush(colors.plotBackground);
                        painter->drawEllipse(QPointF(sx, sy), 4.2, 4.2);
                    }
                }
            };

            drawCursor(cursors.x1, colors.cursor1, Qt::SolidLine, QStringLiteral("C1"));
            drawCursor(cursors.x2, colors.cursor2, Qt::DashLine, QStringLiteral("C2"));
        }

        // Zoom box selection preview
        if (!zoomSelectionRect.isNull() && zoomSelectionRect.intersects(pr)) {
            QColor zCol = colors.cursor1;
            zCol.setAlphaF(0.18);
            painter->fillRect(zoomSelectionRect.intersected(pr), zCol);
            painter->setPen(QPen(colors.cursor1, 1.2, Qt::DashLine));
            painter->setBrush(Qt::NoBrush);
            painter->drawRect(zoomSelectionRect.intersected(pr));
        }
        painter->restore();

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
            const QRectF titleRect(pr.left(), pr.top() - 20.0, pr.width(), 18.0);
            painter->drawText(titleRect, Qt::AlignCenter, paneCfg.title);
        }

        // Y axis tick labels
        painter->setFont(tickFont);
        painter->setPen(colors.text);
        for (double yv : yMajorTicks) {
            const qreal sy = layout.dataToScreenY(yv, p);
            if (sy < pr.top() - 4.0 || sy > pr.bottom() + 4.0) {
                continue;
            }
            const QString txt = SiFormatter::formatTick(yv, layout.yLogs.at(p));
            const QRectF tr(targetRect.left() + 18.0, sy - 8.0, leftMargin - 24.0, 16.0);
            painter->drawText(tr, Qt::AlignRight | Qt::AlignVCenter, txt);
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
            painter->drawText(QRectF(-pr.height() / 2.0, -9.0, pr.height(), 18.0), Qt::AlignCenter,
                              yTitle);
            painter->restore();
        }

        // X axis tick labels on bottom pane
        if (p == paneCount - 1) {
            // Detect narrow offset window (e.g. t = 1.0000 s .. 1.0002 s) so ticks don't collapse to "1, 1, 1"
            double xOffset = 0.0;
            if (!layout.xLog) {
                const double xSpan = layout.xMax - layout.xMin;
                const double xRef = std::max(std::abs(layout.xMin), std::abs(layout.xMax));
                if (xRef > 1e-12 && xSpan > 0.0 && (xSpan / xRef) < 0.02) {
                    const double stepPow = std::pow(10.0, std::ceil(std::log10(xSpan)));
                    xOffset = std::floor(layout.xMin / stepPow) * stepPow;
                }
            }

            painter->setFont(tickFont);
            painter->setPen(colors.text);
            for (double xv : xMajorTicks) {
                const qreal sx = layout.dataToScreenX(xv, pr);
                if (sx < pr.left() - 2.0 || sx > pr.right() + 2.0) {
                    continue;
                }
                const QString txt = SiFormatter::formatTick(xv - xOffset, layout.xLog);
                const QRectF tr(sx - 34.0, pr.bottom() + 4.0, 68.0, 16.0);
                painter->drawText(tr, Qt::AlignCenter, txt);
            }

            if (!config.xAxis.label.isEmpty() || !config.xAxis.unit.isEmpty() ||
                std::abs(xOffset) > 1e-18) {
                QString xTitle =
                    config.xAxis.unit.isEmpty()
                        ? config.xAxis.label
                        : QStringLiteral("%1 (%2)").arg(config.xAxis.label, config.xAxis.unit);
                if (std::abs(xOffset) > 1e-18) {
                    const QString offStr = SiFormatter::format(xOffset, config.xAxis.unit, 4);
                    xTitle += QStringLiteral("  [+%1]").arg(offStr);
                }
                painter->setFont(labelFont);
                const QRectF xLabelRect(pr.left(), pr.bottom() + 21.0, pr.width(), 18.0);
                painter->drawText(xLabelRect, Qt::AlignCenter, xTitle);
            }
        }

        // Legend box (top-right inside pane)
        if (paneCfg.showLegend) {
            QList<const TraceConfig *> visibleTraces;
            for (const auto &tr : paneCfg.traces) {
                if (tr.visible) {
                    visibleTraces.push_back(&tr);
                }
            }
            if (!visibleTraces.isEmpty()) {
                painter->setFont(tickFont);
                const QFontMetricsF fm(tickFont);
                qreal maxLabelW = 0.0;
                for (const auto *tr : visibleTraces) {
                    maxLabelW = std::max(maxLabelW, fm.horizontalAdvance(tr->displayLabel()));
                }
                const qreal rowH = fm.height() + 2.0;
                const qreal legW = 24.0 + maxLabelW + 14.0;
                const qreal legH = visibleTraces.size() * rowH + 8.0;
                const QRectF legRect(pr.right() - legW - 8.0, pr.top() + 8.0, legW, legH);

                painter->save();
                painter->setPen(QPen(colors.border, 0.8));
                painter->setBrush(colors.legendBg);
                painter->drawRoundedRect(legRect, 3.0, 3.0);

                qreal ly = legRect.top() + 4.0;
                for (const auto *tr : visibleTraces) {
                    const qreal midY = ly + rowH / 2.0;
                    painter->setPen(QPen(tr->color, std::max(2.0, tr->lineWidth),
                                         toQtPenStyle(tr->lineStyle)));
                    painter->drawLine(QPointF(legRect.left() + 6.0, midY),
                                      QPointF(legRect.left() + 22.0, midY));
                    painter->setPen(colors.text);
                    painter->drawText(
                        QRectF(legRect.left() + 27.0, ly, maxLabelW + 6.0, rowH),
                        Qt::AlignLeft | Qt::AlignVCenter, tr->displayLabel());
                    ly += rowH;
                }
                painter->restore();
            }
        }
    }

    painter->restore();
    return layout;
}

} // namespace qucsse::plotting
