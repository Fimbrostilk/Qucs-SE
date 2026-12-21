#include "qucsse/simulation/ngspice_runner.h"

#include "qucsse/simulation/raw_file_parser.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

namespace qucsse::simulation {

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

SimulatorInfo NgspiceRunner::detectBackend() const {
    return m_backend.detect();
}

void NgspiceRunner::runNetlist(const QString &netlist, const QString &workingDirectory) {
    if (isRunning()) {
        SimulationRunResult busy;
        busy.success = false;
        busy.errorMessage = QStringLiteral("NGSpice simulation is already running.");
        emit finished(busy);
        return;
    }

    const SimulatorInfo info = m_backend.detect();
    if (!info.available) {
        SimulationRunResult missing;
        missing.success = false;
        missing.errorMessage =
            QStringLiteral("NGSpice executable was not found in PATH. Install ngspice first.");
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

    m_activeNetlistPath = QDir(workDir).filePath(QStringLiteral("qucsse_sim.cir"));
    m_activeRawPath = QDir(workDir).filePath(QStringLiteral("qucsse_sim.raw"));
    m_accumulatedLog.clear();
    m_aborted = false;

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
    const QStringList args{QStringLiteral("-b"), QStringLiteral("-r"), m_activeRawPath,
                           m_activeNetlistPath};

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
            QStringLiteral("NGSpice exited with code %1.").arg(exitCode);
        emit finished(res);
        return;
    }

    if (QFileInfo::exists(m_activeRawPath) && QFileInfo(m_activeRawPath).size() > 0) {
        QString parseErr;
        auto parsed = RawFileParser::parseFile(m_activeRawPath, &parseErr);
        if (parsed.has_value()) {
            res.dataset = std::move(*parsed);
            res.success = true;
        } else {
            res.success = false;
            res.errorMessage =
                QStringLiteral("Simulation ran, but failed to parse .raw file: %1").arg(parseErr);
        }
    } else {
        res.success = true;
        res.errorMessage = QStringLiteral(
            "NGSpice finished with exit code 0, but no .raw data file was produced (check analysis directives like .tran or .ac).");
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
        res.errorMessage = QStringLiteral("Failed to launch NGSpice process.");
        emit finished(res);
    }
}

} // namespace qucsse::simulation
