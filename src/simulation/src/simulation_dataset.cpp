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

const SimulationMeasurement *SimulationDataset::findMeasurement(const QString &name) const {
    for (const auto &m : measurements) {
        if (m.name.compare(name, Qt::CaseInsensitive) == 0) {
            return &m;
        }
    }
    return nullptr;
}

const SimulationPlot *SimulationDataset::findPlotByAlias(const QString &alias) const {
    const QString key = alias.trimmed().toLower();
    if (key.isEmpty()) {
        return plots.isEmpty() ? nullptr : &plots.first();
    }
    // 1. Exact plotName match
    for (const auto &p : plots) {
        if (p.plotName.compare(key, Qt::CaseInsensitive) == 0) {
            return &p;
        }
    }
    // 2. Standard analysis aliases: ac, tran, dc, op, noise, sp
    for (const auto &p : plots) {
        const QString pn = p.plotName.toLower();
        if (key == QStringLiteral("ac") && (pn.contains(QStringLiteral("ac")) || p.isComplex)) {
            return &p;
        }
        if (key == QStringLiteral("tran") && pn.contains(QStringLiteral("tran"))) {
            return &p;
        }
        if (key == QStringLiteral("dc") && pn.contains(QStringLiteral("dc"))) {
            return &p;
        }
        if (key == QStringLiteral("op") &&
            (pn.contains(QStringLiteral("operating")) || pn.contains(QStringLiteral("op")))) {
            return &p;
        }
        if (pn.contains(key)) {
            return &p;
        }
    }
    return nullptr;
}

} // namespace qucsse::simulation
