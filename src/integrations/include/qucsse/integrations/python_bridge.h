#pragma once

#include <QJsonObject>
#include <QMap>
#include <QObject>
#include <QSet>
#include <QString>

class QProcess;

namespace qucsse::integrations {

struct PythonEnvironmentInfo {
    bool available = false;
    QString executable;
    QString pythonVersion;
    QMap<QString, QString> packages;
    bool hasLatex = false;
    bool hasDvisvgm = false;
    QString errorMessage;

    bool hasPackage(const QString &name) const { return !packages.value(name).isEmpty(); }
    QString summaryString() const;
};

class PythonBridge : public QObject {
    Q_OBJECT

public:
    explicit PythonBridge(QObject *parent = nullptr);
    ~PythonBridge() override;

    void setPythonExecutable(const QString &executablePath);
    QString pythonExecutable() const { return m_pythonExecutable; }
    void setLatexBinDir(const QString &binDirOrExe);
    QString latexBinDir() const { return m_latexBinDir; }
    PythonEnvironmentInfo environmentInfo() const { return m_envInfo; }
    bool isRunning() const;

    quint64 ping();
    quint64 sendRequest(const QString &method, const QJsonObject &params);
    void interrupt();
    void restart();
    void stop();

    static QString pythonPackageDir();
    static QString detectBestPythonExecutable(const QString &projectDir = QString());
    static QString detectBestLatexBinDir();
    static PythonEnvironmentInfo probeExecutableSync(const QString &executablePath,
                                                     int timeoutMs = 4500,
                                                     const QString &latexBinDir = QString());

signals:
    void environmentReady(const qucsse::integrations::PythonEnvironmentInfo &info);
    void streamEventReceived(quint64 requestId, const QString &eventType, const QJsonObject &payload);
    void responseReceived(quint64 requestId, const QJsonObject &result, const QString &error);
    void workerStateChanged(bool running);

private:
    bool ensureStarted(QString *errorMessage = nullptr);
    void onReadyReadStdout();
    void onReadyReadStderr();
    void onProcessFinished();
    void failAllPending(const QString &reason);

    QString m_pythonExecutable;
    QString m_latexBinDir;
    PythonEnvironmentInfo m_envInfo;
    QProcess *m_process = nullptr;
    QByteArray m_stdoutBuffer;
    QByteArray m_stderrTail;
    quint64 m_nextRequestId = 1;
    quint64 m_pendingPingId = 0;
    QSet<quint64> m_pendingIds;
};

} // namespace qucsse::integrations
