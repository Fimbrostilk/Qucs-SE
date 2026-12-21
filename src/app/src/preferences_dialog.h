#pragma once

#include "qucsse/schematic/schematic_canvas.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QSpinBox;

namespace qucsse::integrations {
class ITextEditorHost;
} // namespace qucsse::integrations

namespace qucsse::app {

struct AppPreferences {
    schematic::WheelBehavior wheelBehavior = schematic::WheelBehavior::PanWithCtrlZoom;
    int gridStep = 20;
    bool kateViMode = false;
};

class PreferencesDialog : public QDialog {
    Q_OBJECT

public:
    PreferencesDialog(const AppPreferences &current,
                      integrations::ITextEditorHost *textEditor,
                      QWidget *parent = nullptr);

    AppPreferences preferences() const;

private:
    QComboBox *m_wheelCombo = nullptr;
    QSpinBox *m_gridStepSpin = nullptr;
    QCheckBox *m_viModeCheck = nullptr;
};

} // namespace qucsse::app
