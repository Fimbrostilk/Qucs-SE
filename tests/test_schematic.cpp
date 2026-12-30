#include "qucsse/core/schematic_document.h"
#include "qucsse/core/symbol_library.h"
#include "qucsse/plotting/plot_model.h"
#include "qucsse/plotting/plot_serializer.h"
#include "qucsse/schematic/schematic_canvas.h"
#include "qucsse/simulation/simulation_dataset.h"

#include <QPalette>
#include <QtTest/QtTest>

using namespace qucsse::core;
using namespace qucsse::plotting;
using namespace qucsse::schematic;
using namespace qucsse::simulation;

namespace {

SimulationDataset makeSimpleTransientDataset() {
    SimulationPlot plot;
    plot.plotName = QStringLiteral("Transient Analysis");
    plot.isComplex = false;

    SimulationVector tVec{QStringLiteral("time"), QStringLiteral("time"), false, {0.0, 1e-3, 2e-3}, {}};
    SimulationVector vVec{QStringLiteral("v(out)"), QStringLiteral("voltage"), false, {0.0, 2.5, 5.0}, {}};
    plot.vectors = {tVec, vVec};

    SimulationDataset ds;
    ds.plots = {plot};
    ds.measurements.push_back(
        {QStringLiteral("vmax"), false, 5.0, {5.0, 0.0}, QStringLiteral("ngspice")});
    return ds;
}

} // namespace

class TestSchematic : public QObject {
    Q_OBJECT

private slots:
    void setDocumentClearsStaleDataset() {
        SymbolLibrary lib;
        QVERIFY(lib.loadDefaultSearchPaths() >= 7);

        SchematicCanvas canvas;
        canvas.setSymbolLibrary(&lib);
        canvas.setDocument(SchematicDocument::createStarterRcFilter());
        canvas.setSimulationDataset(makeSimpleTransientDataset());
        QVERIFY(!canvas.simulationDataset().isEmpty());

        canvas.setDocument(SchematicDocument(QStringLiteral("Fresh Circuit")));
        QVERIFY(canvas.simulationDataset().isEmpty());
        QVERIFY(!canvas.isModified());
    }

    void undoRedoResizeEmbeddedPlotAndDisplayCard() {
        SymbolLibrary lib;
        QVERIFY(lib.loadDefaultSearchPaths() >= 7);

        auto doc = SchematicDocument::createStarterRcFilter();
        const auto ds = makeSimpleTransientDataset();
        PlotFigureConfig fig = PlotFigureConfig::createEmptyFigure(
            PlotType::Cartesian, ds.plots.first().plotName, QPalette(), &ds.plots.first());
        EmbeddedPlotInstance ep;
        ep.id = QStringLiteral("ep-1");
        ep.size = QSizeF(380.0, 260.0);
        ep.figureJson = PlotSerializer::toJson(fig);
        doc.addEmbeddedPlot(ep);

        SymbolicCardInstance card;
        card.id = QStringLiteral("disp-1");
        card.title = QStringLiteral("Output");
        card.analysisType = QStringLiteral("live_raw");
        card.size = QSizeF(300.0, 140.0);
        doc.addSymbolicCard(card);

        SchematicCanvas canvas;
        canvas.setSymbolLibrary(&lib);
        canvas.setDocument(std::move(doc));
        QVERIFY(!canvas.isModified());

        // Identical updates must be no-ops
        canvas.resizeEmbeddedPlot(QStringLiteral("ep-1"), QSizeF(380.0, 260.0));
        canvas.updateSymbolicCardInstance(card, false);
        QCOMPARE(canvas.undoStack()->count(), 0);
        QVERIFY(!canvas.isModified());

        // Resizing embedded plot pushes undoable command
        canvas.resizeEmbeddedPlot(QStringLiteral("ep-1"), QSizeF(520.0, 340.0));
        QCOMPARE(canvas.undoStack()->count(), 1);
        QCOMPARE(canvas.document().findEmbeddedPlot(QStringLiteral("ep-1"))->size,
                 QSizeF(520.0, 340.0));
        canvas.undoStack()->undo();
        QCOMPARE(canvas.document().findEmbeddedPlot(QStringLiteral("ep-1"))->size,
                 QSizeF(380.0, 260.0));

        // Resizing & editing display card pushes undoable command
        SymbolicCardInstance resized = card;
        resized.size = QSizeF(460.0, 220.0);
        canvas.updateSymbolicCardInstance(resized, false);
        QCOMPARE(canvas.document().findSymbolicCard(QStringLiteral("disp-1"))->size,
                 QSizeF(460.0, 220.0));
        canvas.undoStack()->undo();
        QCOMPARE(canvas.document().findSymbolicCard(QStringLiteral("disp-1"))->size,
                 QSizeF(300.0, 140.0));

        // Updating embedded plot figure JSON (e.g. moving a marker) pushes undoable command
        QJsonObject movedMarkerFig = ep.figureJson;
        movedMarkerFig[QStringLiteral("title")] = QStringLiteral("Moved Marker");
        canvas.updateEmbeddedPlotFigure(QStringLiteral("ep-1"), movedMarkerFig);
        QCOMPARE(canvas.document().findEmbeddedPlot(QStringLiteral("ep-1"))->figureJson,
                 movedMarkerFig);
        canvas.undoStack()->undo();
        QCOMPARE(canvas.document().findEmbeddedPlot(QStringLiteral("ep-1"))->figureJson,
                 ep.figureJson);
    }

