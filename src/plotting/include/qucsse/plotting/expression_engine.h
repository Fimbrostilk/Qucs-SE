#pragma once

#include "qucsse/simulation/simulation_dataset.h"

#include <QString>
#include <QVector>

#include <complex>

namespace qucsse::plotting {

struct EvaluatedTrace {
    bool valid = false;
    QString error;
    QVector<double> x;
    QVector<double> y;
    bool isComplex = false;
    QVector<std::complex<double>> complexY;
    QString xUnit;
    QString yUnit;
    bool isDecibel = false;
    bool isPhase = false;
};

class ExpressionEngine {
public:
    static EvaluatedTrace evaluate(const simulation::SimulationPlot &plot,
                                   const QString &yExpression,
                                   const QString &xExpression = {});
};

} // namespace qucsse::plotting
