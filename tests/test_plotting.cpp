#include "qucsse/plotting/calculation_engine.h"
#include "qucsse/plotting/expression_engine.h"
#include "qucsse/plotting/fft_engine.h"
#include "qucsse/plotting/plot_exporter.h"
#include "qucsse/plotting/plot_model.h"
#include "qucsse/plotting/plot_renderer.h"
#include "qucsse/plotting/plot_serializer.h"
#include "qucsse/plotting/plot_workspace.h"
#include "qucsse/plotting/si_formatter.h"
#include "qucsse/plotting/trace_measurements.h"

#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPainter>
#include <QPalette>
#include <QTemporaryDir>
#include <QtTest/QtTest>

#include <cmath>
#include <complex>

namespace {

constexpr double kPi = 3.14159265358979323846;

qucsse::simulation::SimulationPlot makeSyntheticRcAcPlot() {
    qucsse::simulation::SimulationPlot plot;
    plot.title = QStringLiteral("Synthetic RC AC");
    plot.plotName = QStringLiteral("AC Analysis");
    plot.isComplex = true;

    qucsse::simulation::SimulationVector freqVec;
    freqVec.name = QStringLiteral("frequency");
    freqVec.type = QStringLiteral("frequency");
    freqVec.isComplex = true;

    qucsse::simulation::SimulationVector vinVec;
    vinVec.name = QStringLiteral("v(in)");
    vinVec.type = QStringLiteral("voltage");
    vinVec.isComplex = true;

    qucsse::simulation::SimulationVector voutVec;
    voutVec.name = QStringLiteral("v(out)");
    voutVec.type = QStringLiteral("voltage");
    voutVec.isComplex = true;

    const double R = 1000.0;
    const double C = 100e-9; // fc = 1 / (2*pi*R*C) ~= 1591.55 Hz

    for (int i = 0; i <= 200; ++i) {
        const double f = std::pow(10.0, 1.0 + 5.0 * (static_cast<double>(i) / 200.0));
        const double w = 2.0 * kPi * f;
        const std::complex<double> H = 1.0 / std::complex<double>(1.0, w * R * C);

        freqVec.complexValues.push_back({f, 0.0});
        vinVec.complexValues.push_back({1.0, 0.0});
        voutVec.complexValues.push_back(H);
    }

    plot.vectors = {freqVec, vinVec, voutVec};
    return plot;
}

qucsse::simulation::SimulationPlot makeSyntheticTransientPlot() {
    qucsse::simulation::SimulationPlot plot;
    plot.title = QStringLiteral("Synthetic Sine Transient");
    plot.plotName = QStringLiteral("Transient Analysis");
    plot.isComplex = false;

    qucsse::simulation::SimulationVector tVec;
    tVec.name = QStringLiteral("time");
    tVec.type = QStringLiteral("time");

    qucsse::simulation::SimulationVector vVec;
    vVec.name = QStringLiteral("v(out)");
    vVec.type = QStringLiteral("voltage");

    qucsse::simulation::SimulationVector vinVec;
    vinVec.name = QStringLiteral("v(in)");
    vinVec.type = QStringLiteral("voltage");

    // 1 full cycle of 1 kHz sine wave with amplitude 2.0 V (RMS = sqrt(2) ~= 1.4142 V)
    const int N = 400;
    for (int i = 0; i <= N; ++i) {
        const double t = 1e-3 * (static_cast<double>(i) / N);
        tVec.realValues.push_back(t);
        vVec.realValues.push_back(2.0 * std::sin(2.0 * kPi * 1000.0 * t));
        vinVec.realValues.push_back(5.0);
    }

    plot.vectors = {tVec, vinVec, vVec};
    return plot;
}

} // namespace

class PlottingTest : public QObject {
    Q_OBJECT

private slots:
    void siFormattingHandlesEngineeringPrefixes() {
        QCOMPARE(qucsse::plotting::SiFormatter::format(1500.0, QStringLiteral("Hz")),
                 QStringLiteral("1.5 kHz"));
        QCOMPARE(qucsse::plotting::SiFormatter::format(100e-9, QStringLiteral("F")),
                 QStringLiteral("100 nF"));
        QCOMPARE(qucsse::plotting::SiFormatter::format(-3.01, QStringLiteral("dB"), 3),
                 QStringLiteral("-3.01 dB"));
        QCOMPARE(qucsse::plotting::SiFormatter::format(0.0, QStringLiteral("V")),
                 QStringLiteral("0 V"));
    }

