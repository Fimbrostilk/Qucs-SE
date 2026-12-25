#pragma once

#include "qucsse/simulation/simulator_backend.h"

#include <QList>
#include <QString>

namespace qucsse::simulation {

enum class EngineKind {
    SpiceCli,
    PythonSymbolic,
};

struct SimulationEngineSpec {
    QString id;
    QString displayName;
    EngineKind kind = EngineKind::SpiceCli;
    QString netlistHighlightMode = QStringLiteral("SPICE");
    QString defaultFileExtension = QStringLiteral("cir");
    QString description;
};

class SimulationEngineRegistry {
public:
    static QList<SimulationEngineSpec> allEngines();
    static SimulationEngineSpec findEngine(const QString &engineId);
    static SimulatorInfo detectCliEngine(const QString &engineId,
                                         const QString &executableOverride = {});
};

} // namespace qucsse::simulation
