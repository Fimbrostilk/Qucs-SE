#include "qucsse/simulation/simulation_dataset.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace qucsse::simulation {

qsizetype SimulationVector::pointCount() const {
    return isComplex ? complexValues.size() : realValues.size();
}

double SimulationVector::minMagnitude() const {
    if (pointCount() == 0) {
        return 0.0;
    }
    double m = std::numeric_limits<double>::max();
    if (isComplex) {
        for (const auto &v : complexValues) {
            m = std::min(m, std::abs(v));
        }
    } else {
        for (double v : realValues) {
            m = std::min(m, v);
        }
    }
    return m;
}

double SimulationVector::maxMagnitude() const {
    if (pointCount() == 0) {
        return 0.0;
    }
    double m = std::numeric_limits<double>::lowest();
    if (isComplex) {
        for (const auto &v : complexValues) {
            m = std::max(m, std::abs(v));
        }
    } else {
        for (double v : realValues) {
            m = std::max(m, v);
        }
    }
    return m;
}

const SimulationVector *SimulationPlot::findVector(const QString &name) const {
    for (const auto &vec : vectors) {
        if (vec.name.compare(name, Qt::CaseInsensitive) == 0) {
            return &vec;
        }
    }
    return nullptr;
}

} // namespace qucsse::simulation
