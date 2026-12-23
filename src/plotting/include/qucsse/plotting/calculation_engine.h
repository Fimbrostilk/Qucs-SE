#pragma once

#include "qucsse/core/schematic_document.h"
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

struct EvaluatedResultTable {
    bool isSweepTable = false;
    QString xHeader;
    QStringList xFormattedValues;
    QStringList columnHeaders;      // For scalar mode: {"Variable", "Value"}; for sweep: expression labels
    QList<QStringList> rows;        // Formatted cell strings
    QStringList errors;
};

class CalculationEngine {
public:
    static CalculationContext evaluateEquations(
        const simulation::SimulationDataset &dataset,
        const QList<core::CodeBlockInstance> &codeBlocks);

    static EvaluatedResultTable evaluateResultTable(
        const core::ResultTableInstance &table,
        const simulation::SimulationDataset &dataset,
        const CalculationContext &context,
        bool clampSweepRows = true);

    static QString toCsv(const EvaluatedResultTable &table);
    static QString toLatexTabular(const EvaluatedResultTable &table, const QString &caption = {});
};

} // namespace qucsse::plotting