    void expressionEngineEvaluatesBodeAndCutoff() {
        const auto ac = makeSyntheticRcAcPlot();

        const auto dbTrace =
            qucsse::plotting::ExpressionEngine::evaluate(ac, QStringLiteral("dB(v(out)/v(in))"));
        QVERIFY2(dbTrace.valid, qPrintable(dbTrace.error));
        QVERIFY(dbTrace.isDecibel);
        QCOMPARE(dbTrace.yUnit, QStringLiteral("dB"));

        const auto stats = qucsse::plotting::TraceMeasurements::compute(dbTrace);
        QVERIFY(stats.valid);
        QVERIFY(stats.hasCutoff3dB);
        // Expected fc = 1 / (2*pi*1k*100n) ~= 1591.55 Hz
        QVERIFY2(std::abs(stats.cutoff3dBFreq - 1591.55) < 25.0,
                 qPrintable(QStringLiteral("Unexpected cutoff: %1").arg(stats.cutoff3dBFreq)));

        const auto phTrace =
            qucsse::plotting::ExpressionEngine::evaluate(ac, QStringLiteral("phase(v(out))"));
        QVERIFY2(phTrace.valid, qPrintable(phTrace.error));
        QVERIFY(phTrace.isPhase);
        // Phase goes from ~0 deg at low freq to ~-90 deg at high freq
        QVERIFY(phTrace.y.first() > -2.0);
        QVERIFY(phTrace.y.last() < -88.0);
    }

    void expressionEngineEvaluatesDifferentialAndTransientStats() {
        const auto tran = makeSyntheticTransientPlot();

        const auto diff =
            qucsse::plotting::ExpressionEngine::evaluate(tran, QStringLiteral("v(in,out)"));
        QVERIFY2(diff.valid, qPrintable(diff.error));
        QCOMPARE(diff.y.first(), 5.0);

        const auto sine =
            qucsse::plotting::ExpressionEngine::evaluate(tran, QStringLiteral("v(out)"));
        QVERIFY(sine.valid);
        const auto stats = qucsse::plotting::TraceMeasurements::compute(sine);
        QVERIFY(stats.valid);
        QVERIFY(std::abs(stats.peakToPeak - 4.0) < 0.02);
        QVERIFY(std::abs(stats.rms - std::sqrt(2.0)) < 0.02);
        QVERIFY(std::abs(stats.mean) < 0.02);

        const auto bad =
            qucsse::plotting::ExpressionEngine::evaluate(tran, QStringLiteral("unknown_fn(v(out))"));
        QVERIFY(!bad.valid);
        QVERIFY(!bad.error.isEmpty());
    }

    void rendersBodeAndExportsAllFormats() {
        const auto ac = makeSyntheticRcAcPlot();
        const QPalette pal;
        const auto fig =
            qucsse::plotting::PlotFigureConfig::createBodeFigure(ac, QStringLiteral("v(out)"), pal);
        const auto eval = qucsse::plotting::EvaluatedFigure::evaluate(fig, &ac);
        QCOMPARE(eval.panes.size(), 2);

        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());

        const QString pngPath = tmp.filePath(QStringLiteral("bode.png"));
        const QString pdfPath = tmp.filePath(QStringLiteral("bode.pdf"));
        const QString csvPath = tmp.filePath(QStringLiteral("bode.csv"));

        QString err;
        QVERIFY2(qucsse::plotting::PlotExporter::exportPng(pngPath, fig, eval, pal, QSize(800, 600),
                                                           true, &err),
                 qPrintable(err));
        QVERIFY(QFileInfo(pngPath).size() > 1000);

        QVERIFY2(qucsse::plotting::PlotExporter::exportPdf(pdfPath, fig, eval, pal, true, &err),
                 qPrintable(err));
        QVERIFY(QFileInfo(pdfPath).size() > 1000);

