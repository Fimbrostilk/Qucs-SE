#include "qucsse/integrations/python_bridge.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTimer>
#include <QStringList>

namespace qucsse::integrations {

namespace {

QString envPythonInDir(const QString &dirPath) {
    if (dirPath.isEmpty()) {
        return {};
    }
    const QDir dir(dirPath);
    const QStringList candidates = {
        dir.filePath(QStringLiteral("bin/python")),
        dir.filePath(QStringLiteral("Scripts/python.exe")),
        dir.filePath(QStringLiteral("python.exe")),
    };
    for (const QString &c : candidates) {
        if (QFileInfo::exists(c) && QFileInfo(c).isExecutable()) {
            return QFileInfo(c).absoluteFilePath();
        }
    }
    return {};
}

#ifdef Q_OS_WIN
bool isUsablePythonExecutable(const QString &path) {
    if (path.isEmpty()) {
        return false;
    }
    // Windows 10/11 ships 0-byte App Execution Alias stubs under
    // %LOCALAPPDATA%\Microsoft\WindowsApps\python*.exe that exit with code 9009
    // when Microsoft Store Python is not installed. Probe WindowsApps paths so we
    // skip broken stubs while keeping genuine Store Python installs working.
    const QString normalized = QDir::fromNativeSeparators(path);
    if (normalized.contains(QStringLiteral("/Microsoft/WindowsApps/"), Qt::CaseInsensitive)) {
        QProcess proc;
        proc.start(path, {QStringLiteral("--version")});
        if (!proc.waitForFinished(1500)) {
            proc.kill();
            proc.waitForFinished(500);
            return false;
        }
        return proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0;
    }
    return true;
}
#endif

QString findSystemPythonInPath() {
#ifdef Q_OS_WIN
    const QStringList pathDirs =
        QProcessEnvironment::systemEnvironment()
            .value(QStringLiteral("PATH"))
            .split(QDir::listSeparator(), Qt::SkipEmptyParts);
    for (const QString &name : {QStringLiteral("python3"), QStringLiteral("python")}) {
        for (const QString &dir : pathDirs) {
            const QString found = QStandardPaths::findExecutable(name, {dir});
            if (!found.isEmpty() && isUsablePythonExecutable(found)) {
                return found;
            }
        }
    }

    // Fallback to standard Windows Python installation directories
    const QString localApp = qEnvironmentVariable("LOCALAPPDATA");
    const QStringList searchRoots = {
        localApp + QStringLiteral("/Programs/Python"),
        QStringLiteral("C:/Program Files"),
        QStringLiteral("C:/"),
    };
    for (const QString &rootPath : searchRoots) {
        QDir root(rootPath);
        if (!root.exists()) {
            continue;
        }
        const QStringList subdirs = root.entryList(
            {QStringLiteral("Python*")}, QDir::Dirs | QDir::NoDotAndDotDot,
            QDir::Name | QDir::Reversed);
        for (const QString &sub : subdirs) {
            const QString cand = root.filePath(sub + QStringLiteral("/python.exe"));
            if (QFileInfo::exists(cand) && QFileInfo(cand).isExecutable()) {
                return QFileInfo(cand).absoluteFilePath();
            }
        }
    }
    return {};
#else
    QString sysPy = QStandardPaths::findExecutable(QStringLiteral("python3"));
    if (sysPy.isEmpty()) {
        sysPy = QStandardPaths::findExecutable(QStringLiteral("python"));
    }
    return sysPy;
#endif
}

QString venvPythonInDir(const QString &dirPath) {
    if (dirPath.isEmpty()) {
        return {};
    }
    const QDir dir(dirPath);
    const QStringList candidates = {
        dir.filePath(QStringLiteral(".venv/bin/python")),
        dir.filePath(QStringLiteral("venv/bin/python")),
        dir.filePath(QStringLiteral(".venv/Scripts/python.exe")),
        dir.filePath(QStringLiteral("venv/Scripts/python.exe")),
    };
    for (const QString &c : candidates) {
        if (QFileInfo::exists(c) && QFileInfo(c).isExecutable()) {
            return QFileInfo(c).absoluteFilePath();
        }
    }
    return {};
}

QString normalizeLatexDir(const QString &path) {
    const QString cleaned = path.trimmed();
    if (cleaned.isEmpty()) {
        return {};
    }
    const QFileInfo fi(cleaned);
    if (fi.isFile()) {
        return fi.absolutePath();
    }
    if (fi.isDir()) {
        return fi.absoluteFilePath();
    }
    return cleaned;
}

QProcessEnvironment buildWorkerEnvironment(const QString &latexBinDir = QString()) {
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QString pkgDir = PythonBridge::pythonPackageDir();
    if (!pkgDir.isEmpty()) {
        const QString existing = env.value(QStringLiteral("PYTHONPATH"));
        if (existing.isEmpty()) {
            env.insert(QStringLiteral("PYTHONPATH"), pkgDir);
        } else {
            env.insert(QStringLiteral("PYTHONPATH"), pkgDir + QDir::listSeparator() + existing);
        }
    }
    const QString texDir = normalizeLatexDir(latexBinDir);
    if (!texDir.isEmpty()) {
        const QString existingPath = env.value(QStringLiteral("PATH"));
        if (existingPath.isEmpty()) {
            env.insert(QStringLiteral("PATH"), texDir);
        } else {
            env.insert(QStringLiteral("PATH"), texDir + QDir::listSeparator() + existingPath);
        }
    }
    env.insert(QStringLiteral("PYTHONUNBUFFERED"), QStringLiteral("1"));
    env.insert(QStringLiteral("PYTHONUTF8"), QStringLiteral("1"));
    return env;
}

PythonEnvironmentInfo parsePingResult(const QJsonObject &result, const QString &fallbackExec) {
    PythonEnvironmentInfo info;
    info.available = true;
    info.executable = result.value(QStringLiteral("executable")).toString(fallbackExec);
    info.pythonVersion = result.value(QStringLiteral("python_version")).toString();
    info.hasLatex = result.value(QStringLiteral("has_latex")).toBool(false);
    info.hasDvisvgm = result.value(QStringLiteral("has_dvisvgm")).toBool(false);

    const QJsonObject pkgs = result.value(QStringLiteral("packages")).toObject();
    for (auto it = pkgs.constBegin(); it != pkgs.constEnd(); ++it) {
        if (it.value().isString() && !it.value().toString().isEmpty()) {
            info.packages.insert(it.key(), it.value().toString());
        }
    }
    return info;
}

} // namespace

QString PythonEnvironmentInfo::summaryString() const {
    if (!available) {
        return errorMessage.isEmpty() ? QStringLiteral("Python unavailable") : errorMessage;
    }
    QStringList parts;
    parts << QStringLiteral("Python %1").arg(pythonVersion);
    if (hasPackage(QStringLiteral("lcapy"))) {
        parts << QStringLiteral("lcapy %1").arg(packages.value(QStringLiteral("lcapy")));
    } else {
        parts << QStringLiteral("lcapy: missing");
    }
    if (hasPackage(QStringLiteral("sympy"))) {
        parts << QStringLiteral("sympy %1").arg(packages.value(QStringLiteral("sympy")));
    }
    if (hasLatex && hasDvisvgm) {
        parts << QStringLiteral("LaTeX+SVG ready");
    } else {
        parts << QStringLiteral("LaTeX SVG: missing");
    }
    return parts.join(QStringLiteral(" • "));
}

PythonBridge::PythonBridge(QObject *parent) : QObject(parent) {
    m_pythonExecutable = detectBestPythonExecutable();
}

PythonBridge::~PythonBridge() {
    stop();
}

void PythonBridge::setPythonExecutable(const QString &executablePath) {
    const QString cleaned = executablePath.trimmed();
    const QString resolved = cleaned.isEmpty() ? detectBestPythonExecutable() : cleaned;
    if (resolved == m_pythonExecutable && isRunning()) {
        return;
    }
    m_pythonExecutable = resolved;
    m_envInfo = PythonEnvironmentInfo{};
    m_envInfo.executable = m_pythonExecutable;
    restart();
}

void PythonBridge::setLatexBinDir(const QString &binDirOrExe) {
    const QString normalized = normalizeLatexDir(binDirOrExe);
    if (normalized == m_latexBinDir) {
        return;
    }
    m_latexBinDir = normalized;
    if (isRunning()) {
        restart();
    }
}

QString PythonBridge::detectBestLatexBinDir() {
    for (const QString &bin : {QStringLiteral("dvisvgm"), QStringLiteral("latex"),
                               QStringLiteral("pdflatex")}) {
        const QString found = QStandardPaths::findExecutable(bin);
        if (!found.isEmpty()) {
            return QFileInfo(found).absolutePath();
        }
    }
#ifdef Q_OS_WIN
    const QString localApp = qEnvironmentVariable("LOCALAPPDATA");
    const QStringList winCandidates = {
        localApp + QStringLiteral("/Programs/MiKTeX/miktex/bin/x64"),
        QStringLiteral("C:/Program Files/MiKTeX/miktex/bin/x64"),
        QStringLiteral("C:/texlive/2025/bin/windows"),
        QStringLiteral("C:/texlive/2024/bin/windows"),
        QStringLiteral("C:/texlive/2023/bin/windows"),
    };
    for (const QString &dir : winCandidates) {
        if (QFileInfo::exists(QDir(dir).filePath(QStringLiteral("dvisvgm.exe")))) {
            return QFileInfo(dir).absoluteFilePath();
        }
    }
#endif
    return {};
}

bool PythonBridge::isRunning() const {
    return m_process && m_process->state() == QProcess::Running;
}

QString PythonBridge::pythonPackageDir() {
    QStringList candidates;
    const QString appDir = QCoreApplication::applicationDirPath();
    if (!appDir.isEmpty()) {
        candidates << QDir(appDir).filePath(QStringLiteral("../share/qucs-se/python"));
        candidates << QDir(appDir).filePath(QStringLiteral("python"));
    }
#ifdef QUCSSE_SOURCE_PYTHON_DIR
    candidates << QStringLiteral(QUCSSE_SOURCE_PYTHON_DIR);
#endif
    candidates << QDir::current().filePath(QStringLiteral("python"));

    for (const QString &cand : candidates) {
        if (QFileInfo::exists(QDir(cand).filePath(QStringLiteral("qucsse_py/__init__.py")))) {
            return QFileInfo(cand).absoluteFilePath();
        }
    }
    return {};
}

QString PythonBridge::detectBestPythonExecutable(const QString &projectDir) {
    // 1. Project directory and up to 3 parent directories for .venv / venv
    if (!projectDir.isEmpty()) {
        QDir cur(projectDir);
        for (int depth = 0; depth < 4; ++depth) {
            const QString found = venvPythonInDir(cur.absolutePath());
            if (!found.isEmpty()) {
                return found;
            }
            if (!cur.cdUp()) {
                break;
            }
        }
    }

    // 2. Active VIRTUAL_ENV or CONDA_PREFIX
    const QString venvEnv = qEnvironmentVariable("VIRTUAL_ENV");
    if (!venvEnv.isEmpty()) {
        const QString p = envPythonInDir(venvEnv);
        if (!p.isEmpty()) {
            return p;
        }
    }
    const QString condaEnv = qEnvironmentVariable("CONDA_PREFIX");
    if (!condaEnv.isEmpty()) {
        const QString p = envPythonInDir(condaEnv);
        if (!p.isEmpty()) {
            return p;
        }
    }

    // 3. Home-level .venv
    const QString homeVenv = venvPythonInDir(QDir::homePath());
    if (!homeVenv.isEmpty()) {
        return homeVenv;
    }

    // 4. System python3 / python in PATH (skipping broken Windows Store stubs)
    return findSystemPythonInPath();
}

PythonEnvironmentInfo PythonBridge::probeExecutableSync(const QString &executablePath,
                                                        int timeoutMs,
                                                        const QString &latexBinDir) {
    PythonEnvironmentInfo info;
    const QString exec =
        executablePath.trimmed().isEmpty() ? detectBestPythonExecutable() : executablePath.trimmed();
    info.executable = exec;
    if (exec.isEmpty()) {
        info.errorMessage = QStringLiteral("No Python interpreter found.");
        return info;
    }
    const QString pkgDir = pythonPackageDir();
    if (pkgDir.isEmpty()) {
        info.errorMessage = QStringLiteral("Qucs-SE companion python/ directory not found.");
        return info;
    }

    QProcess proc;
    proc.setProcessEnvironment(buildWorkerEnvironment(latexBinDir));
    proc.start(exec, {QStringLiteral("-u"), QStringLiteral("-m"), QStringLiteral("qucsse_py.worker")});
    if (!proc.waitForStarted(timeoutMs)) {
        info.errorMessage = QStringLiteral("Failed to launch '%1': %2")
                                .arg(exec, proc.errorString());
        return info;
    }

    const QByteArray payload =
        QByteArrayLiteral("{\"id\":1,\"method\":\"ping\",\"params\":{}}\n"
                          "{\"id\":2,\"method\":\"shutdown\",\"params\":{}}\n");
    proc.write(payload);
    proc.closeWriteChannel();

    if (!proc.waitForFinished(timeoutMs)) {
        proc.kill();
        proc.waitForFinished(500);
        info.errorMessage = QStringLiteral("Timed out probing Python environment.");
        return info;
    }

    const QByteArray out = proc.readAllStandardOutput();
    const QList<QByteArray> lines = out.split('\n');
    for (const QByteArray &line : lines) {
        if (line.trimmed().isEmpty()) {
            continue;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(line);
        if (!doc.isObject()) {
            continue;
        }
        const QJsonObject obj = doc.object();
        if (obj.value(QStringLiteral("id")).toInt() == 1 &&
            obj.value(QStringLiteral("ok")).toBool()) {
            return parsePingResult(obj.value(QStringLiteral("result")).toObject(), exec);
        }
    }

    const QString errOut = QString::fromUtf8(proc.readAllStandardError()).trimmed();
    info.errorMessage = errOut.isEmpty()
                            ? QStringLiteral("Worker exited without a valid ping response.")
                            : errOut;
    return info;
}

bool PythonBridge::ensureStarted(QString *errorMessage) {
    if (isRunning()) {
        return true;
    }
    if (m_pythonExecutable.isEmpty()) {
        m_pythonExecutable = detectBestPythonExecutable();
    }
    if (m_pythonExecutable.isEmpty()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("No Python interpreter configured or found in PATH.");
        }
        return false;
    }
    const QString pkgDir = pythonPackageDir();
    if (pkgDir.isEmpty()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Qucs-SE companion python/ package directory not found.");
        }
        return false;
    }

