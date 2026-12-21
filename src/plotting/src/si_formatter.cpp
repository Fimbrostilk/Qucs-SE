#include "qucsse/plotting/si_formatter.h"

#include <cmath>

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
    if (!s.contains(QLatin1Char('.'))) {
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

    const QString sci = QString::number(value, 'e', 2);
    return unit.isEmpty() ? sci : QStringLiteral("%1 %2").arg(sci, unit);
}

QString SiFormatter::formatTick(double value, bool isLogAxis) {
    if (!std::isfinite(value)) {
        return QStringLiteral("?");
    }
    if (std::abs(value) < 1e-18) {
        return QStringLiteral("0");
    }

    if (isLogAxis) {
        return format(value, {}, 3);
    }
    return format(value, {}, 3);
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
