#include "qucsse/simulation/simulation_engine.h"

#include "qucsse/simulation/ngspice_backend.h"

#include <QProcess>
#include <QStandardPaths>

namespace qucsse::simulation {

namespace {

SimulatorInfo detectGenericCli(const QString &id,
                               const QString &displayName,
                               const QStringList &candidateBinaries,
                               const QStringList &versionArgs) {
    SimulatorInfo info;
    info.id = id;
    info.displayName = displayName;

    for (const QString &bin : candidateBinaries) {
        const QString found = QStandardPaths::findExecutable(bin);
        if (!found.isEmpty()) {
            info.executablePath = found;
            info.available = true;
            break;
        }
    }
    if (!info.available) {
        return info;
    }

    QProcess proc;
    proc.start(info.executablePath, versionArgs);
    if (proc.waitForFinished(1500)) {
        const QString out = QString::fromUtf8(proc.readAllStandardOutput() +
                                              proc.readAllStandardError())
                                .trimmed();
        const QString firstLine = out.section(QLatin1Char('\n'), 0, 0).trimmed();
        if (!firstLine.isEmpty()) {
            info.version = firstLine.left(48);
        }
    }
    return info;
}

} // namespace

QList<SimulationEngineSpec> SimulationEngineRegistry::allEngines() {
    return {
        {QStringLiteral("ngspice"), QStringLiteral("NGSpice"), EngineKind::SpiceCli,
         QStringLiteral("SPICE"), QStringLiteral("cir"),
         QStringLiteral("Open-source mixed-level/mixed-signal SPICE circuit simulator")},
        {QStringLiteral("lcapy"), QStringLiteral("Lcapy (Symbolic)"), EngineKind::PythonSymbolic,
         QStringLiteral("Python"), QStringLiteral("py"),
         QStringLiteral("Symbolic Laplace/phasor circuit analysis & CircuiTikZ export via Python")},
        {QStringLiteral("xyce"), QStringLiteral("Xyce"), EngineKind::SpiceCli,
         QStringLiteral("SPICE"), QStringLiteral("cir"),
         QStringLiteral("Parallel SPICE-compatible circuit simulator (Sandia National Labs)")},
        {QStringLiteral("spiceopus"), QStringLiteral("SpiceOpus"), EngineKind::SpiceCli,
         QStringLiteral("SPICE"), QStringLiteral("cir"),
         QStringLiteral("SPICE3-based circuit simulator with optimization support")},
    };
}

SimulationEngineSpec SimulationEngineRegistry::findEngine(const QString &engineId) {
    const QString key = engineId.trimmed().toLower();
    const auto all = allEngines();
    for (const auto &spec : all) {
        if (spec.id == key) {
            return spec;
        }
    }
    return all.first();
}

SimulatorInfo SimulationEngineRegistry::detectCliEngine(const QString &engineId) {
    const QString key = engineId.trimmed().toLower();
    if (key == QStringLiteral("ngspice")) {
        return NgspiceBackend().detect();
    }
    if (key == QStringLiteral("xyce")) {
        return detectGenericCli(QStringLiteral("xyce"), QStringLiteral("Xyce"),
                                {QStringLiteral("Xyce"), QStringLiteral("xyce")},
                                {QStringLiteral("-v")});
    }
    if (key == QStringLiteral("spiceopus")) {
        return detectGenericCli(QStringLiteral("spiceopus"), QStringLiteral("SpiceOpus"),
                                {QStringLiteral("spiceopus")}, {QStringLiteral("--version")});
    }
    SimulatorInfo fallback;
    fallback.id = key;
    fallback.displayName = findEngine(key).displayName;
    return fallback;
}

} // namespace qucsse::simulation
