#include "qucsse/core/schematic_document.h"
#include "qucsse/core/schematic_serializer.h"
#include "qucsse/integrations/python_bridge.h"

#include <QJsonObject>
#include <QSignalSpy>
#include <QtTest/QtTest>

using namespace qucsse::core;
using namespace qucsse::integrations;

class TestIntegrations : public QObject {
    Q_OBJECT

private slots:
    void testPythonPackageLocated();
    void testProbeAndAsyncExport();
};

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
