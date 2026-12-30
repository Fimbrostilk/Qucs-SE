#include "plot_renderer_internal.h"

#include "qucsse/plotting/si_formatter.h"

#include <QFontMetricsF>
#include <QPainterPath>
#include <QPen>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace qucsse::plotting::detail {

void drawLegendBox(QPainter *painter,
                   const QRectF &containerRect,
                   const PlotPaneConfig &paneCfg,
                   const PlotPaletteColors &colors,
                   const QFont &tickFont,
                   qreal inset) {
    if (!paneCfg.showLegend) {
        return;
    }
    QList<const TraceConfig *> visibleTraces;
    for (const auto &tr : paneCfg.traces) {
        if (tr.visible) {
            visibleTraces.push_back(&tr);
        }
    }
    if (visibleTraces.isEmpty()) {
        return;
    }

    painter->save();
    painter->setFont(tickFont);
    const QFontMetricsF fm(tickFont);
    qreal maxLabelW = 0.0;
    for (const auto *tr : visibleTraces) {
        maxLabelW = std::max(maxLabelW, fm.horizontalAdvance(tr->displayLabel()));
    }
    const qreal rowH = fm.height() + 2.0;
    const qreal legW = 24.0 + maxLabelW + 14.0;
    const qreal legH = visibleTraces.size() * rowH + 8.0;
    const QRectF legRect(containerRect.right() - legW - inset,
                         containerRect.top() + inset, legW, legH);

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
        painter->drawText(QRectF(legRect.left() + 27.0, ly, maxLabelW + 6.0, rowH),
                          Qt::AlignLeft | Qt::AlignVCenter, tr->displayLabel());
        ly += rowH;
    }
    painter->restore();
}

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
                                    bool selected) {
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setFont(tickFont);
    const QFontMetricsF fm(tickFont);

    qreal maxW = 0.0;
    for (const QString &ln : lines) {
        maxW = std::max(maxW, fm.horizontalAdvance(ln));
    }
    const qreal padX = 7.0;
    const qreal padY = 4.0;
    const qreal rowH = fm.height() + 1.0;
    const qreal boxW = std::max(54.0, maxW + padX * 2.0);
    const qreal boxH = std::max(22.0, rowH * lines.size() + padY * 2.0);

    qreal bx = anchorPos.x() + labelOffset.x();
    qreal by = anchorPos.y() + labelOffset.y() - boxH * 0.5;
    bx = std::clamp(bx, boundsRect.left() + 4.0,
                    std::max(boundsRect.left() + 4.0, boundsRect.right() - boxW - 4.0));
    by = std::clamp(by, boundsRect.top() + 4.0,
                    std::max(boundsRect.top() + 4.0, boundsRect.bottom() - boxH - 4.0));
    const QRectF boxRect(bx, by, boxW, boxH);

    // Leader line from curve anchor to closest edge point of the callout box
    const QPointF attachPt(std::clamp(anchorPos.x(), boxRect.left(), boxRect.right()),
                           std::clamp(anchorPos.y(), boxRect.top(), boxRect.bottom()));
    painter->setPen(QPen(traceColor, 1.2, Qt::DashLine));
    painter->drawLine(anchorPos, attachPt);

    // Anchor dot on the curve
    painter->setPen(QPen(colors.plotBackground, 1.8));
    painter->setBrush(traceColor);
    painter->drawEllipse(anchorPos, selected ? 5.2 : 4.2, selected ? 5.2 : 4.2);

    // Callout box
    painter->setPen(QPen(selected ? colors.cursor1 : traceColor, selected ? 2.0 : 1.2));
    painter->setBrush(colors.legendBg);
    painter->drawRoundedRect(boxRect, 4.0, 4.0);

    qreal ty = boxRect.top() + padY;
    for (int i = 0; i < lines.size(); ++i) {
        QFont f = tickFont;
        if (i == 0 && lines.size() > 1) {
            f.setBold(true);
        }
        painter->setFont(f);
        painter->setPen(i == 0 ? traceColor : colors.text);
        painter->drawText(QRectF(boxRect.left() + padX, ty, boxW - padX * 2.0, rowH),
                          Qt::AlignLeft | Qt::AlignVCenter, lines.at(i));
        ty += rowH;
    }

    painter->restore();
    return {markerId, markerIndex, anchorPos, boxRect};
}

