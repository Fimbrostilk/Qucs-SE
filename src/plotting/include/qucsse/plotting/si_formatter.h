#pragma once

#include <QString>

namespace qucsse::plotting {

class SiFormatter {
public:
    static QString format(double value, const QString &unit = {}, int precision = 4);
    static QString formatTick(double value, bool isLogAxis = false);
    static QString inferUnitFromType(const QString &vectorType);
};

} // namespace qucsse::plotting
