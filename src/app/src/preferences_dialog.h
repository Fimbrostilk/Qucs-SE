#pragma once

#include "qucsse/schematic/schematic_canvas.h"

#include <QDialog>
#include <QStringList>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QSpinBox;

namespace qucsse::integrations {
class ITextEditorHost;
} // namespace qucsse::integrations

namespace qucsse::app {

struct AppPreferences {
    schematic::WheelBehavior wheelBehavior = schematic::WheelBehavior::PanWithCtrlZoom;
    bool showScrollBars = true;
    int gridStep = 20;
    bool kateViMode = false;

    bool showPaletteOnStart = true;
    bool showFilesOnStart = true;
    bool showEditorOnStart = true;
    bool showInspectorOnStart = true;
    bool showSimOutputOnStart = true;
    bool showPlotOnStart = false;
    bool showLcapyOnStart = false;
    bool autoShowSimOutputOnRun = true;

    bool statusShowZoom = true;
    bool statusShowCoords = true;
    bool statusShowNgspiceVersion = true;

    QStringList userSymbolPaths;
    QString pythonExecutable;
};

class PreferencesDialog : public QDialog {
    Q_OBJECT

public:
    PreferencesDialog(const AppPreferences &current,
                      integrations::ITextEditorHost *textEditor,
                      const QString &projectDir = QString(),
                      QWidget *parent = nullptr);

    AppPreferences preferences() const;

private:
    void testPythonEnvironment();

    QComboBox *m_wheelCombo = nullptr;
    QCheckBox *m_showScrollBarsCheck = nullptr;
    QSpinBox *m_gridStepSpin = nullptr;
    QCheckBox *m_viModeCheck = nullptr;

    QCheckBox *m_showPaletteCheck = nullptr;
    QCheckBox *m_showFilesCheck = nullptr;
    QCheckBox *m_showEditorCheck = nullptr;
    QCheckBox *m_showInspectorCheck = nullptr;
    QCheckBox *m_showSimOutputCheck = nullptr;
    QCheckBox *m_showPlotCheck = nullptr;
    QCheckBox *m_showLcapyCheck = nullptr;
    QCheckBox *m_autoShowSimCheck = nullptr;

    QCheckBox *m_statusShowZoomCheck = nullptr;
    QCheckBox *m_statusShowCoordsCheck = nullptr;
    QCheckBox *m_statusShowNgspiceCheck = nullptr;

    QListWidget *m_symbolPathsList = nullptr;
    QLineEdit *m_pythonPathEdit = nullptr;
    QLabel *m_pythonStatusLabel = nullptr;
    QString m_projectDir;
};

} // namespace qucsse::app
