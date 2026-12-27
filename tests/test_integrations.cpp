#include "qucsse/core/schematic_document.h"
#include "qucsse/core/schematic_serializer.h"
#include "qucsse/integrations/python_bridge.h"
#include "qucsse/integrations/syntax_highlight_service.h"
#include "qucsse/integrations/text_editor_host.h"

#include <QJsonObject>
#include <QPlainTextEdit>
#include <QSignalSpy>
#include <QWidget>
#include <QtTest/QtTest>

using namespace qucsse::core;
using namespace qucsse::integrations;

class TestIntegrations : public QObject {
    Q_OBJECT

private slots:
    void testPythonPackageLocated();
    void testMultiLanguageSyntaxHighlighting();
    void testPortableKateStyleEditorViAndComments();
    void testProbeAndAsyncExport();
};

void TestIntegrations::testMultiLanguageSyntaxHighlighting() {
    setPreferredTextEditorBackend(QStringLiteral("builtin"));
    std::unique_ptr<ISyntaxHighlightService> svc(createSyntaxHighlightService());
    QVERIFY(svc != nullptr);

    QPalette darkPal;
    darkPal.setColor(QPalette::Base, QColor(QStringLiteral("#1b1e20")));
    darkPal.setColor(QPalette::Text, QColor(QStringLiteral("#eff0f1")));

    const auto spice = svc->highlight(
        QStringLiteral("* RC filter\nR1 in out 1k\n.tran 5u 2m"), QStringLiteral("SPICE"), darkPal);
    QCOMPARE(spice.size(), 3);
    QVERIFY(!spice.at(0).spans.isEmpty());
    QVERIFY(!spice.at(1).spans.isEmpty());
    QVERIFY(!spice.at(2).spans.isEmpty());

    const auto py = svc->highlight(
        QStringLiteral("Z = cct_sym.impedance('in', 0)\nshow('Z', Z.simplify()) # ok"),
        QStringLiteral("Python"), darkPal);
    QCOMPARE(py.size(), 2);
    QVERIFY(!py.at(0).spans.isEmpty());
    QVERIFY(!py.at(1).spans.isEmpty());

    const auto tex = svc->highlight(
        QStringLiteral("\\begin{circuitikz}\n\\draw (0,0) to[R] (2,0); % R\n\\end{circuitikz}"),
        QStringLiteral("LaTeX"), darkPal);
    QCOMPARE(tex.size(), 3);
    QVERIFY(!tex.at(0).spans.isEmpty());
    QVERIFY(!tex.at(1).spans.isEmpty());

    const auto eq = svc->highlight(
        QStringLiteral("Z = ac.v(ch1) / (ac.v(ch2) / 100)"), QStringLiteral("Equations"), darkPal);
    QCOMPARE(eq.size(), 1);
    QVERIFY(!eq.at(0).spans.isEmpty());
}