    if (m_process) {
        m_process->disconnect(this);
        m_process->deleteLater();
        m_process = nullptr;
    }
    m_stdoutBuffer.clear();
    m_stderrTail.clear();

    m_process = new QProcess(this);
    m_process->setProcessEnvironment(buildWorkerEnvironment(m_latexBinDir));
    connect(m_process, &QProcess::readyReadStandardOutput, this, &PythonBridge::onReadyReadStdout);
    connect(m_process, &QProcess::readyReadStandardError, this, &PythonBridge::onReadyReadStderr);
    connect(m_process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            &PythonBridge::onProcessFinished);

    m_process->start(m_pythonExecutable,
                     {QStringLiteral("-u"), QStringLiteral("-m"), QStringLiteral("qucsse_py.worker")});
    if (!m_process->waitForStarted(3000)) {
        const QString err = QStringLiteral("Failed to start Python worker (%1): %2")
                                .arg(m_pythonExecutable, m_process->errorString());
        if (errorMessage) {
            *errorMessage = err;
        }
        m_envInfo = PythonEnvironmentInfo{};
        m_envInfo.executable = m_pythonExecutable;
        m_envInfo.errorMessage = err;
        emit environmentReady(m_envInfo);
        m_process->deleteLater();
        m_process = nullptr;
        return false;
    }

