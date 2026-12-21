#include "qucsse/simulation/ngspice_backend.h"

#include <QFileInfo>
#include <QStandardPaths>

namespace qucsse::simulation {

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
            return info;
        }
        return info;
    }

    const QString found = QStandardPaths::findExecutable(QStringLiteral("ngspice"));
    info.executablePath = found;
    info.available = !found.isEmpty();
    return info;
}

} // namespace qucsse::simulation
