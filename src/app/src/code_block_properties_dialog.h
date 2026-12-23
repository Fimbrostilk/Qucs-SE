#pragma once

#include "qucsse/core/schematic_document.h"

#include <QDialog>
#include <QList>
#include <QPair>
#include <QString>

class QCheckBox;
class QComboBox;
class QLineEdit;
class QSpinBox;

namespace qucsse::integrations {
class ITextEditorHost;
} // namespace qucsse::integrations

namespace qucsse::app {

struct SpiceQuickTemplate {
    QString label;
    QString defaultTitle;
    QString snippet;
    core::CodeBlockPlacement defaultPlacement = core::CodeBlockPlacement::Footer;
};

QList<SpiceQuickTemplate> spiceCodeQuickTemplates();

class CodeBlockPropertiesDialog : public QDialog {
    Q_OBJECT

public:
    CodeBlockPropertiesDialog(const core::CodeBlockInstance &instance,
                              bool kateViMode,
                              QWidget *parent = nullptr);

    core::CodeBlockInstance resultInstance() const;

private:
    core::CodeBlockInstance m_original;

    QLineEdit *m_titleEdit = nullptr;
    QComboBox *m_kindCombo = nullptr;
    QCheckBox *m_showCodeCheck = nullptr;
    QCheckBox *m_enabledCheck = nullptr;
    QComboBox *m_placementCombo = nullptr;
    QSpinBox *m_orderSpin = nullptr;
    QComboBox *m_templateCombo = nullptr;
    integrations::ITextEditorHost *m_codeEditor = nullptr;
};

} // namespace qucsse::app
