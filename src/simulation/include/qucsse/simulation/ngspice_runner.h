#pragma once

#include "qucsse/simulation/ngspice_backend.h"
#include "qucsse/simulation/simulation_dataset.h"

#include <QObject>
#include <QProcess>
#include <QString>
#include <QTemporaryDir>

#include <memory>

namespace qucsse::simulation {

class NgspiceRunner : public QObject {
    Q_OBJECT

public:
    explicit NgspiceRunner(QObject *parent = nullptr, QString executableOverride = {});
    ~NgspiceRunner() override;

    bool isRunning() const;
    SimulatorInfo detectBackend() const;
    SimulatorInfo detectEngine(const QString &engineId) const;

public slots:
    void runNetlist(const QString &netlist, const QString &workingDirectory = {});
    void runNetlistForEngine(const QString &engineId,
                             const QString &netlist,
                             const QString &workingDirectory = {});
    void stop();

signals:
    void started();
    void outputReceived(const QString &chunk);
    void finished(const qucsse::simulation::SimulationRunResult &result);

private slots:
    void onReadyRead();
    void onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void onProcessError(QProcess::ProcessError error);

private:
    NgspiceBackend m_backend;
    QProcess *m_process = nullptr;
    std::unique_ptr<QTemporaryDir> m_tempDir;
    QString m_activeNetlistPath;
    QString m_activeRawPath;
    QString m_accumulatedLog;
    bool m_aborted = false;
};

} // namespace qucsse::simulation
