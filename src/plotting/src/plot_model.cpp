#include "qucsse/plotting/plot_model.h"

#include "qucsse/plotting/fft_engine.h"
#include "qucsse/plotting/si_formatter.h"

#include <QUuid>

namespace qucsse::plotting {

QString PlotFigureConfig::generateId(const QString &prefix) {
    const QString raw = QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
    return QStringLiteral("%1-%2").arg(prefix, raw);
}

PlotPaletteColors PlotFigureConfig::resolveColors(ThemePreset preset,
                                                  const QPalette &systemPalette) {
    PlotPaletteColors c;
    if (preset == ThemePreset::PublicationLight) {
        c.background = QColor(QStringLiteral("#FFFFFF"));
        c.plotBackground = QColor(QStringLiteral("#FFFFFF"));
        c.border = QColor(QStringLiteral("#222222"));
        c.text = QColor(QStringLiteral("#111111"));
        c.majorGrid = QColor(QStringLiteral("#CCCCCC"));
        c.minorGrid = QColor(QStringLiteral("#EAEAEA"));
        c.legendBg = QColor(255, 255, 255, 235);
        c.cursor1 = QColor(QStringLiteral("#D62728"));
        c.cursor2 = QColor(QStringLiteral("#1F77B4"));
        c.traceCycle = {
            QColor(QStringLiteral("#005AB5")), // vivid blue
            QColor(QStringLiteral("#DC3220")), // vermilion
            QColor(QStringLiteral("#009E73")), // teal
            QColor(QStringLiteral("#882255")), // wine/magenta
            QColor(QStringLiteral("#E69F00")), // amber
            QColor(QStringLiteral("#56B4E9")), // sky
        };
        return c;
    }

    if (preset == ThemePreset::DarkOscilloscope) {
        c.background = QColor(QStringLiteral("#0C1016"));
        c.plotBackground = QColor(QStringLiteral("#0A0F14"));
        c.border = QColor(QStringLiteral("#3B4D5E"));
        c.text = QColor(QStringLiteral("#DCE6F0"));
        c.majorGrid = QColor(58, 86, 78, 140);
        c.minorGrid = QColor(36, 54, 50, 95);
        c.legendBg = QColor(14, 20, 28, 220);
        c.cursor1 = QColor(QStringLiteral("#FFE66D"));
        c.cursor2 = QColor(QStringLiteral("#4ECDC4"));
        c.traceCycle = {
            QColor(QStringLiteral("#FFD166")), // scope yellow
            QColor(QStringLiteral("#00F5D4")), // cyan
            QColor(QStringLiteral("#FF5C8A")), // magenta
            QColor(QStringLiteral("#8AC926")), // lime
            QColor(QStringLiteral("#FF9F1C")), // orange
            QColor(QStringLiteral("#A0C4FF")), // ice blue
        };
        return c;
    }

    // SystemTheme: adapt dynamically to OS QPalette (light or dark)
    const QColor base = systemPalette.color(QPalette::Base);
    const QColor win = systemPalette.color(QPalette::Window);
    const QColor txt = systemPalette.color(QPalette::WindowText);
    const bool isDark = base.lightnessF() < 0.5;

    c.background = win;
    c.plotBackground = base;
    c.border = txt;
    c.border.setAlphaF(0.45);
    c.text = txt;
    c.majorGrid = txt;
    c.majorGrid.setAlphaF(isDark ? 0.22 : 0.18);
    c.minorGrid = txt;
    c.minorGrid.setAlphaF(isDark ? 0.10 : 0.08);
    c.legendBg = win;
    c.legendBg.setAlphaF(0.88);
    c.cursor1 = systemPalette.color(QPalette::Highlight);
    c.cursor2 = isDark ? QColor(QStringLiteral("#FF9F1C")) : QColor(QStringLiteral("#D95F02"));
    c.traceCycle = isDark ? QList<QColor>{QColor(QStringLiteral("#4CC9F0")),
                                          QColor(QStringLiteral("#F77F00")),
                                          QColor(QStringLiteral("#80ED99")),
                                          QColor(QStringLiteral("#FF6B9D")),
                                          QColor(QStringLiteral("#FFD166")),
                                          QColor(QStringLiteral("#B583FF"))}
                          : QList<QColor>{QColor(QStringLiteral("#005AB5")),
                                          QColor(QStringLiteral("#DC3220")),
                                          QColor(QStringLiteral("#009E73")),
                                          QColor(QStringLiteral("#9B2226")),
                                          QColor(QStringLiteral("#CA6702")),
                                          QColor(QStringLiteral("#6C5CE7"))};
    return c;
}

QColor PlotFigureConfig::defaultTraceColor(int index,
                                           ThemePreset preset,
                                           const QPalette &systemPalette) {
    const auto colors = resolveColors(preset, systemPalette);
    if (colors.traceCycle.isEmpty()) {
        return systemPalette.color(QPalette::Highlight);
    }
    return colors.traceCycle.at(index % colors.traceCycle.size());
}

PlotFigureConfig PlotFigureConfig::createBodeFigure(const simulation::SimulationPlot &plot,
                                                    const QString &baseExpression,
                                                    const QPalette &systemPalette) {
    PlotFigureConfig fig;
    fig.id = generateId(QStringLiteral("bode"));
    fig.title = QStringLiteral("Bode — %1").arg(baseExpression);
    fig.sourcePlotName = plot.plotName;
    fig.isBodeCoupled = true;

    fig.xAxis.label = QStringLiteral("Frequency");
    fig.xAxis.unit = QStringLiteral("Hz");
    fig.xAxis.logScale = true;

    PlotPaneConfig magPane;
    magPane.title = QStringLiteral("Magnitude");
    magPane.sourcePlotName = plot.plotName;
    magPane.xAxis = fig.xAxis;
    magPane.hasCustomXAxis = true;
    magPane.yAxis.label = QStringLiteral("Magnitude");
    magPane.yAxis.unit = QStringLiteral("dB");
    TraceConfig magTrace;
    magTrace.id = generateId(QStringLiteral("tr"));
    magTrace.expression = QStringLiteral("dB(%1)").arg(baseExpression);
    magTrace.color = defaultTraceColor(0, fig.themePreset, systemPalette);
    magPane.traces.push_back(std::move(magTrace));

    PlotPaneConfig phasePane;
    phasePane.title = QStringLiteral("Phase");
    phasePane.sourcePlotName = plot.plotName;
    phasePane.xAxis = fig.xAxis;
    phasePane.hasCustomXAxis = true;
    phasePane.yAxis.label = QStringLiteral("Phase");
    phasePane.yAxis.unit = QStringLiteral("°");
    TraceConfig phaseTrace;
    phaseTrace.id = generateId(QStringLiteral("tr"));
    phaseTrace.expression = QStringLiteral("phase(%1)").arg(baseExpression);
    phaseTrace.color = defaultTraceColor(1, fig.themePreset, systemPalette);
    phasePane.traces.push_back(std::move(phaseTrace));

    fig.panes.push_back(std::move(magPane));
    fig.panes.push_back(std::move(phasePane));
    return fig;
}

PlotFigureConfig PlotFigureConfig::createPolarFigure(const simulation::SimulationPlot &plot,
                                                     const QString &expression,
                                                     const QPalette &systemPalette) {
    PlotFigureConfig fig;
    fig.id = generateId(QStringLiteral("polar"));
    fig.title = QStringLiteral("Polar — %1").arg(expression);
    fig.sourcePlotName = plot.plotName;
    fig.plotType = PlotType::Polar;
    fig.xAxis.label = QStringLiteral("Frequency");
    fig.xAxis.unit = QStringLiteral("Hz");

    PlotPaneConfig pane;
    pane.title = fig.title;
    TraceConfig tr;
    tr.id = generateId(QStringLiteral("tr"));
    tr.expression = expression;
    tr.color = defaultTraceColor(0, fig.themePreset, systemPalette);
    pane.traces.push_back(std::move(tr));
    fig.panes.push_back(std::move(pane));
    return fig;
}

PlotFigureConfig PlotFigureConfig::createSmithFigure(const simulation::SimulationPlot &plot,
                                                     const QString &expression,
                                                     const QPalette &systemPalette,
                                                     double z0) {
    PlotFigureConfig fig;
    fig.id = generateId(QStringLiteral("smith"));
    fig.title = QStringLiteral("Smith Chart — %1").arg(expression);
    fig.sourcePlotName = plot.plotName;
    fig.plotType = PlotType::Smith;
    fig.smithZ0 = z0;
    fig.xAxis.label = QStringLiteral("Frequency");
    fig.xAxis.unit = QStringLiteral("Hz");

    PlotPaneConfig pane;
    pane.title = fig.title;
    TraceConfig tr;
    tr.id = generateId(QStringLiteral("tr"));
    tr.expression = expression;
    tr.color = defaultTraceColor(0, fig.themePreset, systemPalette);
    pane.traces.push_back(std::move(tr));
    fig.panes.push_back(std::move(pane));
    return fig;
}

PlotFigureConfig PlotFigureConfig::createFftFigure(const simulation::SimulationPlot &plot,
                                                   const QString &expression,
                                                   const QPalette &systemPalette) {
    PlotFigureConfig fig;
    fig.id = generateId(QStringLiteral("fft"));
    fig.title = QStringLiteral("FFT — %1").arg(expression);
    fig.sourcePlotName = plot.plotName;
    fig.plotType = PlotType::Fft;
    fig.xAxis.label = QStringLiteral("Frequency");
    fig.xAxis.unit = QStringLiteral("Hz");
    fig.xAxis.logScale = true;

    PlotPaneConfig pane;
    pane.title = QStringLiteral("FFT Spectrum (Hann)");
    pane.yAxis.label = QStringLiteral("Magnitude");
    pane.yAxis.unit = QStringLiteral("dB");
    TraceConfig tr;
    tr.id = generateId(QStringLiteral("tr"));
    tr.expression = expression;
    tr.color = defaultTraceColor(0, fig.themePreset, systemPalette);
    pane.traces.push_back(std::move(tr));
    fig.panes.push_back(std::move(pane));
    return fig;
}

PlotFigureConfig PlotFigureConfig::createEmptyFigure(PlotType type,
                                                     const QString &sourcePlotName,
                                                     const QPalette &systemPalette,
                                                     const simulation::SimulationPlot *sourcePlot) {
    Q_UNUSED(systemPalette);
    PlotFigureConfig fig;
    fig.id = generateId(QStringLiteral("fig"));
    fig.plotType = type;
    fig.sourcePlotName = sourcePlotName;

    PlotPaneConfig pane;
    pane.sourcePlotName = sourcePlotName;
    switch (type) {
    case PlotType::Polar:
        fig.title = QStringLiteral("Polar Plot");
        fig.xAxis.label = QStringLiteral("Frequency");
        fig.xAxis.unit = QStringLiteral("Hz");
        pane.title = fig.title;
        break;
    case PlotType::Smith:
        fig.title = QStringLiteral("Smith Chart");
        fig.smithZ0 = 50.0;
        fig.xAxis.label = QStringLiteral("Frequency");
        fig.xAxis.unit = QStringLiteral("Hz");
        pane.title = fig.title;
        break;
    case PlotType::Fft:
        fig.title = QStringLiteral("FFT Spectrum");
        fig.xAxis.label = QStringLiteral("Frequency");
        fig.xAxis.unit = QStringLiteral("Hz");
        fig.xAxis.logScale = true;
        pane.title = QStringLiteral("FFT Spectrum (Hann)");
        pane.yAxis.label = QStringLiteral("Magnitude");
        pane.yAxis.unit = QStringLiteral("dB");
        break;
    case PlotType::Cartesian:
    default:
        fig.title = sourcePlotName.isEmpty() ? QStringLiteral("Plot") : sourcePlotName;
        if (sourcePlot && !sourcePlot->vectors.isEmpty()) {
            fig.xAxis.label = sourcePlot->vectors.first().name;
            fig.xAxis.unit = SiFormatter::inferUnitFromType(sourcePlot->vectors.first().type);
        }
        pane.title = fig.title;
        break;
    }

    pane.xAxis = fig.xAxis;
    pane.hasCustomXAxis = true;
    fig.panes.push_back(std::move(pane));
    return fig;
}

PlotFigureConfig PlotFigureConfig::createDefaultForPlot(const simulation::SimulationPlot &plot,
                                                        const QPalette &systemPalette,
                                                        const QStringList &initialExpressions) {
    if (plot.isComplex) {
        QString target = initialExpressions.isEmpty() ? QString() : initialExpressions.first();
        if (target.isEmpty()) {
            // Prefer v(out), otherwise first voltage vector
            if (plot.findVector(QStringLiteral("v(out)"))) {
                target = QStringLiteral("v(out)");
            } else {
                for (int i = 1; i < plot.vectors.size(); ++i) {
                    if (plot.vectors.at(i).name.startsWith(QStringLiteral("v("), Qt::CaseInsensitive)) {
                        target = plot.vectors.at(i).name;
                        break;
                    }
                }
                if (target.isEmpty() && plot.vectors.size() > 1) {
                    target = plot.vectors.at(1).name;
                }
            }
        }
        return createBodeFigure(plot, target.isEmpty() ? QStringLiteral("v(out)") : target,
                                systemPalette);
    }

    PlotFigureConfig fig;
    fig.id = generateId(QStringLiteral("fig"));
    fig.title = plot.plotName.isEmpty() ? QStringLiteral("Plot") : plot.plotName;
    fig.sourcePlotName = plot.plotName;

    if (!plot.vectors.isEmpty()) {
        fig.xAxis.label = plot.vectors.first().name;
        fig.xAxis.unit = SiFormatter::inferUnitFromType(plot.vectors.first().type);
    }

    PlotPaneConfig pane;
    pane.title = fig.title;
    pane.sourcePlotName = plot.plotName;
    pane.xAxis = fig.xAxis;
    pane.hasCustomXAxis = true;
    pane.yAxis.label = QStringLiteral("Voltage");
    pane.yAxis.unit = QStringLiteral("V");

    QStringList exprs = initialExpressions;
    if (exprs.isEmpty()) {
        for (int i = 1; i < plot.vectors.size(); ++i) {
            const auto &v = plot.vectors.at(i);
            if (v.type.compare(QStringLiteral("voltage"), Qt::CaseInsensitive) == 0 &&
                exprs.size() < 4) {
                exprs << v.name;
            }
        }
        if (exprs.isEmpty() && plot.vectors.size() > 1) {
            exprs << plot.vectors.at(1).name;
        }
    }

    for (int i = 0; i < exprs.size(); ++i) {
        TraceConfig tr;
        tr.id = generateId(QStringLiteral("tr"));
        tr.expression = exprs.at(i);
        tr.color = defaultTraceColor(i, fig.themePreset, systemPalette);
        pane.traces.push_back(std::move(tr));
    }

    fig.panes.push_back(std::move(pane));
    return fig;
}

EvaluatedFigure EvaluatedFigure::evaluate(const PlotFigureConfig &config,
                                          const simulation::SimulationPlot *plot,
                                          const simulation::SimulationDataset *dataset,
                                          const QMap<QString, EvaluatedTrace> *extraVars) {
    EvaluatedFigure out;
    out.panes.resize(config.panes.size());
    if (!plot && (!dataset || dataset->plots.isEmpty())) {
        return out;
    }

    auto resolvePanePlot = [&](int paneIdx) -> const simulation::SimulationPlot * {
        const QString srcName = config.effectiveSourcePlotName(paneIdx);
        if (dataset && !srcName.isEmpty()) {
            for (const auto &dp : dataset->plots) {
                if (dp.plotName.compare(srcName, Qt::CaseInsensitive) == 0) {
                    return &dp;
                }
            }
        }
        if (plot) {
            return plot;
        }
        return (dataset && !dataset->plots.isEmpty()) ? &dataset->plots.first() : nullptr;
    };

    for (int p = 0; p < config.panes.size(); ++p) {
        const auto &paneCfg = config.panes.at(p);
        const auto *panePlot = resolvePanePlot(p);
        if (!panePlot) {
            continue;
        }
        const QString xExpr = config.effectiveXExpression(p);
        out.panes[p].traces.reserve(paneCfg.traces.size());
        for (const auto &tr : paneCfg.traces) {
            EvaluatedTrace eval = ExpressionEngine::evaluate(
                *panePlot, tr.expression, xExpr, dataset, extraVars);
            if (config.plotType == PlotType::Fft && eval.valid) {
                eval = FftEngine::computeSpectrum(eval, FftWindow::Hann, true);
            }
            out.panes[p].traces.push_back(std::move(eval));
        }
    }
    return out;
}

} // namespace qucsse::plotting
