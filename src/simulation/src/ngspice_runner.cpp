#include "qucsse/simulation/ngspice_runner.h"

#include "qucsse/simulation/raw_file_parser.h"
#include "qucsse/simulation/simulation_engine.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

namespace qucsse::simulation {

namespace {

// Parses NGSpice `.meas` results (e.g. `zmag = 1.2345e+03`) and `.control` `print` lines
// (including complex `name = 1.23e+03,-4.56e+02` or `name = (1.23e+03, -4.56e+02)`).
QList<SimulationMeasurement> parseLogMeasurements(const QString &logText,
                                                  const QString &engineId) {
    QList<SimulationMeasurement> out;
    static const QRegularExpression complexRe(
        QStringLiteral("^\\s*([A-Za-z_][A-Za-z0-9_\\.\\(\\)]*)\\s*=\\s*\\(?\\s*"
                       "([-+]?(?:\\d+\\.?\\d*|\\.\\d+)(?:[eE][-+]?\\d+)?)\\s*,\\s*"
                       "([-+]?(?:\\d+\\.?\\d*|\\.\\d+)(?:[eE][-+]?\\d+)?)\\s*\\)?\\s*$"));
    static const QRegularExpression realRe(
        QStringLiteral("^\\s*([A-Za-z_][A-Za-z0-9_\\.\\(\\)]*)\\s*=\\s*"
                       "([-+]?(?:\\d+\\.?\\d*|\\.\\d+)(?:[eE][-+]?\\d+)?)(?:\\s+from=.*)?\\s*$"));
    static const QRegularExpression lineSplitRe(QStringLiteral("\\r?\\n"));

    const QString sourceTag = engineId.trimmed().isEmpty() ? QStringLiteral("ngspice") : engineId;
    const QStringList lines = logText.split(lineSplitRe);
    for (const QString &line : lines) {
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('*')) ||
            trimmed.startsWith(QStringLiteral("No."))) {
            continue;
        }
        const auto cm = complexRe.match(trimmed);
        if (cm.hasMatch()) {
            const QString name = cm.captured(1).trimmed();
            if (name.compare(QStringLiteral("temperature"), Qt::CaseInsensitive) == 0 ||
                name.compare(QStringLiteral("tnom"), Qt::CaseInsensitive) == 0 ||
                name.compare(QStringLiteral("temp"), Qt::CaseInsensitive) == 0) {
                continue;
            }
            bool ok1 = false, ok2 = false;
            const double re = cm.captured(2).toDouble(&ok1);
            const double im = cm.captured(3).toDouble(&ok2);
            if (ok1 && ok2) {
                SimulationMeasurement m;
                m.name = name;
                m.isComplex = true;
                m.complexValue = {re, im};
                m.realValue = std::abs(m.complexValue);
                m.source = sourceTag;
                out.push_back(std::move(m));
            }
            continue;
        }
        const auto rm = realRe.match(trimmed);
        if (rm.hasMatch()) {
            const QString name = rm.captured(1).trimmed();
            if (name.compare(QStringLiteral("temperature"), Qt::CaseInsensitive) == 0 ||
                name.compare(QStringLiteral("tnom"), Qt::CaseInsensitive) == 0 ||
                name.compare(QStringLiteral("temp"), Qt::CaseInsensitive) == 0) {
                continue;
            }
            bool ok = false;
            const double val = rm.captured(2).toDouble(&ok);
            if (ok) {
                SimulationMeasurement m;
                m.name = name;
                m.isComplex = false;
                m.realValue = val;
                m.complexValue = {val, 0.0};
                m.source = sourceTag;
                out.push_back(std::move(m));
            }
        }
    }
    return out;
}

} // namespace

NgspiceRunner::NgspiceRunner(QObject *parent, QString executableOverride)
    : QObject(parent), m_backend(std::move(executableOverride)), m_process(new QProcess(this)) {
    m_process->setProcessChannelMode(QProcess::MergedChannels);

    connect(m_process, &QProcess::readyReadStandardOutput, this, &NgspiceRunner::onReadyRead);
    connect(m_process, &QProcess::finished, this, &NgspiceRunner::onProcessFinished);
    connect(m_process, &QProcess::errorOccurred, this, &NgspiceRunner::onProcessError);
}

NgspiceRunner::~NgspiceRunner() {
    if (isRunning()) {
        m_process->kill();
        m_process->waitForFinished(2000);
    }
}

bool NgspiceRunner::isRunning() const {
    return m_process->state() != QProcess::NotRunning;
}

