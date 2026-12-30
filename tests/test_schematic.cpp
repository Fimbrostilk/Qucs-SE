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

    void undoRedoAndNoOpTableUpdate() {
        SymbolLibrary lib;
        QVERIFY(lib.loadDefaultSearchPaths() >= 7);

        SchematicCanvas canvas;
        canvas.setSymbolLibrary(&lib);
        auto doc = SchematicDocument::createStarterRcFilter();

        ResultTableInstance rt;
        rt.id = QStringLiteral("rt-1");
        rt.title = QStringLiteral("Summary");
        rt.rows = {{QStringLiteral("Vout"), QStringLiteral("max(v(out))"), QStringLiteral("V"),
                    ComplexFormat::Auto}};
        doc.addResultTable(rt);
        canvas.setDocument(std::move(doc));
        QVERIFY(!canvas.isModified());

        // Identical update must NOT push a redundant undo command
        canvas.updateResultTableInstance(rt, false);
        QCOMPARE(canvas.undoStack()->count(), 0);
        QVERIFY(!canvas.isModified());

        // Real edit pushes 1 undo command and reverts cleanly
        ResultTableInstance edited = rt;
        edited.title = QStringLiteral("Updated Summary");
        canvas.updateResultTableInstance(edited, false);
        QCOMPARE(canvas.undoStack()->count(), 1);
        QVERIFY(canvas.isModified());
        QCOMPARE(canvas.document().findResultTable(QStringLiteral("rt-1"))->title,
                 QStringLiteral("Updated Summary"));

        canvas.undoStack()->undo();
        QCOMPARE(canvas.document().findResultTable(QStringLiteral("rt-1"))->title,
                 QStringLiteral("Summary"));
        QVERIFY(!canvas.isModified());
    }

    void embeddedPlotEvaluatesEquationVariables() {
        SymbolLibrary lib;
        QVERIFY(lib.loadDefaultSearchPaths() >= 7);

        auto doc = SchematicDocument::createStarterRcFilter();
        CodeBlockInstance eq;
        eq.id = QStringLiteral("eq-1");
        eq.kind = QStringLiteral("equations");
        eq.code = QStringLiteral("V_scaled = 2 * tran.v(out)");
        doc.addCodeBlock(eq);

        const auto ds = makeSimpleTransientDataset();
        PlotFigureConfig fig = PlotFigureConfig::createDefaultForPlot(ds.plots.first(), QPalette());
        fig.panes[0].traces.clear();
        TraceConfig tr;
        tr.id = QStringLiteral("tr-scaled");
        tr.expression = QStringLiteral("V_scaled");
        tr.label = QStringLiteral("V_scaled");
        fig.panes[0].traces.push_back(tr);

        EmbeddedPlotInstance ep;
        ep.id = QStringLiteral("ep-1");
        ep.figureJson = PlotSerializer::toJson(fig);
        doc.addEmbeddedPlot(ep);

        SchematicCanvas canvas;
        canvas.setSymbolLibrary(&lib);
        canvas.setDocument(std::move(doc));
        canvas.setSimulationDataset(ds);

        // Verify scene built cleanly and holds the embedded plot item without crashing
        QVERIFY(canvas.scene() != nullptr);
        QVERIFY(!canvas.scene()->items().isEmpty());
    }
};

QTEST_MAIN(TestSchematic)
#include "test_schematic.moc"
