#include "qucsse/core/netlist_generator.h"
#include "qucsse/core/schematic_document.h"
#include "qucsse/core/symbol_library.h"
#include "qucsse/simulation/ngspice_backend.h"
#include "qucsse/simulation/ngspice_runner.h"
#include "qucsse/simulation/raw_file_parser.h"
#include "qucsse/simulation/simulation_engine.h"

#include <QSignalSpy>
#include <QtEndian>
#include <QtTest/QtTest>

#include <cmath>
#include <cstring>

namespace {

void appendLittleEndianDouble(QByteArray &buf, double value) {
    quint64 raw = 0;
    std::memcpy(&raw, &value, sizeof(double));
    raw = qToLittleEndian(raw);
    buf.append(reinterpret_cast<const char *>(&raw), sizeof(quint64));
}

} // namespace

class SimulationTest : public QObject {
    Q_OBJECT

private slots:
    void ngspiceMetadataAndMissingOverride() {
        qucsse::simulation::NgspiceBackend missingBackend(
            QStringLiteral("/definitely/nonexistent/ngspice-binary"));
        QCOMPARE(missingBackend.id(), QStringLiteral("ngspice"));
        QCOMPARE(missingBackend.displayName(), QStringLiteral("NGSpice"));

        const auto info = missingBackend.detect();
        QVERIFY(!info.available);
        QVERIFY(info.executablePath.isEmpty());
    }

    void parsesAsciiRawRealPlot() {
        const QByteArray raw =
            "Title: * ascii test\n"
            "Date: Mon Dec 21 00:00:00 2026\n"
            "Plotname: Transient Analysis\n"
            "Flags: real\n"
            "No. Variables: 2\n"
            "No. Points: 3\n"
            "Variables:\n"
            "\t0\ttime\ttime\n"
            "\t1\tv(out)\tvoltage\n"
            "Values:\n"
            "0\t0.000000e+00\n"
            "\t0.000000e+00\n"
            "\n"
            "1\t1.000000e-03\n"
            "\t2.500000e+00\n"
            "\n"
            "2\t2.000000e-03\n"
            "\t5.000000e+00\n";

        QString err;
        const auto ds = qucsse::simulation::RawFileParser::parseBytes(raw, &err);
        QVERIFY2(ds.has_value(), qPrintable(err));
        QCOMPARE(ds->plots.size(), 1);
        const auto &plot = ds->plots.first();
        QVERIFY(!plot.isComplex);
        QCOMPARE(plot.vectors.size(), 2);

        const auto *vout = plot.findVector(QStringLiteral("v(out)"));
        QVERIFY(vout != nullptr);
        QCOMPARE(vout->pointCount(), 3);
        QCOMPARE(vout->realValues.at(1), 2.5);
        QCOMPARE(vout->maxMagnitude(), 5.0);
    }

    void parsesBinaryRawComplexPlot() {
        QByteArray raw =
            "Title: * binary complex test\n"
            "Date: Mon Dec 21 00:00:00 2026\n"
            "Plotname: AC Analysis\n"
            "Flags: complex\n"
            "No. Variables: 2\n"
            "No. Points: 2\n"
            "Variables:\n"
            "\t0\tfrequency\tfrequency\tgrid=3\n"
            "\t1\tv(out)\tvoltage\n"
            "Binary:\n";

        // Point 0: f=100 Hz, v(out)=1+0j
        appendLittleEndianDouble(raw, 100.0);
        appendLittleEndianDouble(raw, 0.0);
        appendLittleEndianDouble(raw, 1.0);
        appendLittleEndianDouble(raw, 0.0);
        // Point 1: f=1000 Hz, v(out)=0.6-0.8j (|v|=1.0)
        appendLittleEndianDouble(raw, 1000.0);
        appendLittleEndianDouble(raw, 0.0);
        appendLittleEndianDouble(raw, 0.6);
        appendLittleEndianDouble(raw, -0.8);

        QString err;
        const auto ds = qucsse::simulation::RawFileParser::parseBytes(raw, &err);
        QVERIFY2(ds.has_value(), qPrintable(err));
        QCOMPARE(ds->plots.size(), 1);
        const auto &plot = ds->plots.first();
        QVERIFY(plot.isComplex);

        const auto *vout = plot.findVector(QStringLiteral("v(out)"));
        QVERIFY(vout != nullptr);
        QCOMPARE(vout->pointCount(), 2);
        QVERIFY(std::abs(vout->complexValues.at(1).real() - 0.6) < 1e-12);
        QVERIFY(std::abs(vout->complexValues.at(1).imag() + 0.8) < 1e-12);
    }

