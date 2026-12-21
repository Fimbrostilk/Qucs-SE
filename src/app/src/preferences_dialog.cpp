#include "preferences_dialog.h"

#include "qucsse/core/symbol_library.h"
#include "qucsse/integrations/text_editor_host.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QVBoxLayout>

namespace qucsse::app {

PreferencesDialog::PreferencesDialog(const AppPreferences &current,
                                     integrations::ITextEditorHost *textEditor,
                                     QWidget *parent)
    : QDialog(parent) {
    setWindowTitle(tr("Preferences — Qucs-SE"));
    resize(560, 620);

    auto *outerLayout = new QVBoxLayout(this);
    outerLayout->setSpacing(10);

    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    const Qt::ScrollBarPolicy sbPolicy =
        current.showScrollBars ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff;
    scroll->setVerticalScrollBarPolicy(sbPolicy);
    scroll->setHorizontalScrollBarPolicy(sbPolicy);

    auto *content = new QWidget(scroll);
    auto *rootLayout = new QVBoxLayout(content);
    rootLayout->setSpacing(12);

    // Schematic Editor group
    auto *schematicGroup = new QGroupBox(tr("Schematic Editor"), content);
    auto *schForm = new QFormLayout(schematicGroup);

    m_wheelCombo = new QComboBox(schematicGroup);
    m_wheelCombo->addItem(tr("Scroll pans canvas, Ctrl + Scroll / Pinch zooms (Touchpad friendly)"),
                          static_cast<int>(schematic::WheelBehavior::PanWithCtrlZoom));
    m_wheelCombo->addItem(tr("Scroll zooms directly (Mouse wheel CAD mode)"),
                          static_cast<int>(schematic::WheelBehavior::ZoomDirectly));
    const int wheelIdx = m_wheelCombo->findData(static_cast<int>(current.wheelBehavior));
    if (wheelIdx >= 0) {
        m_wheelCombo->setCurrentIndex(wheelIdx);
    }
    schForm->addRow(tr("Scroll / Touchpad:"), m_wheelCombo);

    m_gridStepSpin = new QSpinBox(schematicGroup);
    m_gridStepSpin->setRange(10, 40);
    m_gridStepSpin->setSingleStep(5);
    m_gridStepSpin->setSuffix(tr(" units"));
    m_gridStepSpin->setValue(current.gridStep);
    schForm->addRow(tr("Grid Step:"), m_gridStepSpin);

    m_showScrollBarsCheck = new QCheckBox(tr("Show scrollbars in canvas, plots, and dialogs"), schematicGroup);
    m_showScrollBarsCheck->setChecked(current.showScrollBars);
    schForm->addRow(QString(), m_showScrollBarsCheck);

    rootLayout->addWidget(schematicGroup);

    // Symbol Libraries group
    auto *symGroup = new QGroupBox(tr("Symbol Libraries"), content);
    auto *symLayout = new QVBoxLayout(symGroup);
    auto *defaultDirLbl = new QLabel(
        tr("Default user symbols folder (always loaded): <code>%1</code><br>"
           "Project-local <code>&lt;project&gt;/symbols</code> is also loaded automatically.")
            .arg(core::SymbolLibrary::defaultUserSymbolsDir()),
        symGroup);
    defaultDirLbl->setWordWrap(true);
    symLayout->addWidget(defaultDirLbl);

    m_symbolPathsList = new QListWidget(symGroup);
    m_symbolPathsList->setMaximumHeight(95);
    m_symbolPathsList->addItems(current.userSymbolPaths);
    symLayout->addWidget(m_symbolPathsList);

    auto *symBtnRow = new QHBoxLayout();
    auto *addDirBtn = new QPushButton(tr("Add Library Folder..."), symGroup);
    auto *remDirBtn = new QPushButton(tr("Remove Selected"), symGroup);
    connect(addDirBtn, &QPushButton::clicked, this, [this]() {
        const QString dir =
            QFileDialog::getExistingDirectory(this, tr("Select Symbol Library Directory"));
        if (!dir.isEmpty() && m_symbolPathsList->findItems(dir, Qt::MatchExactly).isEmpty()) {
            m_symbolPathsList->addItem(dir);
        }
    });
    connect(remDirBtn, &QPushButton::clicked, this, [this]() {
        delete m_symbolPathsList->takeItem(m_symbolPathsList->currentRow());
    });
    symBtnRow->addWidget(addDirBtn);
    symBtnRow->addWidget(remDirBtn);
    symBtnRow->addStretch(1);
    symLayout->addLayout(symBtnRow);
    rootLayout->addWidget(symGroup);

    // Startup Panels / Windows group
    auto *startupGroup = new QGroupBox(tr("Panels Open at Startup"), content);
    auto *startupLayout = new QVBoxLayout(startupGroup);

    auto *checksGrid = new QGridLayout();
    m_showPaletteCheck = new QCheckBox(tr("Components (CircuiTikZ)"), startupGroup);
    m_showPaletteCheck->setChecked(current.showPaletteOnStart);
    m_showFilesCheck = new QCheckBox(tr("Project Files"), startupGroup);
    m_showFilesCheck->setChecked(current.showFilesOnStart);
    m_showEditorCheck = new QCheckBox(tr("SPICE Netlist && Editor"), startupGroup);
    m_showEditorCheck->setChecked(current.showEditorOnStart);
    m_showInspectorCheck = new QCheckBox(tr("Properties && Directives"), startupGroup);
    m_showInspectorCheck->setChecked(current.showInspectorOnStart);
    m_showSimOutputCheck = new QCheckBox(tr("Simulation Output (NGSpice)"), startupGroup);
    m_showSimOutputCheck->setChecked(current.showSimOutputOnStart);
    m_showPlotCheck = new QCheckBox(tr("Plot Workspace"), startupGroup);
    m_showPlotCheck->setChecked(current.showPlotOnStart);

    checksGrid->addWidget(m_showPaletteCheck, 0, 0);
    checksGrid->addWidget(m_showFilesCheck, 0, 1);
    checksGrid->addWidget(m_showEditorCheck, 1, 0);
    checksGrid->addWidget(m_showInspectorCheck, 1, 1);
    checksGrid->addWidget(m_showSimOutputCheck, 2, 0);
    checksGrid->addWidget(m_showPlotCheck, 2, 1);
    startupLayout->addLayout(checksGrid);

    m_autoShowSimCheck =
        new QCheckBox(tr("Automatically show Simulation Output panel when running NGSpice (F5)"),
                      startupGroup);
    m_autoShowSimCheck->setChecked(current.autoShowSimOutputOnRun);
    startupLayout->addWidget(m_autoShowSimCheck);

    rootLayout->addWidget(startupGroup);

    // Status Bar group
    auto *statusGroup = new QGroupBox(tr("Status Bar"), content);
    auto *statusRow = new QHBoxLayout(statusGroup);
    m_statusShowNgspiceCheck = new QCheckBox(tr("NGSpice Version"), statusGroup);
    m_statusShowNgspiceCheck->setChecked(current.statusShowNgspiceVersion);
    m_statusShowCoordsCheck = new QCheckBox(tr("Coordinates (X, Y)"), statusGroup);
    m_statusShowCoordsCheck->setChecked(current.statusShowCoords);
    m_statusShowZoomCheck = new QCheckBox(tr("Zoom (%)"), statusGroup);
    m_statusShowZoomCheck->setChecked(current.statusShowZoom);
    statusRow->addWidget(m_statusShowNgspiceCheck);
    statusRow->addWidget(m_statusShowCoordsCheck);
    statusRow->addWidget(m_statusShowZoomCheck);
    statusRow->addStretch(1);
    rootLayout->addWidget(statusGroup);

    // Text Editor / Kate group
    auto *editorGroup = new QGroupBox(tr("Text Editor (%1)")
                                          .arg(textEditor ? textEditor->backendName()
                                                          : tr("Unavailable")),
                                      content);
    auto *editorLayout = new QVBoxLayout(editorGroup);

    m_viModeCheck = new QCheckBox(tr("Enable VI Input Mode (Vim keybindings in Kate)"), editorGroup);
    const bool supportsVi = textEditor && textEditor->supportsViMode();
    m_viModeCheck->setEnabled(supportsVi);
    m_viModeCheck->setChecked(supportsVi && current.kateViMode);
    editorLayout->addWidget(m_viModeCheck);

    if (!supportsVi) {
        auto *note = new QLabel(
            tr("VI Input Mode requires the KDE Frameworks 6 Kate backend (linux-kf6 build)."),
            editorGroup);
        note->setWordWrap(true);
        note->setEnabled(false);
        editorLayout->addWidget(note);
    }

    if (textEditor && textEditor->supportsNativeSettingsDialog()) {
        auto *kateConfigBtn =
            new QPushButton(tr("Open Full Kate Engine Settings..."), editorGroup);
        connect(kateConfigBtn, &QPushButton::clicked, this,
                [this, textEditor]() { textEditor->openNativeSettingsDialog(this); });
        editorLayout->addWidget(kateConfigBtn);
    }

    rootLayout->addWidget(editorGroup);
    rootLayout->addStretch(1);

    scroll->setWidget(content);
    outerLayout->addWidget(scroll, 1);

    auto *buttons =
        new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    outerLayout->addWidget(buttons);
}

AppPreferences PreferencesDialog::preferences() const {
    AppPreferences prefs;
    prefs.wheelBehavior = static_cast<schematic::WheelBehavior>(m_wheelCombo->currentData().toInt());
    prefs.showScrollBars = m_showScrollBarsCheck->isChecked();
    prefs.gridStep = m_gridStepSpin->value();
    prefs.kateViMode = m_viModeCheck->isChecked();

    prefs.showPaletteOnStart = m_showPaletteCheck->isChecked();
    prefs.showFilesOnStart = m_showFilesCheck->isChecked();
    prefs.showEditorOnStart = m_showEditorCheck->isChecked();
    prefs.showInspectorOnStart = m_showInspectorCheck->isChecked();
    prefs.showSimOutputOnStart = m_showSimOutputCheck->isChecked();
    prefs.showPlotOnStart = m_showPlotCheck->isChecked();
    prefs.autoShowSimOutputOnRun = m_autoShowSimCheck->isChecked();
    prefs.statusShowZoom = m_statusShowZoomCheck->isChecked();
    prefs.statusShowCoords = m_statusShowCoordsCheck->isChecked();
    prefs.statusShowNgspiceVersion = m_statusShowNgspiceCheck->isChecked();

    for (int i = 0; i < m_symbolPathsList->count(); ++i) {
        const QString p = m_symbolPathsList->item(i)->text().trimmed();
        if (!p.isEmpty()) {
            prefs.userSymbolPaths << p;
        }
    }
    return prefs;
}

} // namespace qucsse::app
