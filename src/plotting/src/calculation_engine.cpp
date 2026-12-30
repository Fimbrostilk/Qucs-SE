#include "qucsse/plotting/calculation_engine.h"

#include <cmath>

namespace qucsse::plotting {

CalculationContext CalculationEngine::buildContext(const simulation::SimulationDataset &dataset) {
    CalculationContext ctx;

    // Seed simulator-native measurements (.meas / .control print)
    for (const auto &meas : dataset.measurements) {
        EvaluatedTrace tr;
        tr.valid = true;
        tr.isScalar = true;
        tr.x = {0.0};
        tr.isComplex = meas.isComplex;
        if (meas.isComplex) {
            tr.complexY = {meas.complexValue};
            tr.y = {std::abs(meas.complexValue)};
        } else {
            tr.y = {meas.realValue};
        }
        ctx.variablesByLowerName.insert(meas.name.toLower(), tr);
        const QString srcLabel = meas.source.trimmed().isEmpty()
                                     ? QStringLiteral("(sim)")
                                     : QStringLiteral("(%1)").arg(meas.source.trimmed());
        ctx.orderedVariables.push_back({meas.name, srcLabel, tr});
    }

    return ctx;
}

} // namespace qucsse::plotting