    void endToEndNgspiceStarterRcFilter() {
        qucsse::simulation::NgspiceRunner runner;
        const auto info = runner.detectBackend();
        if (!info.available) {
            QSKIP("ngspice binary not available in this environment");
        }
        QVERIFY(!info.version.isEmpty());

        qucsse::core::SymbolLibrary lib;
        QVERIFY(lib.loadDefaultSearchPaths() >= 7);

        const auto doc = qucsse::core::SchematicDocument::createStarterRcFilter();
        const auto netRes = qucsse::core::NetlistGenerator::generate(doc, lib);
        QVERIFY(netRes.warnings.isEmpty());

        qRegisterMetaType<qucsse::simulation::SimulationRunResult>(
            "qucsse::simulation::SimulationRunResult");
        QSignalSpy finishedSpy(&runner, &qucsse::simulation::NgspiceRunner::finished);

        runner.runNetlist(netRes.netlist);
        QVERIFY2(finishedSpy.wait(10000), "NGSpice simulation timed out");
        QCOMPARE(finishedSpy.count(), 1);

        const auto result =
            finishedSpy.at(0).at(0).value<qucsse::simulation::SimulationRunResult>();
        QVERIFY2(result.success, qPrintable(result.errorMessage + "\n" + result.logOutput));
        QVERIFY2(result.dataset.plots.size() >= 2,
                 qPrintable(QStringLiteral("Expected both AC and Transient plots, got %1")
                                .arg(result.dataset.plots.size())));

        // Verify AC low-pass attenuation: |v(out)| at 10 Hz (~1.0) > |v(out)| at 1 MHz (< 0.01)
        const qucsse::simulation::SimulationPlot *acPlot = nullptr;
        for (const auto &p : result.dataset.plots) {
            if (p.isComplex) {
                acPlot = &p;
                break;
            }
        }
        QVERIFY(acPlot != nullptr);
        const auto *vout = acPlot->findVector(QStringLiteral("v(out)"));
        QVERIFY(vout != nullptr);
        QVERIFY(vout->pointCount() > 10);
        const double lowFreqMag = std::abs(vout->complexValues.first());
        const double highFreqMag = std::abs(vout->complexValues.last());
        QVERIFY(lowFreqMag > 0.95);
        QVERIFY(highFreqMag < 0.01);
    }

    void endToEndNgspiceOpAmpInvertingAmplifier() {
        qucsse::simulation::NgspiceRunner runner;
        if (!runner.detectBackend().available) {
            QSKIP("ngspice binary not available in this environment");
        }

        qucsse::core::SymbolLibrary lib;
        QVERIFY(lib.loadDefaultSearchPaths() >= 33);

        // Inverting amplifier: Vin = 1V -> R1=1k -> inv(-); Rf=10k from inv(-) to out; (+) -> GND.
        // Expected V(out) = -10V.
        qucsse::core::SchematicDocument doc(QStringLiteral("Inverting Op-Amp"));
        qucsse::core::ComponentInstance vin;
        vin.id = QStringLiteral("v1");
        vin.designator = QStringLiteral("V1");
        vin.symbolId = QStringLiteral("circuitikz:vsource");
        vin.position = QPointF(-160, 40);
        vin.parameters = {{QStringLiteral("value"), QStringLiteral("DC 1")}};
        doc.addComponent(vin); // + at (-160, 0), - at (-160, 80)

        qucsse::core::ComponentInstance g1;
        g1.id = QStringLiteral("g1");
        g1.designator = QStringLiteral("GND1");
        g1.symbolId = QStringLiteral("circuitikz:ground");
        g1.position = QPointF(-160, 80);
        doc.addComponent(g1);

        qucsse::core::ComponentInstance r1;
        r1.id = QStringLiteral("r1");
        r1.designator = QStringLiteral("R1");
        r1.symbolId = QStringLiteral("circuitikz:R");
        r1.position = QPointF(-100, 0); // pins (-140, 0) and (-60, 0)
        r1.parameters = {{QStringLiteral("value"), QStringLiteral("1k")}};
        doc.addComponent(r1);

        qucsse::core::ComponentInstance rf;
        rf.id = QStringLiteral("r2");
        rf.designator = QStringLiteral("R2");
        rf.symbolId = QStringLiteral("circuitikz:R");
        rf.position = QPointF(0, 60); // pins (-40, 60) and (40, 60)
        rf.parameters = {{QStringLiteral("value"), QStringLiteral("10k")}};
        doc.addComponent(rf);

        qucsse::core::ComponentInstance u1;
        u1.id = QStringLiteral("u1");
        u1.designator = QStringLiteral("X1");
        u1.symbolId = QStringLiteral("circuitikz:opamp");
        u1.position = QPointF(0, 0); // + at (-40,-20), - at (-40,20), out at (40,0)
        u1.parameters = {{QStringLiteral("value"), QStringLiteral("QUCSSE_OPAMP_IDEAL")}};
        doc.addComponent(u1);

        qucsse::core::ComponentInstance g2;
        g2.id = QStringLiteral("g2");
        g2.designator = QStringLiteral("GND2");
        g2.symbolId = QStringLiteral("circuitikz:ground");
        g2.position = QPointF(-40, -20);
        doc.addComponent(g2);

        // Wires: V1(+) (-160,0) -> R1(1) (-140,0)
        doc.addWire({QStringLiteral("w1"), QPointF(-160, 0), QPointF(-140, 0)});
        // R1(2) (-60,0) -> (-40,0) -> (-40,20) [opamp -] -> (-40,60) [Rf(1)]
        doc.addWire({QStringLiteral("w2"), QPointF(-60, 0), QPointF(-40, 0)});
        doc.addWire({QStringLiteral("w3"), QPointF(-40, 0), QPointF(-40, 60)});
        // opamp out (40,0) -> Rf(2) (40,60)
        doc.addWire({QStringLiteral("w4"), QPointF(40, 0), QPointF(40, 60)});
        doc.addLabel({QStringLiteral("lout"), QStringLiteral("out"), QPointF(40, 0)});
        doc.setSpiceDirectives({QStringLiteral(".dc V1 0 1 0.5")});

        const auto netRes = qucsse::core::NetlistGenerator::generate(doc, lib);
        QVERIFY2(netRes.warnings.isEmpty(), qPrintable(netRes.warnings.join(QStringLiteral("; "))));
        QVERIFY(netRes.netlist.contains(QStringLiteral(".subckt QUCSSE_OPAMP_IDEAL")));

        qRegisterMetaType<qucsse::simulation::SimulationRunResult>(
            "qucsse::simulation::SimulationRunResult");
        QSignalSpy finishedSpy(&runner, &qucsse::simulation::NgspiceRunner::finished);

        runner.runNetlist(netRes.netlist);
        QVERIFY2(finishedSpy.wait(10000), "NGSpice opamp simulation timed out");
        const auto result =
            finishedSpy.at(0).at(0).value<qucsse::simulation::SimulationRunResult>();
        QVERIFY2(result.success, qPrintable(result.errorMessage + "\n" + result.logOutput));
        QVERIFY(!result.dataset.plots.isEmpty());

        const auto *vout = result.dataset.plots.first().findVector(QStringLiteral("v(out)"));
        QVERIFY(vout != nullptr);
        QVERIFY(!vout->realValues.isEmpty());
        // At Vin=1V (last sweep point), V(out) should be very close to -10.0 V
        QVERIFY2(std::abs(vout->realValues.last() + 10.0) < 0.05,
                 qPrintable(QStringLiteral("Expected -10V, got %1").arg(vout->realValues.last())));
    }

