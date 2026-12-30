#include "qucsse/core/schematic_document.h"
#include "qucsse/core/schematic_serializer.h"
#include "qucsse/integrations/code_cell_editor.h"
#include "qucsse/integrations/python_bridge.h"
#include "qucsse/integrations/syntax_highlight_service.h"
#include "qucsse/integrations/text_editor_host.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QSignalSpy>
#include <QWidget>
#include <QtTest/QtTest>

#include <memory>

using namespace qucsse::core;
using namespace qucsse::integrations;

namespace {

struct BackendScopeGuard {
    explicit BackendScopeGuard(const QString &backend) { setPreferredTextEditorBackend(backend); }
    ~BackendScopeGuard() { setPreferredTextEditorBackend(QStringLiteral("auto")); }
};

bool waitForBridgeResponse(QSignalSpy &respSpy,
                           quint64 reqId,
                           QJsonObject &outResult,
                           QString &outError,
                           int timeoutMs = 10000) {
    for (int attempt = 0; attempt < 8; ++attempt) {
        if (respSpy.isEmpty() && !respSpy.wait(timeoutMs)) {
            return false;
        }
        while (!respSpy.isEmpty()) {
            const QList<QVariant> args = respSpy.takeFirst();
            if (args.at(0).toULongLong() == reqId) {
                outResult = args.at(1).toJsonObject();
                outError = args.at(2).toString();
                return true;
            }
        }
    }
    return false;
}

} // namespace

class TestIntegrations : public QObject {
    Q_OBJECT

private slots:
    void testPythonPackageLocated();
    void testMultiLanguageSyntaxHighlighting();
    void testPortableKateStyleEditorViAndComments();
    void testPortableEditorViEdgeCasesAndRegexEof();
    void testCodeCellEditorShortcutsAndViMode();
    void testProbeAndAsyncExport();
};

void TestIntegrations::testMultiLanguageSyntaxHighlighting() {
    BackendScopeGuard guard(QStringLiteral("builtin"));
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

    const auto md = svc->highlight(
        QStringLiteral("# Heading\nSome `inline` and **bold** and $x^2$"), QStringLiteral("Markdown"),
        darkPal);
    QCOMPARE(md.size(), 2);
    QVERIFY(!md.at(0).spans.isEmpty());
    QVERIFY(!md.at(1).spans.isEmpty());
}

void TestIntegrations::testPortableKateStyleEditorViAndComments() {
    BackendScopeGuard guard(QStringLiteral("builtin"));
    QWidget hostParent;
    std::unique_ptr<ITextEditorHost> editor(createTextEditorHost(&hostParent));
    QVERIFY(editor != nullptr);
    QVERIFY(editor->supportsViMode());
    QVERIFY(editor->supportsNativeSettingsDialog());

    auto *plain = editor->widget()->findChild<QPlainTextEdit *>();
    QVERIFY(plain != nullptr);

    // 1. Comment toggle across SPICE / Python / LaTeX / Markdown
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

    editor->setHighlightingMode(QStringLiteral("Markdown"));
    editor->setText(QStringLiteral("Quote line"));
    QTest::keyClick(plain, Qt::Key_Slash, Qt::ControlModifier);
    QCOMPARE(editor->text(), QStringLiteral("> Quote line"));

    // 2. VI input mode: i -> insert -> Esc -> dd -> u -> yy -> p
    editor->setHighlightingMode(QStringLiteral("SPICE"));
    editor->setText(QStringLiteral("line1\nline2"));
    editor->setViModeEnabled(true);
    QVERIFY(editor->viModeEnabled());

    QTest::keyClicks(plain, QStringLiteral("i"));
    QTest::keyClicks(plain, QStringLiteral("A_"));
    QTest::keyClick(plain, Qt::Key_Escape);
    QCOMPARE(editor->text(), QStringLiteral("A_line1\nline2"));

    QTest::keyClicks(plain, QStringLiteral("dd"));
    QCOMPARE(editor->text(), QStringLiteral("line2"));
    QTest::keyClicks(plain, QStringLiteral("u"));
    QCOMPARE(editor->text(), QStringLiteral("A_line1\nline2"));

    QTest::keyClicks(plain, QStringLiteral("yy"));
    QTest::keyClicks(plain, QStringLiteral("p"));
    QCOMPARE(editor->text(), QStringLiteral("A_line1\nA_line1\nline2"));
}