void TestIntegrations::testPortableKateStyleEditorViAndComments() {
    setPreferredTextEditorBackend(QStringLiteral("builtin"));
    QWidget hostParent;
    std::unique_ptr<ITextEditorHost> editor(createTextEditorHost(&hostParent));
    QVERIFY(editor != nullptr);
    QVERIFY(editor->supportsViMode());
    QVERIFY(editor->supportsNativeSettingsDialog());

    auto *plain = editor->widget()->findChild<QPlainTextEdit *>();
    QVERIFY(plain != nullptr);

    // 1. Comment toggle across SPICE / Python / LaTeX
    editor->setHighlightingMode(QStringLiteral("SPICE"));
    editor->setText(QStringLiteral(".tran 5u 2m"));
    QTest::keyClick(plain, Qt::Key_Slash, Qt::ControlModifier);
    QCOMPARE(editor->text(), QStringLiteral("* .tran 5u 2m"));
    QTest::keyClick(plain, Qt::Key_Slash, Qt::ControlModifier);
    QCOMPARE(editor->text(), QStringLiteral(".tran 5u 2m"));

    editor->setHighlightingMode(QStringLiteral("Python"));
    editor->setText(QStringLiteral("show('Z', Z)"));
    QTest::keyClick(plain, Qt::Key_Slash, Qt::ControlModifier);
    QCOMPARE(editor->text(), QStringLiteral("# show('Z', Z)"));

    editor->setHighlightingMode(QStringLiteral("LaTeX"));
    editor->setText(QStringLiteral("\\frac{1}{2}"));
    QTest::keyClick(plain, Qt::Key_Slash, Qt::ControlModifier);
    QCOMPARE(editor->text(), QStringLiteral("% \\frac{1}{2}"));

    // 2. VI input mode: i -> insert -> Esc -> dd -> u -> yy -> p
    editor->setHighlightingMode(QStringLiteral("SPICE"));
    editor->setText(QStringLiteral("line1\nline2"));
    editor->setViModeEnabled(true);
    QVERIFY(editor->viModeEnabled());

    // Enter Insert mode, type prefix, Escape back to Normal
    QTest::keyClicks(plain, QStringLiteral("i"));
    QTest::keyClicks(plain, QStringLiteral("A_"));
    QTest::keyClick(plain, Qt::Key_Escape);
    QCOMPARE(editor->text(), QStringLiteral("A_line1\nline2"));

    // dd deletes first line, u restores it
    QTest::keyClicks(plain, QStringLiteral("dd"));
    QCOMPARE(editor->text(), QStringLiteral("line2"));
    QTest::keyClicks(plain, QStringLiteral("u"));
    QCOMPARE(editor->text(), QStringLiteral("A_line1\nline2"));

    // yy + p duplicates first line below
    QTest::keyClicks(plain, QStringLiteral("yy"));
    QTest::keyClicks(plain, QStringLiteral("p"));
    QCOMPARE(editor->text(), QStringLiteral("A_line1\nA_line1\nline2"));

    setPreferredTextEditorBackend(QStringLiteral("auto"));
}

void TestIntegrations::testPythonPackageLocated() {
    const QString pkgDir = PythonBridge::pythonPackageDir();
    QVERIFY2(!pkgDir.isEmpty(), "python/qucsse_py package directory should be located");
    QVERIFY(QFileInfo::exists(pkgDir + QStringLiteral("/qucsse_py/worker.py")));
}

void TestIntegrations::testProbeAndAsyncExport() {
    const QString pyExec = PythonBridge::detectBestPythonExecutable();
    if (pyExec.isEmpty()) {
        QSKIP("No python3 interpreter available in test environment.");
    }

    const PythonEnvironmentInfo probe = PythonBridge::probeExecutableSync(pyExec, 5000);
    QVERIFY2(probe.available, qPrintable(probe.errorMessage));
    QVERIFY(!probe.pythonVersion.isEmpty());

    PythonBridge bridge;
    bridge.setPythonExecutable(pyExec);

    QSignalSpy envSpy(&bridge, &PythonBridge::environmentReady);
    QSignalSpy respSpy(&bridge, &PythonBridge::responseReceived);

    if (envSpy.isEmpty()) {
        QVERIFY(envSpy.wait(5000));
    }
    QVERIFY(bridge.environmentInfo().available);

    const SchematicDocument doc = SchematicDocument::createStarterRcFilter();
    QJsonObject params;
    params.insert(QStringLiteral("schematic"), SchematicSerializer::toJsonObject(doc));
    params.insert(QStringLiteral("symbolic"), true);

    const quint64 reqId = bridge.sendRequest(QStringLiteral("export_circuitikz"), params);
    bool gotMatch = false;
    QString latexOut;
    for (int attempt = 0; attempt < 5 && !gotMatch; ++attempt) {
        if (respSpy.isEmpty()) {
            QVERIFY(respSpy.wait(5000));
        }
        while (!respSpy.isEmpty()) {
            const QList<QVariant> args = respSpy.takeFirst();
            if (args.at(0).toULongLong() == reqId) {
                QVERIFY2(args.at(2).toString().isEmpty(), qPrintable(args.at(2).toString()));
                latexOut = args.at(1).toJsonObject().value(QStringLiteral("latex")).toString();
                gotMatch = true;
                break;
            }
        }
    }
    QVERIFY(gotMatch);
    QVERIFY(latexOut.contains(QStringLiteral("\\begin{circuitikz}")));
    bridge.stop();
}

QTEST_MAIN(TestIntegrations)
#include "test_integrations.moc"
