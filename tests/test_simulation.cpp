#include "qucsse/core/netlist_generator.h"
#include "qucsse/core/schematic_document.h"
#include "qucsse/core/symbol_library.h"
#include "qucsse/simulation/ngspice_backend.h"
#include "qucsse/simulation/ngspice_runner.h"
#include "qucsse/simulation/raw_file_parser.h"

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
};

QTEST_MAIN(SimulationTest)
#include "test_simulation.moc"
