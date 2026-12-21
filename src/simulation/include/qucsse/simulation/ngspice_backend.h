#pragma once

#include "qucsse/simulation/simulator_backend.h"

namespace qucsse::simulation {

class NgspiceBackend final : public ISimulatorBackend {
public:
    explicit NgspiceBackend(QString executableOverride = {});

    QString id() const override;
    QString displayName() const override;
    SimulatorInfo detect() const override;

private:
    QString m_executableOverride;
};

} // namespace qucsse::simulation
