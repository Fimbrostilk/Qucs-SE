#pragma once

#include "qucsse/core/schematic_document.h"
#include "qucsse/core/symbol_definition.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QTableWidget;

namespace qucsse::app {

class ComponentPropertiesDialog : public QDialog {
    Q_OBJECT

public:
    ComponentPropertiesDialog(const core::ComponentInstance &instance,
                              const core::SymbolDefinition *symbol,
                              bool showScrollBars = true,
                              QWidget *parent = nullptr);

    core::ComponentInstance resultInstance() const;

private slots:
    void addParameterRow();
    void removeSelectedParameterRow();
    void resetLabelOffset();

private:
    core::ComponentInstance m_original;
    const core::SymbolDefinition *m_symbol = nullptr;
    bool m_resetTextOffset = false;

    QLineEdit *m_designatorEdit = nullptr;
    QComboBox *m_rotationCombo = nullptr;
    QCheckBox *m_mirrorCheck = nullptr;

    QCheckBox *m_showDesignatorCheck = nullptr;
    QCheckBox *m_showValueCheck = nullptr;
    QCheckBox *m_showAnnotationCheck = nullptr;
    QPlainTextEdit *m_annotationEdit = nullptr;
    QComboBox *m_waveformBadgeCombo = nullptr;

    QTableWidget *m_paramsTable = nullptr;
    QLabel *m_spiceTemplateLabel = nullptr;
};

} // namespace qucsse::app
