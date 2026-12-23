#pragma once

#include "qucsse/core/schematic_document.h"
#include "qucsse/plotting/calculation_engine.h"
#include "qucsse/simulation/simulation_dataset.h"

#include <QWidget>

class QComboBox;
class QLineEdit;
class QSpinBox;
class QTableWidget;

namespace qucsse::plotting {

class ResultTableTabWidget : public QWidget {
    Q_OBJECT

public:
    explicit ResultTableTabWidget(QWidget *parent = nullptr);

    void setTableConfig(core::ResultTableInstance config);
    const core::ResultTableInstance &tableConfig() const { return m_config; }

    void refresh(const simulation::SimulationDataset &dataset, const CalculationContext &context);

signals:
    void embedTableRequested(const core::ResultTableInstance &config);

private slots:
    void onAddExpression();
    void onExportCsv();
    void onCopyLatex();

private:
    void rebuildView();

    core::ResultTableInstance m_config;
    const simulation::SimulationDataset *m_lastDataset = nullptr;
    CalculationContext m_lastContext;
    EvaluatedResultTable m_evaluated;

    QComboBox *m_formatCombo = nullptr;
    QSpinBox *m_precisionSpin = nullptr;
    QLineEdit *m_addExprEdit = nullptr;
    QTableWidget *m_tableWidget = nullptr;
};

} // namespace qucsse::plotting
