#include "preferences_dialog.h"

#include "qucsse/integrations/text_editor_host.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

namespace qucsse::app {

PreferencesDialog::PreferencesDialog(const AppPreferences &current,
                                     integrations::ITextEditorHost *textEditor,
                                     QWidget *parent)
    : QDialog(parent) {
    setWindowTitle(tr("Preferences — Qucs-SE"));
    setMinimumWidth(460);

    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setSpacing(12);

    // Schematic Editor group
    auto *schematicGroup = new QGroupBox(tr("Schematic Editor"), this);
    auto *schForm = new QFormLayout(schematicGroup);

    m_wheelCombo = new QComboBox(this);
    m_wheelCombo->addItem(tr("Scroll pans canvas, Ctrl + Scroll zooms (Touchpad friendly)"),
                          static_cast<int>(schematic::WheelBehavior::PanWithCtrlZoom));
    m_wheelCombo->addItem(tr("Scroll zooms directly (Mouse wheel CAD mode)"),
                          static_cast<int>(schematic::WheelBehavior::ZoomDirectly));
    const int wheelIdx = m_wheelCombo->findData(static_cast<int>(current.wheelBehavior));
    if (wheelIdx >= 0) {
        m_wheelCombo->setCurrentIndex(wheelIdx);
    }
    schForm->addRow(tr("Scroll / Touchpad:"), m_wheelCombo);

    m_gridStepSpin = new QSpinBox(this);
    m_gridStepSpin->setRange(10, 40);
    m_gridStepSpin->setSingleStep(5);
    m_gridStepSpin->setSuffix(tr(" units"));
    m_gridStepSpin->setValue(current.gridStep);
    schForm->addRow(tr("Grid Step:"), m_gridStepSpin);

    rootLayout->addWidget(schematicGroup);

    // Text Editor / Kate group
    auto *editorGroup = new QGroupBox(tr("Text Editor (%1)")
                                          .arg(textEditor ? textEditor->backendName()
                                                          : tr("Unavailable")),
                                      this);
    auto *editorLayout = new QVBoxLayout(editorGroup);

    m_viModeCheck = new QCheckBox(tr("Enable VI Input Mode (Vim keybindings in Kate)"), this);
    const bool supportsVi = textEditor && textEditor->supportsViMode();
    m_viModeCheck->setEnabled(supportsVi);
    m_viModeCheck->setChecked(supportsVi && current.kateViMode);
    editorLayout->addWidget(m_viModeCheck);

    if (!supportsVi) {
        auto *note = new QLabel(
            tr("VI Input Mode requires the KDE Frameworks 6 Kate backend (linux-kf6 build)."),
            this);
        note->setWordWrap(true);
        note->setEnabled(false);
        editorLayout->addWidget(note);
    }

    if (textEditor && textEditor->supportsNativeSettingsDialog()) {
        auto *kateConfigBtn =
            new QPushButton(tr("Open Full Kate Engine Settings..."), this);
        connect(kateConfigBtn, &QPushButton::clicked, this,
                [this, textEditor]() { textEditor->openNativeSettingsDialog(this); });
        editorLayout->addWidget(kateConfigBtn);
    }

    rootLayout->addWidget(editorGroup);

    auto *buttons =
        new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    rootLayout->addWidget(buttons);
}

AppPreferences PreferencesDialog::preferences() const {
    AppPreferences prefs;
    prefs.wheelBehavior = static_cast<schematic::WheelBehavior>(m_wheelCombo->currentData().toInt());
    prefs.gridStep = m_gridStepSpin->value();
    prefs.kateViMode = m_viModeCheck->isChecked();
    return prefs;
}

} // namespace qucsse::app
