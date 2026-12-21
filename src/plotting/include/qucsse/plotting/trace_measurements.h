#pragma once

#include "qucsse/plotting/expression_engine.h"

namespace qucsse::plotting {

struct TraceStats {
    bool valid = false;
    double minVal = 0.0;
    double maxVal = 0.0;
    double peakToPeak = 0.0;
    double mean = 0.0;
    double rms = 0.0;

    bool hasCutoff3dB = false;
    double passbandGainDb = 0.0;
    double cutoff3dBFreq = 0.0;
};

class TraceMeasurements {
public:
    static TraceStats compute(const EvaluatedTrace &trace,
                              bool useWindow = false,
                              double xMin = 0.0,
                              double xMax = 0.0);

    static bool sampleAtX(const EvaluatedTrace &trace, double xQuery, double &outY);
};

} // namespace qucsse::plotting
