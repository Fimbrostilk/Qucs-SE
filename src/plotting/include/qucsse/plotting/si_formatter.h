#pragma once

#include "qucsse/core/schematic_document.h"

#include <QString>

#include <complex>

namespace qucsse::plotting {

class SiFormatter {
public:
    static QString format(double value, const QString &unit = {}, int precision = 4);
    static QString formatComplex(std::complex<double> value,
                                 core::ComplexFormat format,
                                 const QString &unit = {},
                                 int precision = 4);
    static QString formatTick(double value, bool isLogAxis = false);
    static QString inferUnitFromType(const QString &vectorType);
};

} // namespace qucsse::plotting
