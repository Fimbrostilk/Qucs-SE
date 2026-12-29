#include "qucsse/plotting/fft_engine.h"

#include "qucsse/plotting/trace_measurements.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>
#include <vector>

namespace qucsse::plotting {

namespace {

constexpr double kPi = std::numbers::pi;

void fftRadix2(std::vector<std::complex<double>> &a) {
    const size_t n = a.size();
    if (n <= 1) {
        return;
    }

    // Bit-reversal permutation
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) {
            j ^= bit;
        }
        j ^= bit;
        if (i < j) {
            std::swap(a[i], a[j]);
        }
    }

    // Iterative Cooley-Tukey butterflies
    for (size_t len = 2; len <= n; len <<= 1) {
        const double ang = -2.0 * kPi / static_cast<double>(len);
        const std::complex<double> wlen(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len) {
            std::complex<double> w(1.0, 0.0);
            const size_t half = len >> 1;
            for (size_t j = 0; j < half; ++j) {
                const std::complex<double> u = a[i + j];
                const std::complex<double> v = a[i + j + half] * w;
                a[i + j] = u + v;
                a[i + j + half] = u - v;
                w *= wlen;
            }
        }
    }
}

double windowWeight(FftWindow win, int i, int n) {
    if (n <= 1) {
        return 1.0;
    }
    const double ratio = static_cast<double>(i) / static_cast<double>(n - 1);
    switch (win) {
    case FftWindow::Rectangular:
        return 1.0;
    case FftWindow::Hann:
        return 0.5 * (1.0 - std::cos(2.0 * kPi * ratio));
    case FftWindow::Blackman:
        return 0.42 - 0.5 * std::cos(2.0 * kPi * ratio) + 0.08 * std::cos(4.0 * kPi * ratio);
    }
    return 1.0;
}

} // namespace

EvaluatedTrace FftEngine::computeSpectrum(const EvaluatedTrace &timeTrace,
                                          FftWindow window,
                                          bool magnitudeInDb,
                                          int maxPoints) {
    EvaluatedTrace out;
    if (!timeTrace.valid || timeTrace.x.size() < 4) {
        out.error = QStringLiteral("FFT requires at least 4 transient samples.");
        return out;
    }

    const double tStart = timeTrace.x.first();
    const double tEnd = timeTrace.x.last();
    const double duration = tEnd - tStart;
    if (!std::isfinite(duration) || duration <= 1e-18) {
        out.error = QStringLiteral("Invalid transient time span for FFT.");
        return out;
    }

    // Choose next power of 2 up to maxPoints (at least 64)
    const int cappedMax = std::clamp(maxPoints, 64, 65536);
    int n = 64;
    while (n < timeTrace.x.size() && (n << 1) <= cappedMax) {
        n <<= 1;
    }

    const double dt = duration / static_cast<double>(n);
    std::vector<std::complex<double>> buf(static_cast<size_t>(n));
    double winSum = 0.0;

    for (int i = 0; i < n; ++i) {
        const double t = tStart + static_cast<double>(i) * dt;
        double sample = 0.0;
        TraceMeasurements::sampleAtX(timeTrace, t, sample);
        const double w = windowWeight(window, i, n);
        winSum += w;
        buf[static_cast<size_t>(i)] = std::complex<double>(sample * w, 0.0);
    }

    fftRadix2(buf);

    const double fs = 1.0 / dt;
    const int bins = n / 2;
    const double normFactor = (winSum > 1e-30) ? (1.0 / winSum) : (1.0 / static_cast<double>(n));

    out.x.reserve(bins);
    out.y.reserve(bins);
    out.complexY.reserve(bins);
    out.isComplex = true;

    for (int k = 0; k < bins; ++k) {
        const double freq = static_cast<double>(k) * (fs / static_cast<double>(n));
        // Single-sided amplitude scaling (2x for non-DC bins)
        const double scale = (k == 0) ? normFactor : (2.0 * normFactor);
        const std::complex<double> c = buf[static_cast<size_t>(k)] * scale;
        const double mag = std::abs(c);

        out.x.push_back(freq);
        out.complexY.push_back(c);
        if (magnitudeInDb) {
            out.y.push_back(20.0 * std::log10(std::max(mag, 1e-15)));
        } else {
            out.y.push_back(mag);
        }
    }

    out.xUnit = QStringLiteral("Hz");
    out.yUnit = magnitudeInDb ? QStringLiteral("dB") : timeTrace.yUnit;
    out.isDecibel = magnitudeInDb;
    out.valid = true;
    return out;
}

} // namespace qucsse::plotting