void NgspiceRunner::setExecutableOverrides(const QMap<QString, QString> &overrides) {
    m_executableOverrides.clear();
    for (auto it = overrides.cbegin(); it != overrides.cend(); ++it) {
        const QString val = it.value().trimmed();
        if (!val.isEmpty()) {
            m_executableOverrides.insert(it.key().trimmed().toLower(), val);
        }
    }
}

QString NgspiceRunner::executableOverride(const QString &engineId) const {
    return m_executableOverrides.value(engineId.trimmed().toLower());
}

SimulatorInfo NgspiceRunner::detectBackend() const {
    return detectEngine(QStringLiteral("ngspice"));
}

SimulatorInfo NgspiceRunner::detectEngine(const QString &engineId) const {
    const QString key =
        engineId.trimmed().isEmpty() ? QStringLiteral("ngspice") : engineId.trimmed().toLower();
    const QString ov = m_executableOverrides.value(key);
    if (key == QStringLiteral("ngspice") && ov.isEmpty()) {
        return m_backend.detect();
    }
    return SimulationEngineRegistry::detectCliEngine(key, ov);
}

void NgspiceRunner::runNetlist(const QString &netlist, const QString &workingDirectory) {
    runNetlistForEngine(QStringLiteral("ngspice"), netlist, workingDirectory);
}

void NgspiceRunner::runNetlistForEngine(const QString &engineId,
                                        const QString &netlist,
                                        const QString &workingDirectory) {
    const QString key =
        engineId.trimmed().isEmpty() ? QStringLiteral("ngspice") : engineId.trimmed().toLower();
    if (isRunning()) {
        SimulationRunResult busy;
        busy.success = false;
        busy.errorMessage = QStringLiteral("A simulation is already running.");
        emit finished(busy);
        return;
    }

    const SimulatorInfo info = detectEngine(key);
    if (!info.available) {
        SimulationRunResult missing;
        missing.success = false;
        missing.errorMessage = QStringLiteral("%1 executable was not found in PATH.")
                                   .arg(info.displayName.isEmpty() ? key : info.displayName);
        emit finished(missing);
        return;
    }

    QString workDir = workingDirectory;
    m_tempDir.reset();
    if (workDir.isEmpty() || !QDir(workDir).exists()) {
        m_tempDir = std::make_unique<QTemporaryDir>();
        if (!m_tempDir->isValid()) {
            SimulationRunResult err;
            err.success = false;
            err.errorMessage = QStringLiteral("Failed to create temporary simulation directory.");
            emit finished(err);
            return;
        }
        workDir = m_tempDir->path();
    }

    m_activeEngineId = key;
    m_activeEngineName = info.displayName.isEmpty() ? key : info.displayName;
    m_activeNetlistPath = QDir(workDir).filePath(QStringLiteral("qucsse_sim.cir"));
    m_activeRawPath = QDir(workDir).filePath(QStringLiteral("qucsse_sim.raw"));
    m_expectedWriteRawPaths.clear();
    m_runStartTime = QDateTime::currentDateTimeUtc();
    m_accumulatedLog.clear();
    m_aborted = false;

    // Detect any explicit `write <file>` commands in the user's netlist (e.g. inside .control)
    // without modifying the netlist, so Qucs-SE can load user-written .raw files transparently.
    {
        static const QRegularExpression writeRe(
            QStringLiteral("^\\s*write\\s+(?:\"([^\"]+)\"|'([^']+)'|([^\\s;]+))"),
            QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression lineSplitRe(QStringLiteral("\\r?\\n"));
        const QString canonicalDefault = QFileInfo(m_activeRawPath).absoluteFilePath();
        for (const QString &rawLine : netlist.split(lineSplitRe)) {
            const QString trimmed = rawLine.trimmed();
            if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('*')) ||
                trimmed.startsWith(QLatin1Char(';'))) {
                continue;
            }
            const auto wm = writeRe.match(trimmed);
            if (!wm.hasMatch()) {
                continue;
            }
            QString target = wm.captured(1);
            if (target.isEmpty()) target = wm.captured(2);
            if (target.isEmpty()) target = wm.captured(3);
            target = target.trimmed();
            if (target.isEmpty() || target.startsWith(QLatin1Char('$'))) {
                continue;
            }
            const QFileInfo targetFi(QDir(workDir), target);
            const QString absTarget = targetFi.absoluteFilePath();
            if (absTarget.compare(canonicalDefault, Qt::CaseInsensitive) != 0 &&
                !m_expectedWriteRawPaths.contains(absTarget, Qt::CaseInsensitive)) {
                m_expectedWriteRawPaths.push_back(absTarget);
            }
        }
    }

    QFile::remove(m_activeRawPath);

    QFile netFile(m_activeNetlistPath);
    if (!netFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        SimulationRunResult err;
        err.success = false;
        err.errorMessage =
            QStringLiteral("Failed to write temporary netlist: %1").arg(m_activeNetlistPath);
        emit finished(err);
        return;
    }
    netFile.write(netlist.toUtf8());
    netFile.close();

    m_process->setWorkingDirectory(workDir);
    QStringList args;
    if (key == QStringLiteral("xyce")) {
        args = {QStringLiteral("-r"), m_activeRawPath, m_activeNetlistPath};
    } else {
        // ngspice & spiceopus share `-b -r <raw> <cir>` batch invocation
        args = {QStringLiteral("-b"), QStringLiteral("-r"), m_activeRawPath, m_activeNetlistPath};
    }

    emit started();
    m_process->start(info.executablePath, args);
}