void TestIntegrations::testPortableEditorViEdgeCasesAndRegexEof() {
    BackendScopeGuard guard(QStringLiteral("builtin"));
    QWidget hostParent;
    std::unique_ptr<ITextEditorHost> editor(createTextEditorHost(&hostParent));
    auto *plain = editor->widget()->findChild<QPlainTextEdit *>();
    QVERIFY(plain != nullptr);

    editor->setViModeEnabled(true);

    // 1. Last-line dd must remove preceding newline cleanly
    editor->setText(QStringLiteral("first\nlast"));
    QTest::keyClicks(plain, QStringLiteral("j"));
    QTest::keyClicks(plain, QStringLiteral("dd"));
    QCOMPARE(editor->text(), QStringLiteral("first"));

    // 2. 2cc replaces 2 lines and enters Insert mode
    editor->setText(QStringLiteral("l1\nl2\nl3"));
    QTest::keyClicks(plain, QStringLiteral("2cc"));
    QTest::keyClicks(plain, QStringLiteral("NEW"));
    QTest::keyClick(plain, Qt::Key_Escape);
    QCOMPARE(editor->text(), QStringLiteral("NEW\nl3"));

    auto runViCmd = [&](const QString &cmdBody) {
        QTest::keyClicks(plain, QStringLiteral(":"));
        QLineEdit *viCmd = nullptr;
        for (auto *le : editor->widget()->findChildren<QLineEdit *>()) {
            if (le->text() == QStringLiteral(":")) {
                viCmd = le;
                break;
            }
        }
        QVERIFY2(viCmd != nullptr, "VI command line bar did not open on ':'");
        QTest::keyClicks(viCmd, cmdBody);
        QTest::keyClick(viCmd, Qt::Key_Return);
    };

    // 3. :s/foo/bar/ replaces only current line first match; :%s/foo/baz/g replaces all
    editor->setText(QStringLiteral("foo foo\nfoo foo"));
    runViCmd(QStringLiteral("s/foo/bar/"));
    QCOMPARE(editor->text(), QStringLiteral("bar foo\nfoo foo"));

    runViCmd(QStringLiteral("%s/foo/baz/g"));
    QCOMPARE(editor->text(), QStringLiteral("bar baz\nbaz baz"));

    // 4. Zero-length regex (e.g. :%s/$/!/g) must terminate immediately without hanging at EOF
    editor->setText(QStringLiteral("a\nb"));
    runViCmd(QStringLiteral("%s/$/!/g"));
    QCOMPARE(editor->text(), QStringLiteral("a!\nb!"));
}

