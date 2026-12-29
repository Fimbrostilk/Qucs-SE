#include "qucsse/simulation/simulation_dataset.h"

#include <QRegularExpression>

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
    bool found = false;
    if (isComplex) {
        for (const auto &v : complexValues) {
            const double mag = std::abs(v);
            if (std::isfinite(mag)) {
                m = std::min(m, mag);
                found = true;
            }
        }
    } else {
        for (double v : realValues) {
            if (std::isfinite(v)) {
                m = std::min(m, v);
                found = true;
            }
        }
    }
    return found ? m : 0.0;
}

double SimulationVector::maxMagnitude() const {
    if (pointCount() == 0) {
        return 0.0;
    }
    double m = std::numeric_limits<double>::lowest();
    bool found = false;
    if (isComplex) {
        for (const auto &v : complexValues) {
            const double mag = std::abs(v);
            if (std::isfinite(mag)) {
                m = std::max(m, mag);
                found = true;
            }
        }
    } else {
        for (double v : realValues) {
            if (std::isfinite(v)) {
                m = std::max(m, v);
                found = true;
            }
        }
    }
    return found ? m : 0.0;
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

    // 2. Standard analysis aliases with word-boundary matching so "ac" never matches
    //    "DC transfer characteristic" and "op" never matches unrelated substrings.
    static const QRegularExpression acWordRe(QStringLiteral("\\bac\\b"));
    static const QRegularExpression dcWordRe(QStringLiteral("\\bdc\\b"));
    static const QRegularExpression opWordRe(QStringLiteral("\\bop\\b"));

    if (key == QStringLiteral("ac")) {
        for (const auto &p : plots) {
            const QString pn = p.plotName.toLower();
            if (acWordRe.match(pn).hasMatch()) {
                return &p;
            }
        }
        // Fallback: complex plot that is not a DC transfer sweep
        for (const auto &p : plots) {
            const QString pn = p.plotName.toLower();
            if (p.isComplex && !dcWordRe.match(pn).hasMatch()) {
                return &p;
            }
        }
        return nullptr;
    }

    if (key == QStringLiteral("tran")) {
        for (const auto &p : plots) {
            if (p.plotName.toLower().contains(QStringLiteral("tran"))) {
                return &p;
            }
        }
        return nullptr;
    }

    if (key == QStringLiteral("dc")) {
        for (const auto &p : plots) {
            const QString pn = p.plotName.toLower();
            if (dcWordRe.match(pn).hasMatch() || pn.startsWith(QStringLiteral("dc"))) {
                return &p;
            }
        }
        return nullptr;
    }

    if (key == QStringLiteral("op")) {
        for (const auto &p : plots) {
            const QString pn = p.plotName.toLower();
            if (pn.contains(QStringLiteral("operating")) || opWordRe.match(pn).hasMatch()) {
                return &p;
            }
        }
        return nullptr;
    }

    // 3. Generic substring fallback for custom analyses (e.g. noise, sp, disto)
    for (const auto &p : plots) {
        if (p.plotName.toLower().contains(key)) {
            return &p;
        }
    }
    return nullptr;
}

} // namespace qucsse::simulation