void NgspiceRunner::stop() {
    if (!isRunning()) {
        return;
    }
    m_aborted = true;
    m_process->terminate();
    if (!m_process->waitForFinished(1000)) {
        m_process->kill();
    }
}

void NgspiceRunner::onReadyRead() {
    const QString chunk = QString::fromUtf8(m_process->readAllStandardOutput());
    if (!chunk.isEmpty()) {
        m_accumulatedLog += chunk;
        emit outputReceived(chunk);
    }
}

void NgspiceRunner::onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus) {
    onReadyRead();

    SimulationRunResult res;
    res.exitCode = exitCode;
    res.netlistPath = m_activeNetlistPath;
    res.rawFilePath = m_activeRawPath;
    res.logOutput = m_accumulatedLog;

    if (m_aborted) {
        res.success = false;
        res.errorMessage = QStringLiteral("Simulation stopped by user.");
        emit finished(res);
        return;
    }

    if (exitStatus != QProcess::NormalExit || exitCode != 0) {
        res.success = false;
        res.errorMessage =
            QStringLiteral("%1 exited with code %2.").arg(m_activeEngineName).arg(exitCode);
        emit finished(res);
        return;
    }

    const QList<SimulationMeasurement> logMeas =
        parseLogMeasurements(m_accumulatedLog, m_activeEngineId);

    QStringList rawCandidates;
    if (QFileInfo::exists(m_activeRawPath) && QFileInfo(m_activeRawPath).size() > 0) {
        rawCandidates.push_back(m_activeRawPath);
    }
    const QDateTime freshnessThreshold = m_runStartTime.addSecs(-2);
    for (const QString &extraPath : m_expectedWriteRawPaths) {
        const QFileInfo fi(extraPath);
        if (fi.exists() && fi.size() > 0 && fi.lastModified().toUTC() >= freshnessThreshold) {
            rawCandidates.push_back(extraPath);
        }
    }

    if (!rawCandidates.isEmpty()) {
        QString firstParseErr;
        bool anyParsed = false;
        for (const QString &rawPath : rawCandidates) {
            QString parseErr;
            auto parsed = RawFileParser::parseFile(rawPath, &parseErr);
            if (parsed.has_value()) {
                if (!anyParsed) {
                    res.rawFilePath = rawPath;
                }
                for (auto &plot : parsed->plots) {
                    res.dataset.plots.push_back(std::move(plot));
                }
                anyParsed = true;
            } else if (firstParseErr.isEmpty()) {
                firstParseErr = parseErr;
            }
        }
        res.dataset.measurements = logMeas;
        if (anyParsed) {
            res.success = true;
        } else {
            res.success = false;
            res.errorMessage = QStringLiteral("Simulation ran, but failed to parse .raw file: %1")
                                   .arg(firstParseErr);
        }
    } else {
        res.dataset.measurements = logMeas;
        res.success = true;
        QFile nf(m_activeNetlistPath);
        bool hasControl = false;
        if (nf.open(QIODevice::ReadOnly | QIODevice::Text)) {
            hasControl = QString::fromUtf8(nf.readAll())
                             .contains(QStringLiteral(".control"), Qt::CaseInsensitive);
        }
        if (!hasControl && logMeas.isEmpty()) {
            res.errorMessage = QStringLiteral(
                "%1 finished with exit code 0, but no .raw data file was produced "
                "(check analysis directives like .tran or .ac).")
                                   .arg(m_activeEngineName);
        }
    }

    emit finished(res);
}

void NgspiceRunner::onProcessError(QProcess::ProcessError error) {
    if (m_aborted) {
        return;
    }
    if (error == QProcess::FailedToStart) {
        SimulationRunResult res;
        res.success = false;
        res.logOutput = m_accumulatedLog;
        res.errorMessage = QStringLiteral("Failed to launch %1 process.").arg(m_activeEngineName);
        emit finished(res);
    }
}

} // namespace qucsse::simulation
