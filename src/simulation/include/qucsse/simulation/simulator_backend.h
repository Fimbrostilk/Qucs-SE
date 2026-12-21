#pragma once

#include <QString>

namespace qucsse::simulation {

struct SimulatorInfo {
    QString id;
    QString displayName;
    QString executablePath;
    QString version;
    bool available = false;
};

class ISimulatorBackend {
public:
    virtual ~ISimulatorBackend() = default;

    virtual QString id() const = 0;
    virtual QString displayName() const = 0;
    virtual SimulatorInfo detect() const = 0;
};

} // namespace qucsse::simulation
