#include "qucsse/plotting/si_formatter.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace qucsse::plotting {

namespace {

struct SiPrefix {
    double scale;
    const char *symbol;
};

constexpr SiPrefix kPrefixes[] = {
    {1e12, "T"},  {1e9, "G"},   {1e6, "M"},   {1e3, "k"},   {1.0, ""},
    {1e-3, "m"},  {1e-6, "u"},  {1e-9, "n"},  {1e-12, "p"}, {1e-15, "f"},
};

QString trimTrailingZeros(QString s) {
    if (!s.contains(QLatin1Char('.')) ||
        s.contains(QLatin1Char('e'), Qt::CaseInsensitive)) {
        return s;
    }
    while (s.endsWith(QLatin1Char('0'))) {
        s.chop(1);
    }
    if (s.endsWith(QLatin1Char('.'))) {
        s.chop(1);
    }
    return s;
}

} // namespace

QString SiFormatter::format(double value, const QString &unit, int precision) {
    if (!std::isfinite(value)) {
        return QStringLiteral("NaN");
    }
    if (std::abs(value) < 1e-24) {
        return unit.isEmpty() ? QStringLiteral("0") : QStringLiteral("0 %1").arg(unit);
    }

    // Do not apply SI scaling to dB or degree units
    if (unit == QStringLiteral("dB") || unit == QStringLiteral("°") ||
        unit == QStringLiteral("deg")) {
        const QString num = trimTrailingZeros(QString::number(value, 'g', precision));
        return QStringLiteral("%1 %2").arg(num, unit);
    }

    const double absVal = std::abs(value);
    if (absVal < 1e15) {
        for (const auto &p : kPrefixes) {
            if (absVal >= p.scale * 0.999999) {
                const double scaled = value / p.scale;
                const QString num = trimTrailingZeros(QString::number(scaled, 'g', precision));
                const QString pref = QString::fromLatin1(p.symbol);
                if (pref.isEmpty() && unit.isEmpty()) {
                    return num;
                }
                if (unit.isEmpty()) {
                    return QStringLiteral("%1%2").arg(num, pref);
                }
                return QStringLiteral("%1 %2%3").arg(num, pref, unit);
            }
        }
    }

    const QString sci = QString::number(value, 'e', 2);
    return unit.isEmpty() ? sci : QStringLiteral("%1 %2").arg(sci, unit);
}

QString SiFormatter::formatComplex(std::complex<double> value,
                                   core::ComplexFormat fmt,
                                   const QString &unit,
                                   int precision) {
    constexpr double kRadToDeg = 180.0 / std::numbers::pi;
    const double re = value.real();
    const double im = value.imag();
    if (!std::isfinite(re) || !std::isfinite(im)) {
        return QStringLiteral("NaN");
    }

    const core::ComplexFormat eff =
        (fmt == core::ComplexFormat::Auto) ? core::ComplexFormat::Polar : fmt;

    auto formatPolar = [&]() {
        const double mag = std::abs(value);
        const double deg = std::atan2(im, re) * kRadToDeg;
        const QString magStr = format(mag, unit, precision);
        const QString angStr = trimTrailingZeros(QString::number(deg, 'f', std::min(precision, 2)));
        return QStringLiteral("%1 ∠ %2°").arg(magStr, angStr);
    };

    auto formatRect = [&]() {
        const QString reStr = format(re, QString(), precision);
        const QString imAbsStr = format(std::abs(im), QString(), precision);
        const QString sign = (im >= 0.0) ? QStringLiteral(" + j") : QStringLiteral(" - j");
        const QString core = reStr + sign + imAbsStr;
        return unit.isEmpty() ? core : QStringLiteral("(%1) %2").arg(core, unit);
    };

    auto formatDbAngle = [&]() {
        const double mag = std::max(std::abs(value), 1e-30);
        const double db = 20.0 * std::log10(mag);
        const double deg = std::atan2(im, re) * kRadToDeg;
        const QString dbStr = trimTrailingZeros(QString::number(db, 'f', std::min(precision, 2)));
        const QString angStr = trimTrailingZeros(QString::number(deg, 'f', std::min(precision, 2)));
        return QStringLiteral("%1 dB ∠ %2°").arg(dbStr, angStr);
    };

    switch (eff) {
    case core::ComplexFormat::Rectangular:
        return formatRect();
    case core::ComplexFormat::Both:
        return QStringLiteral("%1  (%2)").arg(formatPolar(), formatRect());
    case core::ComplexFormat::DbAngle:
        return formatDbAngle();
    case core::ComplexFormat::Polar:
    case core::ComplexFormat::Auto:
    default:
        return formatPolar();
    }
}

QString SiFormatter::formatTick(double value, bool isLogAxis) {
    if (!std::isfinite(value)) {
        return QStringLiteral("?");
    }
    if (std::abs(value) < 1e-18) {
        return QStringLiteral("0");
    }
    return format(value, {}, isLogAxis ? 2 : 3);
}

QString SiFormatter::inferUnitFromType(const QString &vectorType) {
    const QString t = vectorType.trimmed().toLower();
    if (t == QStringLiteral("voltage")) {
        return QStringLiteral("V");
    }
    if (t == QStringLiteral("current")) {
        return QStringLiteral("A");
    }
    if (t == QStringLiteral("time")) {
        return QStringLiteral("s");
    }
    if (t == QStringLiteral("frequency")) {
        return QStringLiteral("Hz");
    }
    return {};
}

} // namespace qucsse::plotting