void TestIntegrations::testCodeCellEditorShortcutsAndViMode() {
    CodeCellEditor cell;
    cell.setLanguage(QStringLiteral("Python"));
    cell.setPlainText(QStringLiteral("x = 1\ny = 2"));

    QSignalSpy runSpy(&cell, &CodeCellEditor::runCellRequested);
    QSignalSpy escSpy(&cell, &CodeCellEditor::escapeToCommandModeRequested);

    QTest::keyClick(&cell, Qt::Key_Return, Qt::ShiftModifier);
    QCOMPARE(runSpy.count(), 1);
    QCOMPARE(runSpy.at(0).at(0).toBool(), true);
    QCOMPARE(runSpy.at(0).at(1).toBool(), false);

    QTest::keyClick(&cell, Qt::Key_Slash, Qt::ControlModifier);
    QVERIFY(cell.toPlainText().startsWith(QStringLiteral("# x = 1")));
    QTest::keyClick(&cell, Qt::Key_Slash, Qt::ControlModifier);
    QVERIFY(cell.toPlainText().startsWith(QStringLiteral("x = 1")));

    cell.setViModeEnabled(true);
    QTest::keyClicks(&cell, QStringLiteral("i"));
    QCOMPARE(cell.viModeStatusText(), QStringLiteral("INSERT"));
    QTest::keyClick(&cell, Qt::Key_Escape);
    QCOMPARE(cell.viModeStatusText(), QStringLiteral("NORMAL"));
    QCOMPARE(escSpy.count(), 0);
    QTest::keyClick(&cell, Qt::Key_Escape);
    QCOMPARE(escSpy.count(), 1);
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

    const PythonEnvironmentInfo probe = PythonBridge::probeExecutableSync(pyExec, 10000);
    QVERIFY2(probe.available, qPrintable(probe.errorMessage));
    QVERIFY(!probe.pythonVersion.isEmpty());

    PythonBridge bridge;
    bridge.setPythonExecutable(pyExec);

    QSignalSpy envSpy(&bridge, &PythonBridge::environmentReady);
    QSignalSpy respSpy(&bridge, &PythonBridge::responseReceived);

    if (envSpy.isEmpty()) {
        QVERIFY(envSpy.wait(10000));
    }
    QVERIFY(bridge.environmentInfo().available);

    const SchematicDocument doc = SchematicDocument::createStarterRcFilter();
    QJsonObject params;
    params.insert(QStringLiteral("schematic"), SchematicSerializer::toJsonObject(doc));
    params.insert(QStringLiteral("symbolic"), true);

    QJsonObject res;
    QString err;
    const quint64 reqId = bridge.sendRequest(QStringLiteral("export_circuitikz"), params);
    QVERIFY(waitForBridgeResponse(respSpy, reqId, res, err));
    QVERIFY2(err.isEmpty(), qPrintable(err));
    QVERIFY(res.value(QStringLiteral("latex")).toString().contains(
        QStringLiteral("\\begin{circuitikz}")));

    // Phase 4B Notebook kernel exec_cell: get_param, streaming stdout, set_param, push_display & push_plot
    QSignalSpy streamSpy(&bridge, &PythonBridge::streamEventReceived);
    QJsonObject cellParams;
    cellParams.insert(QStringLiteral("schematic"), SchematicSerializer::toJsonObject(doc));
    cellParams.insert(QStringLiteral("code"),
                      QStringLiteral("print('hello-stream', get_param('r1'))\n"
                                     "set_param('R1', '2.2k')\n"
                                     "push_display('Test Card', 'ok')\n"
                                     "push_plot('Test Plot', [1, 2, 3], {'y': [0.1, 0.5, 0.9]})\n"
                                     "get_param('R1')\n"));
    const quint64 cellReqId = bridge.sendRequest(QStringLiteral("exec_cell"), cellParams);
    QVERIFY(waitForBridgeResponse(respSpy, cellReqId, res, err));
    QVERIFY2(err.isEmpty(), qPrintable(err));
    QVERIFY(res.value(QStringLiteral("ok")).toBool());
    QCOMPARE(res.value(QStringLiteral("execution_count")).toInt(), 1);
    QVERIFY(streamSpy.count() >= 1);
    const QJsonArray actions = res.value(QStringLiteral("canvas_actions")).toArray();
    QCOMPARE(actions.size(), 3);
    QVERIFY(actions.at(2).toObject().value(QStringLiteral("svg")).toString().contains(
        QStringLiteral("<svg")));

    const quint64 listReqId = bridge.sendRequest(QStringLiteral("list_kernels"), {});
    QVERIFY(waitForBridgeResponse(respSpy, listReqId, res, err));
    QVERIFY2(err.isEmpty(), qPrintable(err));
    QVERIFY(res.value(QStringLiteral("kernels")).toArray().size() >= 1);

    bridge.stop();
}

QTEST_MAIN(TestIntegrations)
#include "test_integrations.moc"
