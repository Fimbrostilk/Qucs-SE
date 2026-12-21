#pragma once

#include "qucsse/plotting/expression_engine.h"

namespace qucsse::plotting {

enum class FftWindow {
    Rectangular,
    Hann,
    Blackman,
};

class FftEngine {
public:
    // Resamples a possibly non-uniform transient waveform onto a uniform power-of-2 grid,
    // applies the selected window, and computes the single-sided frequency spectrum.
    static EvaluatedTrace computeSpectrum(const EvaluatedTrace &timeTrace,
                                          FftWindow window = FftWindow::Hann,
                                          bool magnitudeInDb = true,
                                          int maxPoints = 8192);
};

} // namespace qucsse::plotting
