#include "qucsse/simulation/ngspice_backend.h"

#include <QtTest/QtTest>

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
};

QTEST_MAIN(SimulationTest)
#include "test_simulation.moc"