    void acAliasDoesNotMatchDcTransferCharacteristicAndAsciiComplexSpacing() {
        const QByteArray raw =
            "TITLE: * dc + ac test\n"
            "PLOTNAME: DC transfer characteristic\n"
            "FLAGS: real\n"
            "NO. VARIABLES: 2\n"
            "NO. POINTS: 1\n"
            "VARIABLES:\n"
            "\t0\tv-sweep\tvoltage\n"
            "\t1\tv(out)\tvoltage\n"
            "VALUES:\n"
            "0\t1.0\n"
            "\t0.5\n"
            "Title: * ac complex\n"
            "Plotname: AC Analysis\n"
            "Flags: complex\n"
            "No. Variables: 2\n"
            "No. Points: 1\n"
            "Variables:\n"
            "\t0\tfrequency\tfrequency\n"
            "\t1\tv(out)\tvoltage\n"
            "Values:\n"
            "0\t1.000e+03, 0.000e+00\n"
            "\t5.000e-01, -5.000e-01\n";

        QString err;
        const auto ds = qucsse::simulation::RawFileParser::parseBytes(raw, &err);
        QVERIFY2(ds.has_value(), qPrintable(err));
        QCOMPARE(ds->plots.size(), 2);

        const auto *dcPlot = ds->findPlotByAlias(QStringLiteral("dc"));
        const auto *acPlot = ds->findPlotByAlias(QStringLiteral("ac"));
        QVERIFY(dcPlot != nullptr);
        QVERIFY(acPlot != nullptr);
        QCOMPARE(dcPlot->plotName, QStringLiteral("DC transfer characteristic"));
        QCOMPARE(acPlot->plotName, QStringLiteral("AC Analysis"));

        const auto *vout = acPlot->findVector(QStringLiteral("v(out)"));
        QVERIFY(vout != nullptr);
        QCOMPARE(vout->pointCount(), 1);
        QVERIFY(std::abs(vout->complexValues.first().real() - 0.5) < 1e-12);
        QVERIFY(std::abs(vout->complexValues.first().imag() + 0.5) < 1e-12);

        // Unknown CLI engine returns unavailable with its own id instead of NGSpice
        const auto unk =
            qucsse::simulation::SimulationEngineRegistry::detectCliEngine(QStringLiteral("unknown"));
        QVERIFY(!unk.available);
        QCOMPARE(unk.id, QStringLiteral("unknown"));
    }
};

QTEST_MAIN(SimulationTest)
#include "test_simulation.moc"
