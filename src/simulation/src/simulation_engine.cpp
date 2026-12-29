#include "qucsse/simulation/simulation_engine.h"

#include "qucsse/simulation/ngspice_backend.h"

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>

namespace qucsse::simulation {

namespace {

QString resolveOverrideBinary(const QString &overridePath, const QStringList &candidateBinaries) {
    const QString cleaned = overridePath.trimmed();
    if (cleaned.isEmpty()) {
        return {};
    }
    const QFileInfo fi(cleaned);
    if (fi.isFile() && fi.isExecutable()) {
        return fi.absoluteFilePath();
    }
#ifdef Q_OS_WIN
    if (!cleaned.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive)) {
        const QFileInfo exeFi(cleaned + QStringLiteral(".exe"));
        if (exeFi.isFile() && exeFi.isExecutable()) {
            return exeFi.absoluteFilePath();
        }
    }
#endif
    if (fi.isDir()) {
        const QDir dir(fi.absoluteFilePath());
        for (const QString &bin : candidateBinaries) {
            for (const QString &name : {bin, bin + QStringLiteral(".exe")}) {
                const QFileInfo cand(dir.filePath(name));
                if (cand.isFile() && cand.isExecutable()) {
                    return cand.absoluteFilePath();
                }
            }
        }
    }
    return {};
}

SimulatorInfo detectGenericCli(const QString &id,
                               const QString &displayName,
                               const QStringList &candidateBinaries,
                               const QStringList &versionArgs,
                               const QString &executableOverride = {}) {
    SimulatorInfo info;
    info.id = id;
    info.displayName = displayName;

    const QString overrideBin = resolveOverrideBinary(executableOverride, candidateBinaries);
    if (!overrideBin.isEmpty()) {
        info.executablePath = overrideBin;
        info.available = true;
    } else if (executableOverride.trimmed().isEmpty()) {
        for (const QString &bin : candidateBinaries) {
            const QString found = QStandardPaths::findExecutable(bin);
            if (!found.isEmpty()) {
                info.executablePath = found;
                info.available = true;
                break;
            }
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
    } else {
        proc.kill();
        proc.waitForFinished(500);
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

SimulatorInfo SimulationEngineRegistry::detectCliEngine(const QString &engineId,
                                                        const QString &executableOverride) {
    const QString key = engineId.trimmed().toLower();
    if (key == QStringLiteral("ngspice")) {
        const QString resolved = resolveOverrideBinary(
            executableOverride,
            {QStringLiteral("ngspice_con"), QStringLiteral("ngspice")});
        if (!executableOverride.trimmed().isEmpty()) {
            return NgspiceBackend(resolved.isEmpty() ? executableOverride.trimmed() : resolved)
                .detect();
        }
        return NgspiceBackend().detect();
    }
    if (key == QStringLiteral("xyce")) {
        return detectGenericCli(QStringLiteral("xyce"), QStringLiteral("Xyce"),
                                {QStringLiteral("Xyce"), QStringLiteral("xyce")},
                                {QStringLiteral("-v")}, executableOverride);
    }
    if (key == QStringLiteral("spiceopus")) {
        return detectGenericCli(QStringLiteral("spiceopus"), QStringLiteral("SpiceOpus"),
                                {QStringLiteral("spiceopus")}, {QStringLiteral("--version")},
                                executableOverride);
    }
    SimulatorInfo fallback;
    fallback.id = key;
    for (const auto &spec : allEngines()) {
        if (spec.id == key) {
            fallback.displayName = spec.displayName;
            break;
        }
    }
    if (fallback.displayName.isEmpty()) {
        fallback.displayName = key.isEmpty() ? QStringLiteral("Unknown") : key;
    }
    return fallback;
}

} // namespace qucsse::simulation
