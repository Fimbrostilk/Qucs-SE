#include "qucsse/core/netlist_generator.h"
#include "qucsse/core/schematic_document.h"
#include "qucsse/core/schematic_serializer.h"
#include "qucsse/core/symbol_library.h"
#include "qucsse/core/version.h"

#include <QtTest/QtTest>

class CoreTest : public QObject {
    Q_OBJECT

private slots:
    void versionMetadataIsPopulated() {
        QCOMPARE(qucsse::core::applicationName(), QStringLiteral("Qucs-SE"));
        QVERIFY(!qucsse::core::applicationVersion().isEmpty());
    }

    void symbolLibraryLoadsStarterPack() {
        qucsse::core::SymbolLibrary lib;
        QStringList errors;
        const int loaded = lib.loadDefaultSearchPaths(&errors);
        QVERIFY2(errors.isEmpty(), qPrintable(errors.join(QStringLiteral("; "))));
        QVERIFY(loaded >= 7);

        QVERIFY(lib.find(QStringLiteral("circuitikz:R")) != nullptr);
        QVERIFY(lib.find(QStringLiteral("circuitikz:R_eu")) != nullptr);
        QVERIFY(lib.find(QStringLiteral("circuitikz:C")) != nullptr);
        QVERIFY(lib.find(QStringLiteral("circuitikz:L")) != nullptr);
        QVERIFY(lib.find(QStringLiteral("circuitikz:vsource")) != nullptr);
        QVERIFY(lib.find(QStringLiteral("circuitikz:isource")) != nullptr);

        const auto *gnd = lib.find(QStringLiteral("circuitikz:ground"));
        QVERIFY(gnd != nullptr);
        QVERIFY(gnd->isGround);
    }

    void schematicJsonRoundTripPreservesCircuit() {
        const auto original = qucsse::core::SchematicDocument::createStarterRcFilter();
        const QByteArray bytes = qucsse::core::SchematicSerializer::toJsonBytes(original);
        QVERIFY(!bytes.isEmpty());

        QString err;
        const auto restored = qucsse::core::SchematicSerializer::fromJsonBytes(bytes, &err);
        QVERIFY2(restored.has_value(), qPrintable(err));
        QCOMPARE(restored->title(), original.title());
        QCOMPARE(restored->gridStep(), original.gridStep());
        QCOMPARE(restored->components().size(), original.components().size());
        QCOMPARE(restored->components().first().textOffset,
                 original.components().first().textOffset);
        QCOMPARE(restored->components().first().showValue,
                 original.components().first().showValue);
        QCOMPARE(restored->components().first().annotation,
                 original.components().first().annotation);
        QCOMPARE(restored->components().first().waveformBadge,
                 original.components().first().waveformBadge);
        QCOMPARE(restored->wires().size(), original.wires().size());
        QCOMPARE(restored->labels().size(), original.labels().size());
        QCOMPARE(restored->labels().first().textOffset, original.labels().first().textOffset);
        QCOMPARE(restored->spiceDirectives(), original.spiceDirectives());
    }

    void starterRcFilterConnectivityAndNetlist() {
        qucsse::core::SymbolLibrary lib;
        QVERIFY(lib.loadDefaultSearchPaths() >= 7);

        const auto doc = qucsse::core::SchematicDocument::createStarterRcFilter();
        const auto result = qucsse::core::NetlistGenerator::generate(doc, lib);

        QVERIFY2(result.warnings.isEmpty(), qPrintable(result.warnings.join(QStringLiteral("; "))));
        QVERIFY(result.netlist.contains(QStringLiteral("* RC Low-Pass Filter")));
        QVERIFY(result.netlist.contains(QStringLiteral("V1 in 0 DC 0 AC 1 PULSE(0 5 1u 10n 10n 500u 1m)")));
        QVERIFY(result.netlist.contains(QStringLiteral("R1 in out 1k")));
        QVERIFY(result.netlist.contains(QStringLiteral("C1 out 0 100n")));
        QVERIFY(result.netlist.contains(QStringLiteral(".ac dec 20 10 1Meg")));
        QVERIFY(result.netlist.contains(QStringLiteral(".tran 5u 2m")));
        QVERIFY(result.netlist.trimmed().endsWith(QStringLiteral(".end")));
    }

    void detectsMissingGroundWarningAndTJunctions() {
        qucsse::core::SymbolLibrary lib;
        QVERIFY(lib.loadDefaultSearchPaths() >= 7);

        qucsse::core::SchematicDocument doc(QStringLiteral("Voltage Divider T-Junction"));
        // R1 horizontal from (-40, 0) to (40, 0)
        qucsse::core::ComponentInstance r1;
        r1.id = QStringLiteral("c1");
        r1.designator = QStringLiteral("R1");
        r1.symbolId = QStringLiteral("circuitikz:R");
        r1.position = QPointF(0.0, 0.0);
        r1.parameters = {{QStringLiteral("value"), QStringLiteral("10k")}};
        doc.addComponent(std::move(r1));
        // Wire spanning (40, 0) -> (120, 0)
        doc.addWire({QStringLiteral("w1"), QPointF(40.0, 0.0), QPointF(120.0, 0.0)});
        // Label sitting mid-wire at (80, 0) -> must connect via T-junction
        doc.addLabel({QStringLiteral("l1"), QStringLiteral("mid"), QPointF(80.0, 0.0)});

        const auto result = qucsse::core::NetlistGenerator::generate(doc, lib);
        QVERIFY(result.netlist.contains(QStringLiteral("R1 N001 mid 10k")));
        QVERIFY(!result.warnings.isEmpty()); // missing ground warning expected

        // Verify resolveNetAtPoint for direct schematic probing (wire & label)
        QCOMPARE(qucsse::core::NetlistGenerator::resolveNetAtPoint(doc, lib, QPointF(60.0, 0.0)),
                 QStringLiteral("mid"));
        QCOMPARE(qucsse::core::NetlistGenerator::resolveNetAtPoint(doc, lib, QPointF(-40.0, 0.0)),
                 QStringLiteral("N001"));
    }

    void embeddedAndWorkspacePlotsSurviveJsonRoundTrip() {
        auto doc = qucsse::core::SchematicDocument::createStarterRcFilter();
        qucsse::core::EmbeddedPlotInstance ep;
        ep.id = QStringLiteral("eplot-1");
        ep.position = QPointF(200.0, -80.0);
        ep.size = QSizeF(400.0, 280.0);
        ep.figureJson.insert(QStringLiteral("title"), QStringLiteral("Bode — v(out)"));
        doc.addEmbeddedPlot(ep);

        QJsonObject ws;
        ws.insert(QStringLiteral("title"), QStringLiteral("Transient"));
        doc.setWorkspacePlots({ws});

        const QByteArray bytes = qucsse::core::SchematicSerializer::toJsonBytes(doc);
        const auto restored = qucsse::core::SchematicSerializer::fromJsonBytes(bytes);
        QVERIFY(restored.has_value());
        QCOMPARE(restored->embeddedPlots().size(), 1);
        QCOMPARE(restored->embeddedPlots().first().position, QPointF(200.0, -80.0));
        QCOMPARE(restored->embeddedPlots().first().size, QSizeF(400.0, 280.0));
        QCOMPARE(restored->workspacePlots().size(), 1);
    }
};

QTEST_MAIN(CoreTest)
#include "test_core.moc"