    void liveRawAndLiveVarsDisplayRefreshOnSimulationOutput() {
        SymbolLibrary lib;
        QVERIFY(lib.loadDefaultSearchPaths() >= 7);

        auto doc = SchematicDocument::createStarterRcFilter();
        SymbolicCardInstance rawAll;
        rawAll.id = QStringLiteral("raw-all");
        rawAll.title = QStringLiteral("Raw Log");
        rawAll.analysisType = QStringLiteral("live_raw");
        doc.addSymbolicCard(rawAll);

        SymbolicCardInstance rawFilt;
        rawFilt.id = QStringLiteral("raw-filt");
        rawFilt.title = QStringLiteral("Filtered Log");
        rawFilt.analysisType = QStringLiteral("live_raw");
        rawFilt.targetFilter = QStringLiteral("z_eq");
        doc.addSymbolicCard(rawFilt);

        SymbolicCardInstance varsCard;
        varsCard.id = QStringLiteral("vars-1");
        varsCard.title = QStringLiteral("Meas");
        varsCard.analysisType = QStringLiteral("live_vars");
        varsCard.variablesText = QStringLiteral("Vmax = vmax\nPeak = max(v(out))");
        doc.addSymbolicCard(varsCard);

        SchematicCanvas canvas;
        canvas.setSymbolLibrary(&lib);
        canvas.setDocument(std::move(doc));

        const QString rawLog = QStringLiteral("Circuit: RC\nz_eq = 1.99e+03,-1.25e+03\nDone.\n");
        canvas.setSimulationOutput(makeSimpleTransientDataset(), rawLog);

        const auto *rAll = canvas.document().findSymbolicCard(QStringLiteral("raw-all"));
        const auto *rFilt = canvas.document().findSymbolicCard(QStringLiteral("raw-filt"));
        const auto *vCard = canvas.document().findSymbolicCard(QStringLiteral("vars-1"));
        QVERIFY(rAll && rAll->summaryText == rawLog);
        QVERIFY(rFilt && rFilt->summaryText == QStringLiteral("z_eq = 1.99e+03,-1.25e+03"));
        QVERIFY(vCard && vCard->summaryText.contains(QStringLiteral("Vmax = 5")));
        QVERIFY(vCard && vCard->summaryText.contains(QStringLiteral("Peak = 5")));
    }
};

QTEST_MAIN(TestSchematic)
#include "test_schematic.moc"
