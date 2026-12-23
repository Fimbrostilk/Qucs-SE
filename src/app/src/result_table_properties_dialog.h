#pragma once

#include "qucsse/core/schematic_document.h"

#include <QDialog>

class QComboBox;
class QLineEdit;
class QSpinBox;
class QTableWidget;

namespace qucsse::app {

class ResultTablePropertiesDialog : public QDialog {
    Q_OBJECT

public:
    explicit ResultTablePropertiesDialog(const core::ResultTableInstance &instance,
                                         QWidget *parent = nullptr);

    core::ResultTableInstance resultInstance() const;

private:
    void addRow(const core::ResultTableRow &row = {});

    core::ResultTableInstance m_original;
    QLineEdit *m_titleEdit = nullptr;
    QComboBox *m_analysisCombo = nullptr;
    QComboBox *m_complexCombo = nullptr;
    QSpinBox *m_precisionSpin = nullptr;
    QSpinBox *m_maxRowsSpin = nullptr;
    QTableWidget *m_rowsTable = nullptr;
};

} // namespace qucsse::app