        QVERIFY2(qucsse::plotting::PlotExporter::exportCsv(csvPath, fig, eval, &err),
                 qPrintable(err));
        QVERIFY(QFileInfo(csvPath).size() > 500);

#ifdef QUCSSE_HAVE_QT_SVG
        const QString svgPath = tmp.filePath(QStringLiteral("bode.svg"));
        QVERIFY2(qucsse::plotting::PlotExporter::exportSvg(svgPath, fig, eval, pal, QSize(800, 600),
                                                           true, &err),
                 qPrintable(err));
        QVERIFY(QFileInfo(svgPath).size() > 500);
#endif
    }

    void fftFindsFundamentalFrequencyPeak() {
        const auto tran = makeSyntheticTransientPlot(); // 1 kHz sine wave over 1 ms? Wait: 1 cycle!
        // Build a 10-cycle 2 kHz sine wave for sharp FFT peak resolution
        qucsse::simulation::SimulationPlot multiCycle;
        multiCycle.plotName = QStringLiteral("Transient Analysis");
        qucsse::simulation::SimulationVector tVec;
        tVec.name = QStringLiteral("time");
        tVec.type = QStringLiteral("time");
        qucsse::simulation::SimulationVector vVec;
        vVec.name = QStringLiteral("v(out)");
        vVec.type = QStringLiteral("voltage");
        const int N = 1024;
        for (int i = 0; i <= N; ++i) {
            const double t = 5e-3 * (static_cast<double>(i) / N); // 5 ms -> df = 200 Hz
            tVec.realValues.push_back(t);
            vVec.realValues.push_back(3.0 * std::sin(2.0 * kPi * 2000.0 * t));
        }
        multiCycle.vectors = {tVec, vVec};

        const auto timeTrace =
            qucsse::plotting::ExpressionEngine::evaluate(multiCycle, QStringLiteral("v(out)"));
        QVERIFY(timeTrace.valid);

        const auto fft = qucsse::plotting::FftEngine::computeSpectrum(
            timeTrace, qucsse::plotting::FftWindow::Hann, false, 1024);
        QVERIFY2(fft.valid, qPrintable(fft.error));
        QCOMPARE(fft.xUnit, QStringLiteral("Hz"));

        qsizetype peakIdx = 0;
        double peakVal = -1.0;
        for (qsizetype i = 1; i < fft.y.size(); ++i) {
            if (fft.y.at(i) > peakVal) {
                peakVal = fft.y.at(i);
                peakIdx = i;
            }
        }
        const double peakFreq = fft.x.at(peakIdx);
        QVERIFY2(std::abs(peakFreq - 2000.0) <= 220.0,
                 qPrintable(QStringLiteral("Unexpected FFT peak at %1 Hz").arg(peakFreq)));
        QVERIFY(peakVal > 2.5);
        Q_UNUSED(tran)
    }

    void rendersPolarAndSmithAndSerializesFigure() {
        const auto ac = makeSyntheticRcAcPlot();
        const QPalette pal;

        const auto polarFig = qucsse::plotting::PlotFigureConfig::createPolarFigure(
            ac, QStringLiteral("v(out)"), pal);
        const auto polarEval = qucsse::plotting::EvaluatedFigure::evaluate(polarFig, &ac);
        QImage polarImg(400, 400, QImage::Format_ARGB32);
        QPainter p1(&polarImg);
        const auto l1 = qucsse::plotting::PlotRenderer::render(&p1, QRectF(0, 0, 400, 400),
                                                               polarFig, polarEval, pal);
        QCOMPARE(l1.paneRects.size(), 1);

        const auto smithFig = qucsse::plotting::PlotFigureConfig::createSmithFigure(
            ac, QStringLiteral("v(out)"), pal, 50.0);
        const auto smithEval = qucsse::plotting::EvaluatedFigure::evaluate(smithFig, &ac);
        QImage smithImg(400, 400, QImage::Format_ARGB32);
        QPainter p2(&smithImg);
        const auto l2 = qucsse::plotting::PlotRenderer::render(&p2, QRectF(0, 0, 400, 400),
                                                               smithFig, smithEval, pal);
        QCOMPARE(l2.paneRects.size(), 1);

        // PlotSerializer round-trip
        const QJsonObject json = qucsse::plotting::PlotSerializer::toJson(smithFig);
        const auto restored = qucsse::plotting::PlotSerializer::fromJson(json);
        QVERIFY(restored.has_value());
        QCOMPARE(restored->plotType, qucsse::plotting::PlotType::Smith);
        QCOMPARE(restored->smithZ0, 50.0);
        QCOMPARE(restored->panes.size(), 1);
        QCOMPARE(restored->panes.first().traces.first().expression, QStringLiteral("v(out)"));
    }

    void measurementsMarkersAndManualWorkspace() {
        qucsse::simulation::SimulationDataset ds;

        qucsse::simulation::SimulationPlot ac;
        ac.plotName = QStringLiteral("AC Analysis");
        ac.isComplex = true;
        qucsse::simulation::SimulationVector fVec;
        fVec.name = QStringLiteral("frequency");
        fVec.type = QStringLiteral("frequency");
        fVec.isComplex = true;
        fVec.complexValues = {{5000.0, 0.0}};
        qucsse::simulation::SimulationVector vCh1;
        vCh1.name = QStringLiteral("v(ch1)");
        vCh1.type = QStringLiteral("voltage");
        vCh1.isComplex = true;
        vCh1.complexValues = {{1.0, 0.0}};
        qucsse::simulation::SimulationVector vCh2;
        vCh2.name = QStringLiteral("v(ch2)");
        vCh2.type = QStringLiteral("voltage");
        vCh2.isComplex = true;
        const std::complex<double> targetZ(300.0, -400.0);
        vCh2.complexValues = {(std::complex<double>(1.0, 0.0) / targetZ) * 100.0};
        ac.vectors = {fVec, vCh1, vCh2};

        ds.plots = {makeSyntheticTransientPlot(), ac};
        ds.measurements.push_back(
            {QStringLiteral("meas_v"), false, 2.5, {2.5, 0.0}, QStringLiteral("ngspice")});

        // 1. Simulator measurements seeded into CalculationContext + cross-analysis expression
        const auto ctx = qucsse::plotting::CalculationEngine::buildContext(ds);
        QVERIFY(ctx.variablesByLowerName.contains(QStringLiteral("meas_v")));
        const auto zTr = qucsse::plotting::ExpressionEngine::evaluateInDataset(
            ds, QString(), QStringLiteral("ac.v(ch1) / (ac.v(ch2) / 100)"),
            &ctx.variablesByLowerName);
        QVERIFY2(zTr.valid && zTr.isComplex, qPrintable(zTr.error));
        QVERIFY(std::abs(zTr.complexY.first().real() - 300.0) < 1e-6);
        QVERIFY(std::abs(zTr.complexY.first().imag() + 400.0) < 1e-6);

        // 2. PlotMarker persistence & rendering hitboxes
        const QPalette pal;
        auto fig = qucsse::plotting::PlotFigureConfig::createDefaultForPlot(
            ds.plots.first(), pal, {QStringLiteral("v(out)")});
        qucsse::plotting::PlotMarker mk;
        mk.id = QStringLiteral("mk-1");
        mk.paneIndex = 0;
        mk.traceIndex = 0;
        mk.xValue = 2.5e-4;
        mk.labelOffset = QPointF(30.0, -24.0);
        mk.customLabel = QStringLiteral("Peak");
        fig.markers.push_back(mk);

        const QJsonObject figJson = qucsse::plotting::PlotSerializer::toJson(fig);
        const auto restoredFig = qucsse::plotting::PlotSerializer::fromJson(figJson);
        QVERIFY(restoredFig.has_value());
        QCOMPARE(restoredFig->markers.size(), 1);
        QCOMPARE(restoredFig->markers.first().id, QStringLiteral("mk-1"));
        QCOMPARE(restoredFig->markers.first().customLabel, QStringLiteral("Peak"));

        const auto evalFig = qucsse::plotting::EvaluatedFigure::evaluate(*restoredFig, &ds.plots.first());
        QImage img(500, 320, QImage::Format_ARGB32);
        QPainter p(&img);
        const auto layout = qucsse::plotting::PlotRenderer::render(
            &p, QRectF(0, 0, 500, 320), *restoredFig, evalFig, pal);
        QCOMPARE(layout.markerHits.size(), 1);
        QCOMPARE(layout.markerHits.first().markerId, QStringLiteral("mk-1"));

        // 3. Manual PlotWorkspace: setDataset creates 0 automatic tabs, probeNet returns false with no tabs
        qucsse::plotting::PlotWorkspace ws;
        ws.setDataset(ds);
        QVERIFY(ws.exportWorkspaceFigures().isEmpty());
        QVERIFY(!ws.probeNet(QStringLiteral("out")));

        // 4. Empty figure helper creates 0 traces
        const auto emptyFig = qucsse::plotting::PlotFigureConfig::createEmptyFigure(
            qucsse::plotting::PlotType::Cartesian, ac.plotName, pal, &ac);
        QCOMPARE(emptyFig.panes.size(), 1);
        QVERIFY(emptyFig.panes.first().traces.isEmpty());

        // 5. Independent per-pane Source, X label, X log scale and X range (Transient + AC stacked)
        qucsse::simulation::SimulationDataset multiDs;
        const auto tranPlot = makeSyntheticTransientPlot();
        const auto acSweepPlot = makeSyntheticRcAcPlot();
        multiDs.plots.push_back(tranPlot);
        multiDs.plots.push_back(acSweepPlot);

        qucsse::plotting::PlotFigureConfig stacked =
            qucsse::plotting::PlotFigureConfig::createEmptyFigure(
                qucsse::plotting::PlotType::Cartesian, tranPlot.plotName, pal, &tranPlot);
        stacked.panes[0].title = QStringLiteral("Transient");
        stacked.panes[0].xAxis.label = QStringLiteral("time");
        qucsse::plotting::TraceConfig tTran;
        tTran.id = QStringLiteral("tr-t");
        tTran.expression = QStringLiteral("v(out)");
        tTran.color = QColor(QStringLiteral("#4CC9F0"));
        stacked.panes[0].traces.push_back(tTran);

        qucsse::plotting::PlotPaneConfig acPane;
        acPane.title = QStringLiteral("AC");
        acPane.sourcePlotName = acSweepPlot.plotName;
        acPane.xAxis.label = QStringLiteral("frequency");
        acPane.xAxis.unit = QStringLiteral("Hz");
        acPane.xAxis.logScale = true;
        acPane.hasCustomXAxis = true;
        qucsse::plotting::TraceConfig tAc;
        tAc.id = QStringLiteral("tr-a");
        tAc.expression = QStringLiteral("v(out)");
        tAc.color = QColor(QStringLiteral("#F77F00"));
        acPane.traces.push_back(tAc);
        stacked.panes.push_back(acPane);

        const auto stackedJson = qucsse::plotting::PlotSerializer::toJson(stacked);
        const auto stackedRestored = qucsse::plotting::PlotSerializer::fromJson(stackedJson);
        QVERIFY(stackedRestored.has_value());
        QCOMPARE(stackedRestored->panes.size(), 2);
        QCOMPARE(stackedRestored->effectiveSourcePlotName(0), tranPlot.plotName);
        QCOMPARE(stackedRestored->effectiveSourcePlotName(1), acSweepPlot.plotName);
        QCOMPARE(stackedRestored->effectiveXAxis(0).label, QStringLiteral("time"));
        QCOMPARE(stackedRestored->effectiveXAxis(1).label, QStringLiteral("frequency"));
        QCOMPARE(stackedRestored->effectiveXAxis(0).logScale, false);
        QCOMPARE(stackedRestored->effectiveXAxis(1).logScale, true);

        const auto evalStacked = qucsse::plotting::EvaluatedFigure::evaluate(
            *stackedRestored, &multiDs.plots.at(0), &multiDs);
        QCOMPARE(evalStacked.panes.size(), 2);
        QVERIFY(evalStacked.panes.at(0).traces.first().valid);
        QVERIFY(evalStacked.panes.at(1).traces.first().valid);

        QImage stackedImg(640, 480, QImage::Format_ARGB32);
        QPainter sp(&stackedImg);
        const auto stackedLayout = qucsse::plotting::PlotRenderer::render(
            &sp, QRectF(0, 0, 640, 480), *stackedRestored, evalStacked, pal);
        QCOMPARE(stackedLayout.xRanges.size(), 2);
        QCOMPARE(stackedLayout.xLogs.size(), 2);
        QCOMPARE(stackedLayout.xLogForPane(0), false);
        QCOMPARE(stackedLayout.xLogForPane(1), true);
        QVERIFY(stackedLayout.xMaxForPane(0) < 1.0);    // time in ms
        QVERIFY(stackedLayout.xMaxForPane(1) > 1000.0); // frequency in Hz
    }

    void spiceSuffixesComplexMathInterpolationAndEscaping() {
        // 1. SiFormatter scientific notation (>=1e15 and dB path) must not strip trailing zero in exponent
        const QString big = qucsse::plotting::SiFormatter::format(1.5e20, QString(), 4);
        QVERIFY2(big.contains(QStringLiteral("e+20")) || big.contains(QStringLiteral("E+20")),
                 qPrintable(big));
        const QString bigDb =
            qucsse::plotting::SiFormatter::format(1.5e10, QStringLiteral("dB"), 4);
        QVERIFY2(bigDb.contains(QStringLiteral("e+10")) || bigDb.contains(QStringLiteral("E+10")),
                 qPrintable(bigDb));

        // 2. Unified SPICE SI suffixes (1M = 1e-3, 1Meg = 1e6, 10µ = 1e-5) + v(out, gnd) + complex exp
        const auto tran = makeSyntheticTransientPlot();
        const auto mVal = qucsse::plotting::ExpressionEngine::evaluate(tran, QStringLiteral("1M"));
        const auto megVal =
            qucsse::plotting::ExpressionEngine::evaluate(tran, QStringLiteral("1Meg"));
        const auto microVal =
            qucsse::plotting::ExpressionEngine::evaluate(tran, QStringLiteral("10µ"));
        QVERIFY(mVal.valid && std::abs(mVal.y.first() - 1e-3) < 1e-12);
        QVERIFY(megVal.valid && std::abs(megVal.y.first() - 1e6) < 1e-6);
        QVERIFY(microVal.valid && std::abs(microVal.y.first() - 1e-5) < 1e-12);

        const auto vgnd =
            qucsse::plotting::ExpressionEngine::evaluate(tran, QStringLiteral("v(in, gnd)"));
        QVERIFY2(vgnd.valid, qPrintable(vgnd.error));
        QCOMPARE(vgnd.y.first(), 5.0);

        const auto euler =
            qucsse::plotting::ExpressionEngine::evaluate(tran, QStringLiteral("exp(j*pi)"));
        QVERIFY2(euler.valid && euler.isComplex, qPrintable(euler.error));
        QVERIFY(std::abs(euler.complexY.first().real() + 1.0) < 1e-9);
        QVERIFY(std::abs(euler.complexY.first().imag()) < 1e-9);

        // 3. Linear interpolation in at() and non-uniform trapezoidal mean()
        qucsse::simulation::SimulationPlot nonUni;
        nonUni.plotName = QStringLiteral("Transient Analysis");
        qucsse::simulation::SimulationVector xV{QStringLiteral("time"), QStringLiteral("time"),
                                                false, {0.0, 1.0, 3.0}, {}};
        qucsse::simulation::SimulationVector yV{QStringLiteral("v(a)"), QStringLiteral("voltage"),
                                                false, {0.0, 2.0, 2.0}, {}};
        nonUni.vectors = {xV, yV};
        const auto atMid =
            qucsse::plotting::ExpressionEngine::evaluate(nonUni, QStringLiteral("at(v(a), 0.5)"));
        QVERIFY2(atMid.valid, qPrintable(atMid.error));
        QVERIFY(std::abs(atMid.y.first() - 1.0) < 1e-9);

        // Area under (0,0)-(1,2)-(3,2) is 1 + 4 = 5 over span 3 -> trapezoidal mean = 5/3
        const auto avgTr =
            qucsse::plotting::ExpressionEngine::evaluate(nonUni, QStringLiteral("mean(v(a))"));
        QVERIFY2(avgTr.valid, qPrintable(avgTr.error));
        QVERIFY(std::abs(avgTr.y.first() - (5.0 / 3.0)) < 1e-9);

        // 4. Descending X sweep sampling in TraceMeasurements::sampleAtX
        qucsse::plotting::EvaluatedTrace desc;
        desc.valid = true;
        desc.x = {10.0, 5.0, 0.0};
        desc.y = {20.0, 10.0, 0.0};
        double sampled = 0.0;
        QVERIFY(qucsse::plotting::TraceMeasurements::sampleAtX(desc, 7.5, sampled));
        QVERIFY(std::abs(sampled - 15.0) < 1e-9);
    }
};

QTEST_MAIN(PlottingTest)
#include "test_plotting.moc"
