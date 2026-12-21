#include "qucsse/simulation/ngspice_backend.h"

#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>

namespace qucsse::simulation {

namespace {

QString queryNgspiceVersion(const QString &executablePath) {
    QProcess proc;
    proc.setProcessChannelMode(QProcess::MergedChannels);
    proc.start(executablePath, {QStringLiteral("--version")});
    if (!proc.waitForFinished(1500)) {
        proc.kill();
        return {};
    }
    const QString out = QString::fromUtf8(proc.readAllStandardOutput());
    static const QRegularExpression re(QStringLiteral(R"(ngspice-[0-9A-Za-z._-]+)"));
    const auto match = re.match(out);
    if (match.hasMatch()) {
        return match.captured(0);
    }
    return {};
}

} // namespace

NgspiceBackend::NgspiceBackend(QString executableOverride)
    : m_executableOverride(std::move(executableOverride)) {}

QString NgspiceBackend::id() const {
    return QStringLiteral("ngspice");
}

QString NgspiceBackend::displayName() const {
    return QStringLiteral("NGSpice");
}

SimulatorInfo NgspiceBackend::detect() const {
    SimulatorInfo info;
    info.id = id();
    info.displayName = displayName();

    if (!m_executableOverride.isEmpty()) {
        QFileInfo fi(m_executableOverride);
        if (fi.exists() && fi.isExecutable()) {
            info.executablePath = fi.absoluteFilePath();
            info.available = true;
            info.version = queryNgspiceVersion(info.executablePath);
            return info;
        }
        return info;
    }

    const QString found = QStandardPaths::findExecutable(QStringLiteral("ngspice"));
    info.executablePath = found;
    info.available = !found.isEmpty();
    if (info.available) {
        info.version = queryNgspiceVersion(found);
    }
    return info;
}

} // namespace qucsse::simulation
