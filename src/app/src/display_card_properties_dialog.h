#pragma once

#include "qucsse/core/schematic_document.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QSpinBox;

namespace qucsse::app {

class DisplayCardPropertiesDialog : public QDialog {
    Q_OBJECT

public:
    explicit DisplayCardPropertiesDialog(const core::SymbolicCardInstance &instance,
                                         const QString &activeEngineId = QStringLiteral("ngspice"),
                                         QWidget *parent = nullptr);

    core::SymbolicCardInstance resultInstance() const;

private:
    void updateModeVisibility();

    core::SymbolicCardInstance m_original;

    QLineEdit *m_titleEdit = nullptr;
    QComboBox *m_modeCombo = nullptr;
    QCheckBox *m_showFrameCheck = nullptr;

    QGroupBox *m_filterGroup = nullptr;
    QLabel *m_filterHint = nullptr;
    QLineEdit *m_filterEdit = nullptr;

    QGroupBox *m_varsGroup = nullptr;
    QPlainTextEdit *m_varsEdit = nullptr;
    QComboBox *m_complexCombo = nullptr;
    QSpinBox *m_precisionSpin = nullptr;
};

} // namespace qucsse::app