    emit workerStateChanged(true);
    return true;
}

quint64 PythonBridge::ping() {
    m_pendingPingId = sendRequest(QStringLiteral("ping"), {});
    return m_pendingPingId;
}

quint64 PythonBridge::sendRequest(const QString &method, const QJsonObject &params) {
    const quint64 reqId = m_nextRequestId++;
    QString startErr;
    if (!ensureStarted(&startErr)) {
        // Defer error delivery so callers can register reqId before receiving responseReceived.
        QTimer::singleShot(0, this, [this, reqId, startErr]() {
            if (reqId == m_pendingPingId && reqId != 0) {
                m_pendingPingId = 0;
            }
            emit responseReceived(reqId, {}, startErr);
        });
        return reqId;
    }

    QJsonObject payload;
    payload.insert(QStringLiteral("id"), static_cast<qint64>(reqId));
    payload.insert(QStringLiteral("method"), method);
    payload.insert(QStringLiteral("params"), params);

    const QByteArray line = QJsonDocument(payload).toJson(QJsonDocument::Compact) + '\n';
    m_pendingIds.insert(reqId);
    m_process->write(line);
    return reqId;
}

void PythonBridge::interrupt() {
    if (m_process) {
        m_process->disconnect(this);
        if (m_process->state() == QProcess::Running) {
            m_process->kill();
            m_process->waitForFinished(500);
        }
        m_process->deleteLater();
        m_process = nullptr;
    }
    m_stdoutBuffer.clear();
    m_stderrTail.clear();
    failAllPending(QStringLiteral("Execution interrupted by user."));
    emit workerStateChanged(false);
    ping();
}