PlotRenderLayout renderPolarOrSmith(QPainter *painter,
                                    const QRectF &targetRect,
                                    const PlotFigureConfig &config,
                                    const EvaluatedFigure &evaluated,
                                    const PlotPaletteColors &colors,
                                    const CursorOverlayState &cursors) {
    constexpr double kPi = std::numbers::pi;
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
    layout.polarCenter = center;
    layout.polarRadius = R;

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
                        const double m = std::abs(c);
                        if (std::isfinite(m)) {
                            maxFound = std::max(maxFound, m);
                        }
                    }
                } else {
                    for (double v : tr.y) {
                        const double m = std::abs(v);
                        if (std::isfinite(m)) {
                            maxFound = std::max(maxFound, m);
                        }
                    }
                }
            }
        }
        if (std::isfinite(maxFound) && maxFound > 1e-18) {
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

    layout.polarMaxMag = polarMaxMag;

    painter->save();
    painter->setClipPath(diskClip);

    if (isSmith) {
        const double rValues[] = {0.2, 0.5, 1.0, 2.0, 5.0};
        painter->setBrush(Qt::NoBrush);
        for (double r : rValues) {
            const qreal rad = R / (r + 1.0);
            const qreal cx = center.x() + R * (r / (r + 1.0));
            painter->setPen(QPen(r == 1.0 ? colors.border : colors.majorGrid,
                                 r == 1.0 ? 1.1 : 0.9));
            painter->drawEllipse(QPointF(cx, center.y()), rad, rad);
        }

        const double xValues[] = {0.2, 0.5, 1.0, 2.0, 5.0};
        for (double x : xValues) {
            const qreal rad = R / x;
            painter->setPen(QPen(x == 1.0 ? colors.border : colors.minorGrid,
                                 x == 1.0 ? 1.0 : 0.9));
            painter->drawEllipse(QPointF(center.x() + R, center.y() - rad), rad, rad);
            painter->drawEllipse(QPointF(center.x() + R, center.y() + rad), rad, rad);
        }

        painter->setPen(QPen(colors.border, 1.0));
        painter->drawLine(QPointF(center.x() - R, center.y()), QPointF(center.x() + R, center.y()));

        painter->setFont(tickFont);
        painter->setPen(colors.text);
        for (double r : rValues) {
            const qreal gx = center.x() + R * ((r - 1.0) / (r + 1.0));
            painter->drawText(QRectF(gx - 14.0, center.y() + 2.0, 28.0, 14.0), Qt::AlignCenter,
                              QString::number(r, 'g', 2));
        }
    } else {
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

    // Plot complex curves inside disk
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
                    const std::complex<double> denom = val + z0;
                    if (std::abs(denom) < 1e-18) {
                        penDown = false;
                        continue;
                    }
                    val = (val - z0) / denom;
                    if (!std::isfinite(val.real()) || !std::isfinite(val.imag())) {
                        penDown = false;
                        continue;
                    }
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

    // Outer rim labels
    painter->setFont(tickFont);
    painter->setPen(colors.text);
    if (isSmith) {
        const double xLabels[] = {0.5, 1.0, 2.0};
        for (double x : xLabels) {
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

    painter->setPen(QPen(colors.border, 1.4));
    painter->setBrush(Qt::NoBrush);
    painter->drawEllipse(center, R, R);

    if (!config.panes.isEmpty()) {
        drawLegendBox(painter, area, config.panes.first(), colors, tickFont, 4.0);
    }

    // Persistent Qucs-S style markers on Polar / Smith charts
    if (!config.panes.isEmpty() && !evaluated.panes.isEmpty()) {
        const auto &paneCfg = config.panes.first();
        const auto &evalPane = evaluated.panes.first();
        for (int mi = 0; mi < config.markers.size(); ++mi) {
            const auto &mk = config.markers.at(mi);
            const int t = mk.traceIndex;
            if (mk.paneIndex != 0 || t < 0 || t >= paneCfg.traces.size() ||
                t >= evalPane.traces.size()) {
                continue;
            }
            const auto &trCfg = paneCfg.traces.at(t);
            const auto &trEval = evalPane.traces.at(t);
            if (!trCfg.visible || !trEval.valid || trEval.x.isEmpty()) {
                continue;
            }

            // Find closest sample index by xValue
            qsizetype bestIdx = 0;
            double bestDist = std::abs(trEval.x.first() - mk.xValue);
            for (qsizetype i = 1; i < trEval.x.size(); ++i) {
                const double d = std::abs(trEval.x.at(i) - mk.xValue);
                if (d < bestDist) {
                    bestDist = d;
                    bestIdx = i;
                }
            }
            std::complex<double> rawVal =
                (trEval.isComplex && bestIdx < trEval.complexY.size())
                    ? trEval.complexY.at(bestIdx)
                    : std::complex<double>(bestIdx < trEval.y.size() ? trEval.y.at(bestIdx) : 0.0,
                                           0.0);
            if (!std::isfinite(rawVal.real()) || !std::isfinite(rawVal.imag())) {
                continue;
            }
            std::complex<double> mapped = rawVal;
            if (isSmith && config.smithInputIsImpedance) {
                const std::complex<double> z0(std::max(1e-6, config.smithZ0), 0.0);
                const std::complex<double> denom = mapped + z0;
                if (std::abs(denom) < 1e-18) {
                    continue;
                }
                mapped = (mapped - z0) / denom;
            }
            const double scale = isSmith ? 1.0 : polarMaxMag;
            const QPointF anchor(center.x() + R * (mapped.real() / scale),
                                 center.y() - R * (mapped.imag() / scale));
            const QString xUnit = config.xAxis.unit.isEmpty() ? trEval.xUnit : config.xAxis.unit;
            const QString header = mk.customLabel.trimmed().isEmpty() ? trCfg.displayLabel()
                                                                      : mk.customLabel.trimmed();
            QStringList lines;
            lines << header
                  << QStringLiteral("X: %1").arg(
                         SiFormatter::format(trEval.x.at(bestIdx), xUnit, 4))
                  << SiFormatter::formatComplex(rawVal, core::ComplexFormat::Polar, trEval.yUnit,
                                                4);
            const bool selected =
                (!cursors.selectedMarkerId.isEmpty() && cursors.selectedMarkerId == mk.id);
            layout.markerHits.push_back(drawMarkerCallout(painter, targetRect, anchor,
                                                          mk.labelOffset, lines, trCfg.color,
                                                          colors, tickFont, mk.id, mi, selected));
        }
    }

    return layout;
}

} // namespace qucsse::plotting::detail
