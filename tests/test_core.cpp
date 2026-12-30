#include "qucsse/core/netlist_generator.h"
#include "qucsse/core/notebook_document.h"
#include "qucsse/core/notebook_serializer.h"
#include "qucsse/core/schematic_document.h"
#include "qucsse/core/schematic_serializer.h"
#include "qucsse/core/subckt_parser.h"
#include "qucsse/core/symbol_library.h"
#include "qucsse/core/version.h"

#include <QDir>
#include <QFileInfo>
#include <QTemporaryDir>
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
        QCOMPARE(restored->codeBlocks().size(), original.codeBlocks().size());
        QCOMPARE(restored->codeBlocks().first().code, original.codeBlocks().first().code);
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

    void expandedStandardSymbolPackLoadsCleanly() {
        qucsse::core::SymbolLibrary lib;
        QStringList errors;
        const int loaded = lib.loadDefaultSearchPaths(&errors);
        QVERIFY2(errors.isEmpty(), qPrintable(errors.join(QStringLiteral("; "))));
        QVERIFY2(loaded >= 33, qPrintable(QStringLiteral("Expected >= 33 symbols, got %1").arg(loaded)));

        const QStringList requiredIds = {
            QStringLiteral("circuitikz:D"),      QStringLiteral("circuitikz:zD"),
            QStringLiteral("circuitikz:sD"),     QStringLiteral("circuitikz:leD"),
            QStringLiteral("circuitikz:npn"),    QStringLiteral("circuitikz:pnp"),
            QStringLiteral("circuitikz:nmos"),   QStringLiteral("circuitikz:pmos"),
            QStringLiteral("circuitikz:opamp"),  QStringLiteral("circuitikz:opamp_5pin"),
            QStringLiteral("circuitikz:vcvs"),   QStringLiteral("circuitikz:vccs"),
            QStringLiteral("circuitikz:ccvs"),   QStringLiteral("circuitikz:cccs"),
            QStringLiteral("circuitikz:vcc"),    QStringLiteral("circuitikz:vdd"),
            QStringLiteral("circuitikz:vss"),    QStringLiteral("circuitikz:port"),
            QStringLiteral("circuitikz:vswitch"),QStringLiteral("circuitikz:transformer"),
            QStringLiteral("circuitikz:and"),    QStringLiteral("circuitikz:or"),
            QStringLiteral("circuitikz:not"),    QStringLiteral("circuitikz:nand"),
            QStringLiteral("circuitikz:nor"),    QStringLiteral("circuitikz:xor"),
        };
        for (const QString &id : requiredIds) {
            QVERIFY2(lib.find(id) != nullptr, qPrintable(QStringLiteral("Missing symbol: %1").arg(id)));
        }

        QVERIFY(lib.find(QStringLiteral("circuitikz:vcc"))->isPowerRail);
        QVERIFY(!lib.search(QStringLiteral("opamp")).isEmpty());
    }

    void symbolSaveAndReloadRoundTrip() {
        qucsse::core::SymbolLibrary lib;
        QVERIFY(lib.loadDefaultSearchPaths() >= 33);
        const auto *npn = lib.find(QStringLiteral("circuitikz:npn"));
        QVERIFY(npn != nullptr);

        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString path = tmp.filePath(QStringLiteral("custom_npn.sym.json"));

        qucsse::core::SymbolDefinition custom = *npn;
        custom.id = QStringLiteral("custom:npn_test");
        custom.name = QStringLiteral("Custom NPN");
        QString err;
        QVERIFY2(custom.saveToFile(path, &err), qPrintable(err));

        const auto reloaded = qucsse::core::SymbolDefinition::loadFromFile(path, &err);
        QVERIFY2(reloaded.has_value(), qPrintable(err));
        QCOMPARE(reloaded->id, custom.id);
        QCOMPARE(reloaded->pins.size(), custom.pins.size());
        QCOMPARE(reloaded->primitives.size(), custom.primitives.size());
        QCOMPARE(reloaded->spice.defaultModels, custom.spice.defaultModels);

        // Verify extra user path loading in SymbolLibrary
        qucsse::core::SymbolLibrary libWithUser;
        libWithUser.loadAllSearchPaths({tmp.path()});
        QVERIFY(libWithUser.find(QStringLiteral("custom:npn_test")) != nullptr);
    }

    void subcktParserAndSymbolGenerator() {
        const QString spice = QStringLiteral(
            "* Test library\n"
            ".SUBCKT MY_STAGE in_p in_m\n"
            "+ out_p out_m PARAMS: GAIN=15 ROUT=50\n"
            "E1 out_p 0 in_p in_m {GAIN}\n"
            ".ENDS MY_STAGE\n");

        const auto defs = qucsse::core::SubcktParser::parseText(spice);
        QCOMPARE(defs.size(), 1);
        QCOMPARE(defs.first().name, QStringLiteral("MY_STAGE"));
        QCOMPARE(defs.first().pins,
                 (QStringList{QStringLiteral("in_p"), QStringLiteral("in_m"),
                              QStringLiteral("out_p"), QStringLiteral("out_m")}));
        QCOMPARE(defs.first().defaultParams.value(QStringLiteral("GAIN")), QStringLiteral("15"));
        QCOMPARE(defs.first().defaultParams.value(QStringLiteral("ROUT")), QStringLiteral("50"));

        qucsse::core::SubcktSymbolOptions opts;
        opts.embedDefinition = true;
        const auto sym = qucsse::core::SubcktParser::generateSymbol(defs.first(), opts);
        QCOMPARE(sym.id, QStringLiteral("custom:MY_STAGE"));
        QCOMPARE(sym.pins.size(), 4);
        QCOMPARE(sym.spice.prefix, QStringLiteral("X"));
        QVERIFY(sym.spice.lineTemplate.contains(QStringLiteral("{pin:in_p}")));
        QVERIFY(sym.spice.lineTemplate.contains(QStringLiteral("MY_STAGE")));
        QVERIFY(!sym.spice.defaultModels.isEmpty());
    }

    void powerRailsAndDefaultModelsInNetlist() {
        qucsse::core::SymbolLibrary lib;
        QVERIFY(lib.loadDefaultSearchPaths() >= 33);

        qucsse::core::SchematicDocument doc(QStringLiteral("Diode Rail Test"));
        // VCC at (0, 0) connects to diode D1 anode at (0, 0) (D1 centered at (40,0), pins A=(0,0), K=(80,0))
        qucsse::core::ComponentInstance vcc;
        vcc.id = QStringLiteral("p1");
        vcc.designator = QStringLiteral("PWR1");
        vcc.symbolId = QStringLiteral("circuitikz:vcc");
        vcc.position = QPointF(0.0, 0.0);
        vcc.parameters = {{QStringLiteral("value"), QStringLiteral("V5")}};
        doc.addComponent(vcc);

        qucsse::core::ComponentInstance d1;
        d1.id = QStringLiteral("d1");
        d1.designator = QStringLiteral("D1");
        d1.symbolId = QStringLiteral("circuitikz:D");
        d1.position = QPointF(40.0, 0.0);
        d1.parameters = {{QStringLiteral("value"), QStringLiteral("D_STD")}};
        doc.addComponent(d1);

        qucsse::core::ComponentInstance gnd;
        gnd.id = QStringLiteral("g1");
        gnd.designator = QStringLiteral("GND1");
        gnd.symbolId = QStringLiteral("circuitikz:ground");
        gnd.position = QPointF(80.0, 0.0);
        doc.addComponent(gnd);

        const auto net = qucsse::core::NetlistGenerator::generate(doc, lib);
        QVERIFY2(net.warnings.isEmpty(), qPrintable(net.warnings.join(QStringLiteral("; "))));
        QVERIFY(net.netlist.contains(QStringLiteral("D1 V5 0 D_STD")));
        QVERIFY(net.netlist.contains(QStringLiteral(".model D_STD D(")));
    }

    void codeBlocksOrderingEnabledToggleAndLegacyMigration() {
        qucsse::core::SymbolLibrary lib;
        QVERIFY(lib.loadDefaultSearchPaths() >= 33);

        // 1. Legacy .qse.json with only `directives` auto-migrates into a visible CodeBlockInstance
        const QByteArray legacyJson = R"({
            "schemaVersion": 1,
            "title": "Legacy Circuit",
            "gridStep": 20,
            "components": [],
            "wires": [],
            "labels": [],
            "directives": [".ac dec 10 1 1Meg", ".tran 1u 1m"]
        })";
        QString err;
        const auto migrated = qucsse::core::SchematicSerializer::fromJsonBytes(legacyJson, &err);
        QVERIFY2(migrated.has_value(), qPrintable(err));
        QCOMPARE(migrated->codeBlocks().size(), 1);
        QVERIFY(migrated->codeBlocks().first().showCode);
        QVERIFY(migrated->codeBlocks().first().enabled);
        QVERIFY(migrated->codeBlocks().first().code.contains(QStringLiteral(".ac dec 10 1 1Meg")));
        QVERIFY(migrated->spiceDirectives().isEmpty());

        // 2. Header/Footer ordering + disabled block exclusion + round-trip
        auto doc = qucsse::core::SchematicDocument::createStarterRcFilter();
        doc.clearCodeBlocks();

        qucsse::core::CodeBlockInstance hdr;
        hdr.id = QStringLiteral("cb-hdr");
        hdr.title = QStringLiteral("Params");
        hdr.code = QStringLiteral(".param RVAL=1k");
        hdr.placement = qucsse::core::CodeBlockPlacement::Header;
        hdr.order = 0;
        hdr.showCode = false;
        doc.addCodeBlock(hdr);

        qucsse::core::CodeBlockInstance ftr2;
        ftr2.id = QStringLiteral("cb-ftr2");
        ftr2.title = QStringLiteral("Tran");
        ftr2.code = QStringLiteral(".tran 1u 1m");
        ftr2.placement = qucsse::core::CodeBlockPlacement::Footer;
        ftr2.order = 10;
        doc.addCodeBlock(ftr2);

        qucsse::core::CodeBlockInstance ftr1;
        ftr1.id = QStringLiteral("cb-ftr1");
        ftr1.title = QStringLiteral("AC");
        ftr1.code = QStringLiteral(".ac dec 10 10 1Meg");
        ftr1.placement = qucsse::core::CodeBlockPlacement::Footer;
        ftr1.order = 1;
        doc.addCodeBlock(ftr1);

        qucsse::core::CodeBlockInstance disabled;
        disabled.id = QStringLiteral("cb-off");
        disabled.title = QStringLiteral("Disabled");
        disabled.code = QStringLiteral(".op");
        disabled.enabled = false;
        doc.addCodeBlock(disabled);

        const QByteArray saved = qucsse::core::SchematicSerializer::toJsonBytes(doc);
        const auto reloaded = qucsse::core::SchematicSerializer::fromJsonBytes(saved, &err);
        QVERIFY2(reloaded.has_value(), qPrintable(err));
        QCOMPARE(reloaded->codeBlocks().size(), 4);
        QCOMPARE(reloaded->findCodeBlock(QStringLiteral("cb-hdr"))->showCode, false);
        QCOMPARE(reloaded->findCodeBlock(QStringLiteral("cb-hdr"))->placement,
                 qucsse::core::CodeBlockPlacement::Header);
        QCOMPARE(reloaded->findCodeBlock(QStringLiteral("cb-off"))->enabled, false);

        const auto net = qucsse::core::NetlistGenerator::generate(*reloaded, lib);
        const qsizetype idxParam = net.netlist.indexOf(QStringLiteral(".param RVAL=1k"));
        const qsizetype idxR1 = net.netlist.indexOf(QStringLiteral("R1 in out 1k"));
        const qsizetype idxAc = net.netlist.indexOf(QStringLiteral(".ac dec 10 10 1Meg"));
        const qsizetype idxTran = net.netlist.indexOf(QStringLiteral(".tran 1u 1m"));
        QVERIFY(idxParam >= 0 && idxR1 > idxParam);
        QVERIFY(idxAc > idxR1 && idxTran > idxAc);
        QVERIFY(!net.netlist.contains(QStringLiteral(".op")));
    }

    void legacyEquationsAndResultTablesMigrateCleanlyAndDisplaySizeRoundTrips() {
        qucsse::core::SymbolLibrary lib;
        QVERIFY(lib.loadDefaultSearchPaths() >= 33);

        // 1. Legacy .qse.json with `equations` code block & `resultTables` migrates cleanly
        const QByteArray legacyJson = R"JSON({
            "schemaVersion": 1,
            "title": "Legacy Circuit",
            "gridStep": 20,
            "components": [],
            "wires": [],
            "labels": [],
            "codeBlocks": [
                {
                    "id": "eq-1",
                    "title": "Equations",
                    "kind": "equations",
                    "code": "I_tot = ac.v(ch2)/100\nZ = ac.v(ch1)/I_tot",
                    "x": 100,
                    "y": 40
                }
            ],
            "resultTables": [
                {
                    "id": "tbl-1",
                    "title": "Impedance",
                    "x": 180,
                    "y": 40,
                    "width": 360,
                    "height": 150,
                    "defaultAnalysis": "ac",
                    "complexFormat": "both",
                    "precision": 4,
                    "rows": [
                        { "label": "Z", "expression": "v(out)", "unit": "Ω" }
                    ]
                }
            ]
        })JSON";

        QString err;
        const auto migrated = qucsse::core::SchematicSerializer::fromJsonBytes(legacyJson, &err);
        QVERIFY2(migrated.has_value(), qPrintable(err));
        QCOMPARE(migrated->codeBlocks().size(), 1);
        QCOMPARE(migrated->codeBlocks().first().kind, QStringLiteral("spice_code"));
        QVERIFY(migrated->codeBlocks().first().code.contains(QStringLiteral("* I_tot = ac.v(ch2)/100")));
        QCOMPARE(migrated->symbolicCards().size(), 1);
        QCOMPARE(migrated->symbolicCards().first().analysisType, QStringLiteral("live_vars"));
        QCOMPARE(migrated->symbolicCards().first().title, QStringLiteral("Impedance"));
        QCOMPARE(migrated->symbolicCards().first().size, QSizeF(360.0, 150.0));
        QVERIFY(migrated->symbolicCards().first().variablesText.contains(QStringLiteral("Z = ac.v(out)")));

        // 2. Unified `live_raw` Results Display & explicit user size round-trip
        auto doc = qucsse::core::SchematicDocument::createStarterRcFilter();
        qucsse::core::SymbolicCardInstance rawCard;
        rawCard.id = QStringLiteral("raw-1");
        rawCard.title = QStringLiteral("Raw Output");
        rawCard.analysisType = QStringLiteral("live_raw");
        rawCard.targetFilter = QStringLiteral("z_eq");
        rawCard.size = QSizeF(420.0, 210.0);
        rawCard.position = QPointF(160.0, 100.0);
        doc.addSymbolicCard(rawCard);

        const QByteArray bytes = qucsse::core::SchematicSerializer::toJsonBytes(doc);
        const auto restored = qucsse::core::SchematicSerializer::fromJsonBytes(bytes, &err);
        QVERIFY2(restored.has_value(), qPrintable(err));
        const auto *restoredCard = restored->findSymbolicCard(QStringLiteral("raw-1"));
        QVERIFY(restoredCard != nullptr);
        QVERIFY(restoredCard->isRawDisplay());
        QVERIFY(restoredCard->isLiveDisplay());
        QCOMPARE(restoredCard->targetFilter, QStringLiteral("z_eq"));
        QCOMPARE(restoredCard->size, QSizeF(420.0, 210.0));
    }

    void symbolicCardRoundTripsWithCompressedSvgCache() {
        auto doc = qucsse::core::SchematicDocument::createStarterRcFilter();
        qucsse::core::SymbolicCardInstance sc;
        sc.id = QStringLiteral("sym-1");
        sc.title = QStringLiteral("Impedance Z(a, b)");
        sc.analysisType = QStringLiteral("impedance");
        sc.nodePos = QStringLiteral("in");
        sc.nodeNeg = QStringLiteral("0");
        sc.symbolicValues = false;
        sc.omegaValue = QStringLiteral("4");
        sc.omegaUnit = QStringLiteral("rad/s");
        sc.summaryText = QStringLiteral("Z(in, 0)(s) = 2 + 8/(3*s)");
        sc.latex = QStringLiteral("Z(s) = 2 + \\frac{8}{3 s}");
        sc.cachedSvg = QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg'><path d='M0 0L10 10'/></svg>");
        sc.position = QPointF(220.0, -40.0);
        doc.addSymbolicCard(sc);

        QString err;
        const QByteArray bytes = qucsse::core::SchematicSerializer::toJsonBytes(doc);
        // Stored compressed (cachedSvgZ), not raw XML
        QVERIFY(bytes.contains("cachedSvgZ"));
        QVERIFY(!bytes.contains("<svg xmlns="));
        const auto restored = qucsse::core::SchematicSerializer::fromJsonBytes(bytes, &err);
        QVERIFY2(restored.has_value(), qPrintable(err));
        QCOMPARE(restored->symbolicCards().size(), 1);
        const auto &r = restored->symbolicCards().first();
        QCOMPARE(r.title, QStringLiteral("Impedance Z(a, b)"));
        QCOMPARE(r.omegaValue, QStringLiteral("4"));
        QCOMPARE(r.omegaUnit, QStringLiteral("rad/s"));
        QCOMPARE(r.symbolicValues, false);
        QCOMPARE(r.summaryText, sc.summaryText);
        QCOMPARE(r.cachedSvg, sc.cachedSvg);
        QVERIFY(r.hasFreshCachedSvg());
    }

    void liveDisplayAndTexBlockRoundTrip() {
        auto doc = qucsse::core::SchematicDocument::createStarterRcFilter();

        qucsse::core::SymbolicCardInstance liveVars;
        liveVars.id = QStringLiteral("sym-live-vars");
        liveVars.title = QStringLiteral("Variables");
        liveVars.analysisType = QStringLiteral("live_vars");
        liveVars.variablesText = QStringLiteral("Z\nH = V_out / V_in");
        liveVars.complexFormat = qucsse::core::ComplexFormat::Polar;
        liveVars.precision = 5;
        liveVars.position = QPointF(100.0, 40.0);
        doc.addSymbolicCard(liveVars);

        qucsse::core::SymbolicCardInstance liveDraw;
        liveDraw.id = QStringLiteral("sym-live-draw");
        liveDraw.title = QStringLiteral("s-Model");
        liveDraw.analysisType = QStringLiteral("live_draw");
        liveDraw.targetFilter = QStringLiteral("s-Domain Model");
        liveDraw.position = QPointF(100.0, 200.0);
        doc.addSymbolicCard(liveDraw);

        qucsse::core::SymbolicCardInstance texBlock;
        texBlock.id = QStringLiteral("sym-tex");
        texBlock.title = QStringLiteral("TeX");
        texBlock.analysisType = QStringLiteral("tex_block");
        texBlock.texCode = QStringLiteral("Z(j\\omega) = R + \\frac{1}{j\\omega C}");
        texBlock.texAdvancedMode = true;
        texBlock.texPreamble = QStringLiteral("\\usepackage{amsmath,amssymb}\n\\newcommand{\\jw}{\\mathrm{j}\\omega}");
        texBlock.showFrame = false;
        texBlock.cachedSvg = QStringLiteral("<svg>precompiled-tutorial-svg</svg>");
        texBlock.cachedSvgHash = texBlock.computeSourceHash();
        texBlock.runtimeStatus = QStringLiteral("transient-error");
        texBlock.position = QPointF(240.0, 40.0);
        doc.addSymbolicCard(texBlock);

        QString err;
        const QByteArray bytes = qucsse::core::SchematicSerializer::toJsonBytes(doc);
        QVERIFY(!bytes.contains("transient-error"));
        QVERIFY(bytes.contains("cachedSvgZ"));

        const auto restored = qucsse::core::SchematicSerializer::fromJsonBytes(bytes, &err);
        QVERIFY2(restored.has_value(), qPrintable(err));
        QCOMPARE(restored->symbolicCards().size(), 3);

        const auto *rVars = restored->findSymbolicCard(QStringLiteral("sym-live-vars"));
        QVERIFY(rVars != nullptr);
        QVERIFY(rVars->isLiveDisplay());
        QVERIFY(!rVars->isTexBlock());
        QCOMPARE(rVars->variablesText, liveVars.variablesText);
        QCOMPARE(rVars->complexFormat, qucsse::core::ComplexFormat::Polar);
        QCOMPARE(rVars->precision, 5);

        const auto *rDraw = restored->findSymbolicCard(QStringLiteral("sym-live-draw"));
        QVERIFY(rDraw != nullptr);
        QVERIFY(rDraw->isLiveDisplay());
        QCOMPARE(rDraw->targetFilter, QStringLiteral("s-Domain Model"));

        const auto *rTex = restored->findSymbolicCard(QStringLiteral("sym-tex"));
        QVERIFY(rTex != nullptr);
        QVERIFY(rTex->isTexBlock());
        QVERIFY(!rTex->isLiveDisplay());
        QCOMPARE(rTex->texCode, texBlock.texCode);
        QCOMPARE(rTex->texAdvancedMode, true);
        QCOMPARE(rTex->texPreamble, texBlock.texPreamble);
        QCOMPARE(rTex->showFrame, false);
        QCOMPARE(rTex->cachedSvg, texBlock.cachedSvg);
        QVERIFY(rTex->hasFreshCachedSvg());
        auto modifiedTex = *rTex;
        modifiedTex.texCode += QStringLiteral(" + 1");
        QVERIFY(!modifiedTex.hasFreshCachedSvg());
        QVERIFY(rTex->runtimeStatus.isEmpty());
    }

    void bundledBilingualTutorialsHaveFreshCompressedSvgs() {
        const QStringList langs = {QStringLiteral("es"), QStringLiteral("en")};
        const QStringList files = {
            QStringLiteral("01_welcome_setup.qse.json"),
            QStringLiteral("02_ngspice_rc_filter.qse.json"),
            QStringLiteral("03_ngspice_impedance_calc.qse.json"),
            QStringLiteral("04_lcapy_impedance_diagrams.qse.json"),
            QStringLiteral("05_lcapy_transfer_thevenin.qse.json"),
        };

        const QDir examplesDir(QStringLiteral(QUCSSE_SOURCE_EXAMPLES_DIR));
        for (const QString &lang : langs) {
            for (const QString &fname : files) {
                const QString path =
                    examplesDir.filePath(QStringLiteral("tutorials/%1/%2").arg(lang, fname));
                QVERIFY2(QFileInfo::exists(path), qPrintable(path));
                QString err;
                const auto doc = qucsse::core::SchematicSerializer::loadFromFile(path, &err);
                QVERIFY2(doc.has_value(), qPrintable(err));
                QVERIFY(!doc->components().isEmpty());
                int texCount = 0;
                for (const auto &sc : doc->symbolicCards()) {
                    if (sc.isTexBlock()) {
                        ++texCount;
                        QVERIFY2(sc.hasFreshCachedSvg(),
                                 qPrintable(QStringLiteral("Stale/missing TeX SVG in %1 / %2")
                                                .arg(path, sc.id)));
                        QVERIFY(sc.cachedSvg.contains(QStringLiteral("<svg")));
                        QVERIFY(sc.cachedSvg.contains(QStringLiteral("qucsse-fg:")));
                    } else if (doc->simulationEngine() == QStringLiteral("lcapy") &&
                               sc.isLiveDisplay()) {
                        QVERIFY2(sc.hasFreshCachedSvg(),
                                 qPrintable(QStringLiteral("Stale/missing Lcapy SVG in %1 / %2")
                                                .arg(path, sc.id)));
                        QVERIFY(sc.cachedSvg.contains(QStringLiteral("<svg")));
                    }
                }
                QVERIFY2(texCount >= 1, qPrintable(path));
            }
        }
    }

    void multiEngineDocumentFieldCompatibilityAndDialects() {
        qucsse::core::SymbolLibrary lib;
        QVERIFY(lib.loadDefaultSearchPaths() >= 33);

        // Compatibility filter: resistor & opamp OK in Lcapy, diode & NPN excluded
        const auto *rSym = lib.find(QStringLiteral("circuitikz:R"));
        const auto *opSym = lib.find(QStringLiteral("circuitikz:opamp"));
        const auto *dSym = lib.find(QStringLiteral("circuitikz:D"));
        const auto *qSym = lib.find(QStringLiteral("circuitikz:npn"));
        QVERIFY(rSym && opSym && dSym && qSym);
        QVERIFY(qucsse::core::NetlistGenerator::isSymbolCompatibleWithEngine(*rSym, QStringLiteral("lcapy")));
        QVERIFY(qucsse::core::NetlistGenerator::isSymbolCompatibleWithEngine(*opSym, QStringLiteral("lcapy")));
        QVERIFY(!qucsse::core::NetlistGenerator::isSymbolCompatibleWithEngine(*dSym, QStringLiteral("lcapy")));
        QVERIFY(!qucsse::core::NetlistGenerator::isSymbolCompatibleWithEngine(*qSym, QStringLiteral("lcapy")));
        QVERIFY(qucsse::core::NetlistGenerator::isSymbolCompatibleWithEngine(*qSym, QStringLiteral("ngspice")));

        // Engine round-trip + lcapy_code skipped in SPICE + Xyce .PRINT emission
        auto doc = qucsse::core::SchematicDocument::createStarterRcFilter();
        doc.setSimulationEngine(QStringLiteral("xyce"));
        qucsse::core::CodeBlockInstance lc;
        lc.id = QStringLiteral("lc-1");
        lc.title = QStringLiteral("Impedance");
        lc.kind = QStringLiteral("lcapy_code");
        lc.code = QStringLiteral("Z = cct_z('in', 0)");
        doc.addCodeBlock(lc);

        QString err;
        const QByteArray bytes = qucsse::core::SchematicSerializer::toJsonBytes(doc);
        const auto restored = qucsse::core::SchematicSerializer::fromJsonBytes(bytes, &err);
        QVERIFY2(restored.has_value(), qPrintable(err));
        QCOMPARE(restored->simulationEngine(), QStringLiteral("xyce"));

        const auto xyceNet = qucsse::core::NetlistGenerator::generate(
            *restored, lib, qucsse::core::NetlistDialect::Xyce);
        QVERIFY(!xyceNet.netlist.contains(QStringLiteral("cct_z")));
        QVERIFY(xyceNet.netlist.contains(QStringLiteral(".PRINT TRAN FORMAT=RAW")));
        QVERIFY(xyceNet.netlist.contains(QStringLiteral(".PRINT AC FORMAT=RAW")));
    }

    void notebookIpynbRoundTripStripOutputsAndSchematicLink() {
        // 1. Companion notebookPath persists in .qse.json
        auto sch = qucsse::core::SchematicDocument::createStarterRcFilter();
        sch.setNotebookPath(QStringLiteral("analysis/rc_sweep.ipynb"));
        QString err;
        const auto schRestored = qucsse::core::SchematicSerializer::fromJsonBytes(
            qucsse::core::SchematicSerializer::toJsonBytes(sch), &err);
        QVERIFY2(schRestored.has_value(), qPrintable(err));
        QCOMPARE(schRestored->notebookPath(), QStringLiteral("analysis/rc_sweep.ipynb"));

        // 2. nbformat v4 round-trip with rich outputs + stripOutputs mode
        auto nb = qucsse::core::NotebookDocument::createDefault(QStringLiteral("RC Filter"));
        QCOMPARE(nb.cells.size(), 2);
        qucsse::core::NotebookOutput streamOut;
        streamOut.outputType = QStringLiteral("stream");
        streamOut.streamName = QStringLiteral("stdout");
        streamOut.text = QStringLiteral("fc = 1591.5 Hz\n");
        nb.cells[1].executionCount = 3;
        nb.cells[1].outputs.push_back(streamOut);

        qucsse::core::NotebookOutput richOut;
        richOut.outputType = QStringLiteral("display_data");
        richOut.mimeData.insert(QStringLiteral("text/plain"), QStringLiteral("1/(1 + s*R*C)"));
        richOut.mimeData.insert(QStringLiteral("text/latex"), QStringLiteral("$$\\frac{1}{1+sRC}$$"));
        richOut.mimeData.insert(QStringLiteral("image/png"), QStringLiteral("iVBORw0KGgo="));
        nb.cells[1].outputs.push_back(richOut);

        const QByteArray fullBytes = qucsse::core::NotebookSerializer::toJsonBytes(nb, false);
        const auto fullLoaded = qucsse::core::NotebookSerializer::fromJsonBytes(fullBytes, &err);
        QVERIFY2(fullLoaded.has_value(), qPrintable(err));
        QCOMPARE(fullLoaded->cells.size(), 2);
        QCOMPARE(fullLoaded->cells.at(1).executionCount, 3);
        QCOMPARE(fullLoaded->cells.at(1).outputs.size(), 2);
        QCOMPARE(fullLoaded->cells.at(1).outputs.at(0).text, QStringLiteral("fc = 1591.5 Hz\n"));
        QCOMPARE(fullLoaded->cells.at(1).outputs.at(1).mimeData.value(QStringLiteral("image/png")),
                 QStringLiteral("iVBORw0KGgo="));

        // Git-clean mode strips outputs and resets execution_count
        const QByteArray strippedBytes = qucsse::core::NotebookSerializer::toJsonBytes(nb, true);
        const auto strippedLoaded =
            qucsse::core::NotebookSerializer::fromJsonBytes(strippedBytes, &err);
        QVERIFY2(strippedLoaded.has_value(), qPrintable(err));
        QCOMPARE(strippedLoaded->cells.at(1).executionCount, -1);
        QVERIFY(strippedLoaded->cells.at(1).outputs.isEmpty());

        // execute_result, error, raw cell, string-vs-array source, <4 rejection, LF save
        const QByteArray mixedNb = R"({
            "nbformat": 4, "nbformat_minor": 5, "metadata": {},
            "cells": [
                {"cell_type": "raw", "id": "r1", "metadata": {}, "source": "raw string"},
                {"cell_type": "code", "id": "c1", "metadata": {}, "execution_count": 2,
                 "source": ["a = 1\n", "a\n"],
                 "outputs": [
                     {"output_type": "execute_result", "execution_count": 2,
                      "data": {"text/plain": "1"}, "metadata": {}},
                     {"output_type": "error", "ename": "ValueError", "evalue": "bad",
                      "traceback": ["line1", "line2"]}
                 ]}
            ]
        })";
        const auto parsedMixed = qucsse::core::NotebookSerializer::fromJsonBytes(mixedNb, &err);
        QVERIFY2(parsedMixed.has_value(), qPrintable(err));
        QCOMPARE(parsedMixed->cells.size(), 2);
        QCOMPARE(parsedMixed->cells.at(0).cellType, qucsse::core::NotebookCellType::Raw);
        QCOMPARE(parsedMixed->cells.at(0).source, QStringLiteral("raw string"));
        QCOMPARE(parsedMixed->cells.at(1).outputs.size(), 2);
        QCOMPARE(parsedMixed->cells.at(1).outputs.at(0).outputType, QStringLiteral("execute_result"));
        QCOMPARE(parsedMixed->cells.at(1).outputs.at(1).errorName, QStringLiteral("ValueError"));

        const QByteArray oldNb = R"({"nbformat": 3, "cells": []})";
        QVERIFY(!qucsse::core::NotebookSerializer::fromJsonBytes(oldNb, &err).has_value());

        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString savedPath = tmp.filePath(QStringLiteral("sub/lf_test.ipynb"));
        QVERIFY2(qucsse::core::NotebookSerializer::saveToFile(savedPath, *parsedMixed, false, &err),
                 qPrintable(err));
        QFile f(savedPath);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray diskBytes = f.readAll();
        QVERIFY(!diskBytes.contains('\r'));
    }

    void netlistGeneratorEdgeCasesAndSubcktNesting() {
        qucsse::core::SymbolLibrary lib;
        QVERIFY(lib.loadDefaultSearchPaths() >= 33);

        // 1. N001 user label collision, case-insensitive global labels, no double .end, Xyce comment
        qucsse::core::SchematicDocument doc(QStringLiteral("Edge Cases"));
        qucsse::core::ComponentInstance r1;
        r1.id = QStringLiteral("r1");
        r1.designator = QStringLiteral("R1");
        r1.symbolId = QStringLiteral("circuitikz:R");
        r1.position = QPointF(0, 0); // pins (-40, 0) and (40, 0)
        r1.parameters = {{QStringLiteral("value"), QStringLiteral("1k")}};
        doc.addComponent(r1);

        qucsse::core::ComponentInstance r2;
        r2.id = QStringLiteral("r2");
        r2.designator = QStringLiteral("R2");
        r2.symbolId = QStringLiteral("circuitikz:R");
        r2.position = QPointF(200, 0); // pins (160, 0) and (240, 0)
        r2.parameters = {{QStringLiteral("value"), QStringLiteral("2k")}};
        doc.addComponent(r2);

        // User explicitly labels (-40,0) as N001 -> unnamed net (40,0) must skip N001 and become N002!
        doc.addLabel({QStringLiteral("l1"), QStringLiteral("N001"), QPointF(-40, 0)});
        // Case-insensitive global labels: 'Vin' at (160,0) and 'vin' at (240,0) must merge
        doc.addLabel({QStringLiteral("l2"), QStringLiteral("Vin"), QPointF(160, 0)});
        doc.addLabel({QStringLiteral("l3"), QStringLiteral("vin"), QPointF(240, 0)});

        qucsse::core::CodeBlockInstance cb;
        cb.id = QStringLiteral("cb1");
        cb.code = QStringLiteral("* .tran 1u 1m\n.op\n.end");
        doc.addCodeBlock(cb);

        const auto xyce =
            qucsse::core::NetlistGenerator::generate(doc, lib, qucsse::core::NetlistDialect::Xyce);
        QVERIFY(xyce.netlist.contains(QStringLiteral("R1 N001 N002 1k")));
        QVERIFY(!xyce.netlist.contains(QStringLiteral(".PRINT TRAN")));
        QCOMPARE(xyce.netlist.count(QStringLiteral(".end"), Qt::CaseInsensitive), 1);
        // R2 pins both merged onto same net ('Vin' or 'vin')
        QVERIFY(xyce.netlist.contains(QStringLiteral("R2 Vin Vin 2k")) ||
                xyce.netlist.contains(QStringLiteral("R2 vin vin 2k")));

        // 2. Nested .subckt, mixed quotes, and spaces around '=' in PARAMS:
        const QString nested = QStringLiteral(
            ".subckt OUTER a b PARAMS: gain = 10 ; inline comment 'ok'\n"
            ".subckt INNER x y\n"
            "R1 x y 1k\n"
            ".ends INNER\n"
            "X1 a b INNER\n"
            ".ends OUTER\n");
        const auto defs = qucsse::core::SubcktParser::parseText(nested);
        QCOMPARE(defs.size(), 1);
        QCOMPARE(defs.first().name, QStringLiteral("OUTER"));
        QCOMPARE(defs.first().defaultParams.value(QStringLiteral("gain")), QStringLiteral("10"));
        QVERIFY(defs.first().rawText.contains(QStringLiteral(".ends OUTER")));
    }
};

QTEST_MAIN(CoreTest)
#include "test_core.moc"
