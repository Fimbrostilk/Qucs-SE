#include "qucsse/core/schematic_document.h"
#include "qucsse/core/version.h"

#include <QtTest/QtTest>

class CoreTest : public QObject {
    Q_OBJECT

private slots:
    void versionMetadataIsPopulated() {
        QCOMPARE(qucsse::core::applicationName(), QStringLiteral("Qucs-SE"));
        QVERIFY(!qucsse::core::applicationVersion().isEmpty());
    }

    void starterRcFilterGeneratesValidSpiceNetlist() {
        const auto doc = qucsse::core::SchematicDocument::createStarterRcFilter();
        QCOMPARE(doc.components().size(), 3);
        QCOMPARE(doc.spiceDirectives().size(), 3);

        const QString netlist = doc.generateSpiceNetlist();
        QVERIFY(netlist.contains(QStringLiteral("* RC Low-Pass Filter")));
        QVERIFY(netlist.contains(QStringLiteral("R1 in out 1k")));
        QVERIFY(netlist.contains(QStringLiteral("C1 out 0 100n")));
        QVERIFY(netlist.contains(QStringLiteral(".ac dec 50 10 1Meg")));
        QVERIFY(netlist.trimmed().endsWith(QStringLiteral(".end")));
    }
};

QTEST_MAIN(CoreTest)
#include "test_core.moc"