void PythonBridge::restart() {
    stop();
    ping();
}

void PythonBridge::stop() {
    if (!m_process) {
        return;
    }
    m_process->disconnect(this);
    if (m_process->state() == QProcess::Running) {
        m_process->write(QByteArrayLiteral("{\"id\":0,\"method\":\"shutdown\",\"params\":{}}\n"));
        m_process->closeWriteChannel();
        if (!m_process->waitForFinished(800)) {
            m_process->terminate();
            if (!m_process->waitForFinished(500)) {
                m_process->kill();
                m_process->waitForFinished(300);
            }
        }
    }
    m_process->deleteLater();
    m_process = nullptr;
    m_stdoutBuffer.clear();
    m_stderrTail.clear();
    failAllPending(QStringLiteral("Python worker stopped."));
    emit workerStateChanged(false);
}

void PythonBridge::onReadyReadStdout() {
    if (!m_process) {
        return;
    }
    m_stdoutBuffer.append(m_process->readAllStandardOutput());
    while (true) {
        const qsizetype nl = m_stdoutBuffer.indexOf('\n');
        if (nl < 0) {
            break;
        }
        const QByteArray line = m_stdoutBuffer.left(nl).trimmed();
        m_stdoutBuffer.remove(0, nl + 1);
        if (line.isEmpty()) {
            continue;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(line);
        if (!doc.isObject()) {
            continue;
        }
        const QJsonObject obj = doc.object();
        const quint64 reqId = static_cast<quint64>(obj.value(QStringLiteral("id")).toInteger(0));

        // Streaming notification (e.g. live stdout/stderr from exec_cell)
        if (obj.contains(QStringLiteral("event"))) {
            const QString evType = obj.value(QStringLiteral("event")).toString();
            const QJsonObject payload = obj.value(QStringLiteral("payload")).toObject();
            emit streamEventReceived(reqId, evType, payload);
            continue;
        }

        m_pendingIds.remove(reqId);

        const bool ok = obj.value(QStringLiteral("ok")).toBool(false);
        const QJsonObject result = obj.value(QStringLiteral("result")).toObject();
        const QString err = ok ? QString() : obj.value(QStringLiteral("error")).toString();

        if (reqId == m_pendingPingId && reqId != 0) {
            m_pendingPingId = 0;
            if (ok) {
                m_envInfo = parsePingResult(result, m_pythonExecutable);
            } else {
                m_envInfo = PythonEnvironmentInfo{};
                m_envInfo.executable = m_pythonExecutable;
                m_envInfo.errorMessage = err;
            }
            emit environmentReady(m_envInfo);
        }
        emit responseReceived(reqId, result, err);
    }
}

void PythonBridge::onReadyReadStderr() {
    if (!m_process) {
        return;
    }
    const QByteArray chunk = m_process->readAllStandardError();
    if (chunk.isEmpty()) {
        return;
    }
    // Continuously drain stderr to prevent OS pipe buffer deadlocks, retaining the latest tail.
    constexpr qsizetype kMaxTailBytes = 16384;
    m_stderrTail.append(chunk);
    if (m_stderrTail.size() > kMaxTailBytes) {
        m_stderrTail = m_stderrTail.right(kMaxTailBytes);
    }
}

void PythonBridge::onProcessFinished() {
    onReadyReadStderr();
    QString errMsg = QStringLiteral("Python worker terminated unexpectedly.");
    const QString stderrText = QString::fromUtf8(m_stderrTail).trimmed();
    if (!stderrText.isEmpty()) {
        errMsg += QLatin1Char('\n') + stderrText;
    }
    m_stderrTail.clear();
    failAllPending(errMsg);
    emit workerStateChanged(false);
}

void PythonBridge::failAllPending(const QString &reason) {
    const QList<quint64> ids = m_pendingIds.values();
    m_pendingIds.clear();
    for (quint64 id : ids) {
        if (id == m_pendingPingId) {
            m_pendingPingId = 0;
            m_envInfo = PythonEnvironmentInfo{};
            m_envInfo.executable = m_pythonExecutable;
            m_envInfo.errorMessage = reason;
            emit environmentReady(m_envInfo);
        }
        emit responseReceived(id, {}, reason);
    }
}

} // namespace qucsse::integrations
