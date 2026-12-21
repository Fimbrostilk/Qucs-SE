#pragma once

#include "qucsse/simulation/simulation_dataset.h"

#include <QByteArray>
#include <QString>

#include <optional>

namespace qucsse::simulation {

class RawFileParser {
public:
    static std::optional<SimulationDataset> parseBytes(const QByteArray &data,
                                                       QString *errorMessage = nullptr);
    static std::optional<SimulationDataset> parseFile(const QString &filePath,
                                                      QString *errorMessage = nullptr);
};

} // namespace qucsse::simulation
