#pragma once

#include "qucsse/core/schematic_document.h"

#include <QDialog>
#include <QString>

class QCheckBox;
class QGroupBox;
class QLineEdit;
class QSplitter;

namespace qucsse::integrations {
class ITextEditorHost;
} // namespace qucsse::integrations

namespace qucsse::app {

class TexBlockDialog : public QDialog {
    Q_OBJECT

public:
    TexBlockDialog(const core::SymbolicCardInstance &instance,
                   bool kateViMode,
                   QWidget *parent = nullptr);

    core::SymbolicCardInstance resultInstance() const;

    static QString defaultTexPreamble();

private:
    void updateAdvancedVisibility(bool advanced);

    core::SymbolicCardInstance m_original;
    QLineEdit *m_titleEdit = nullptr;
    QCheckBox *m_showFrameCheck = nullptr;
    QCheckBox *m_advancedCheck = nullptr;
    QSplitter *m_splitter = nullptr;
    QGroupBox *m_preambleGroup = nullptr;
    integrations::ITextEditorHost *m_preambleEditor = nullptr;
    integrations::ITextEditorHost *m_texEditor = nullptr;
};

} // namespace qucsse::app
