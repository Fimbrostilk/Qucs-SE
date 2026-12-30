#pragma once

#include "qucsse/plotting/expression_engine.h"
#include "qucsse/simulation/simulation_dataset.h"

#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

namespace qucsse::plotting {

struct CalculationVariable {
    QString name;
    QString expression;
    EvaluatedTrace trace;
};

struct CalculationContext {
    QMap<QString, EvaluatedTrace> variablesByLowerName;
    QList<CalculationVariable> orderedVariables;
    QStringList errors;
};

class CalculationEngine {
public:
    // Builds a lookup context from simulator-native measurements (.meas / .control print).
    static CalculationContext buildContext(const simulation::SimulationDataset &dataset);
};

} // namespace qucsse::plotting
