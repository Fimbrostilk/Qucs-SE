#include "qucsse/plotting/trace_measurements.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace qucsse::plotting {

TraceStats TraceMeasurements::compute(const EvaluatedTrace &trace,
                                      bool useWindow,
                                      double xMin,
                                      double xMax) {
    TraceStats stats;
    if (!trace.valid || trace.x.isEmpty() || trace.x.size() != trace.y.size()) {
        return stats;
    }

    double minV = std::numeric_limits<double>::max();
    double maxV = std::numeric_limits<double>::lowest();
    double sumArea = 0.0;
    double sumSqArea = 0.0;
    double totalDx = 0.0;
    double sumSimple = 0.0;
    double sumSqSimple = 0.0;
    qsizetype count = 0;

    qsizetype prevIdx = -1;
    for (qsizetype i = 0; i < trace.x.size(); ++i) {
        const double x = trace.x.at(i);
        const double y = trace.y.at(i);
        if (!std::isfinite(x) || !std::isfinite(y)) {
            continue;
        }
        if (useWindow && (x < xMin || x > xMax)) {
            continue;
        }

        minV = std::min(minV, y);
        maxV = std::max(maxV, y);
        sumSimple += y;
        sumSqSimple += y * y;
        ++count;

        if (prevIdx >= 0) {
            const double dx = x - trace.x.at(prevIdx);
            if (dx > 0.0) {
                const double yPrev = trace.y.at(prevIdx);
                sumArea += 0.5 * (yPrev + y) * dx;
                sumSqArea += 0.5 * (yPrev * yPrev + y * y) * dx;
                totalDx += dx;
            }
        }
        prevIdx = i;
    }

    if (count == 0) {
        return stats;
    }

    stats.valid = true;
    stats.minVal = minV;
    stats.maxVal = maxV;
    stats.peakToPeak = maxV - minV;

    if (totalDx > 1e-30) {
        stats.mean = sumArea / totalDx;
        stats.rms = std::sqrt(std::max(0.0, sumSqArea / totalDx));
    } else {
        stats.mean = sumSimple / static_cast<double>(count);
        stats.rms = std::sqrt(std::max(0.0, sumSqSimple / static_cast<double>(count)));
    }

    // Detect -3 dB cutoff frequency on dB traces
    if (trace.isDecibel && trace.x.size() >= 2) {
        stats.passbandGainDb = maxV;
        const double targetDb = maxV - 3.0102999566;
        for (qsizetype i = 1; i < trace.x.size(); ++i) {
            const double y0 = trace.y.at(i - 1);
            const double y1 = trace.y.at(i);
            const double x0 = trace.x.at(i - 1);
            const double x1 = trace.x.at(i);
            if (useWindow && (x1 < xMin || x0 > xMax)) {
                continue;
            }
            if ((y0 >= targetDb && y1 <= targetDb) || (y0 <= targetDb && y1 >= targetDb)) {
                const double dy = y1 - y0;
                const double t = (std::abs(dy) > 1e-12) ? ((targetDb - y0) / dy) : 0.0;
                if (x0 > 0.0 && x1 > 0.0) {
                    const double logF =
                        std::log10(x0) + t * (std::log10(x1) - std::log10(x0));
                    stats.cutoff3dBFreq = std::pow(10.0, logF);
                } else {
                    stats.cutoff3dBFreq = x0 + t * (x1 - x0);
                }
                stats.hasCutoff3dB = true;
                break;
            }
        }
    }

    return stats;
}

bool TraceMeasurements::sampleAtX(const EvaluatedTrace &trace, double xQuery, double &outY) {
    if (!trace.valid || trace.x.isEmpty() || trace.x.size() != trace.y.size()) {
        return false;
    }
    const qsizetype n = trace.x.size();
    if (n == 1) {
        outY = trace.y.first();
        return true;
    }

    // Check monotonic ascending (common case: transient, AC, forward DC)
    const bool ascending = (trace.x.last() > trace.x.first());
    bool strictlyMonotonic = true;
    for (qsizetype i = 1; i < n; ++i) {
        if (ascending ? (trace.x.at(i) < trace.x.at(i - 1))
                      : (trace.x.at(i) > trace.x.at(i - 1))) {
            strictlyMonotonic = false;
            break;
        }
    }

    if (strictlyMonotonic && ascending) {
        if (xQuery <= trace.x.first()) {
            outY = trace.y.first();
            return true;
        }
        if (xQuery >= trace.x.last()) {
            outY = trace.y.last();
            return true;
        }
        const auto it = std::lower_bound(trace.x.cbegin(), trace.x.cend(), xQuery);
        const qsizetype idx = std::distance(trace.x.cbegin(), it);
        if (idx <= 0) {
            outY = trace.y.first();
            return true;
        }
        const double x0 = trace.x.at(idx - 1);
        const double x1 = trace.x.at(idx);
        const double dx = x1 - x0;
        const double t = (std::abs(dx) > 1e-30) ? ((xQuery - x0) / dx) : 0.0;
        outY = trace.y.at(idx - 1) + t * (trace.y.at(idx) - trace.y.at(idx - 1));
        return true;
    }

    // Descending or non-monotonic X: find first bracketing segment, else nearest sample
    qsizetype nearestIdx = 0;
    double nearestDist = std::abs(trace.x.at(0) - xQuery);
    for (qsizetype i = 1; i < n; ++i) {
        const double x0 = trace.x.at(i - 1);
        const double x1 = trace.x.at(i);
        if ((x0 <= xQuery && xQuery <= x1) || (x1 <= xQuery && xQuery <= x0)) {
            const double dx = x1 - x0;
            const double t = (std::abs(dx) > 1e-30) ? ((xQuery - x0) / dx) : 0.0;
            outY = trace.y.at(i - 1) + t * (trace.y.at(i) - trace.y.at(i - 1));
            return true;
        }
        const double d = std::abs(x1 - xQuery);
        if (d < nearestDist) {
            nearestDist = d;
            nearestIdx = i;
        }
    }
    outY = trace.y.at(nearestIdx);
    return true;
}

} // namespace qucsse::plotting
