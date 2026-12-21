#pragma once

#include "qucsse/plotting/plot_model.h"

#include <QJsonObject>

#include <optional>

namespace qucsse::plotting {

class PlotSerializer {
public:
    static QJsonObject toJson(const PlotFigureConfig &config);
    static std::optional<PlotFigureConfig> fromJson(const QJsonObject &obj);
};

} // namespace qucsse::plotting
