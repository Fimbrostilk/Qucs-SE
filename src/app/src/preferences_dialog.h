#pragma once

#include "app_theme.h"

#include "qucsse/schematic/schematic_appearance.h"
#include "qucsse/schematic/schematic_canvas.h"

#include <QDialog>
#include <QStringList>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QFontComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;
class QStackedWidget;

namespace qucsse::integrations {
class ITextEditorHost;
} // namespace qucsse::integrations

namespace qucsse::app {

class AppearancePreviewWidget;
class ColorSwatchButton;

struct AppPreferences {
    schematic::WheelBehavior wheelBehavior = schematic::WheelBehavior::PanWithCtrlZoom;
    bool showScrollBars = true;
    int gridStep = 20;
    bool kateViMode = false;
    QString editorBackend = QStringLiteral("auto"); // "auto", "builtin", "kate"
    QString uiLanguage = QStringLiteral("system"); // "system", "en", "es"
    QString uiTheme = AppTheme::defaultThemeId();
    QString fontFamily = AppTheme::defaultFontFamily();
    int fontSize = AppTheme::defaultFontSize();

    schematic::SchematicAppearance appearance;

    bool showPaletteOnStart = true;
    bool showFilesOnStart = true;
    bool showEditorOnStart = true;
    bool showInspectorOnStart = true;
    bool showSimOutputOnStart = true;
    bool showPlotOnStart = false;
    bool autoShowSimOutputOnRun = true;

    bool statusShowZoom = true;
    bool statusShowCoords = true;
    bool statusShowNgspiceVersion = true;

    QStringList userSymbolPaths;
    QString ngspiceExecutable;
    QString xyceExecutable;
    QString spiceOpusExecutable;
    QString pythonExecutable;
    QString latexBinDir;
};

class PreferencesDialog : public QDialog {
    Q_OBJECT

public:
    PreferencesDialog(const AppPreferences &current,
                      integrations::ITextEditorHost *textEditor,
                      const QString &projectDir = QString(),
                      QWidget *parent = nullptr);

    AppPreferences preferences() const;

signals:
    void preferencesApplied(const qucsse::app::AppPreferences &prefs);

private:
    QWidget *buildGeneralPage();
    QWidget *buildSchematicPage();
    QWidget *buildAppearancePage();
    QWidget *buildEditorPage(integrations::ITextEditorHost *textEditor);
    QWidget *buildSimulatorsPage();

    void loadFromPreferences(const AppPreferences &prefs);
    void applyAppearanceToWidgets(const schematic::SchematicAppearance &app);
    schematic::SchematicAppearance collectAppearance() const;
    void refreshAppearancePreview();
    void updateSwatchFallbacks(const QPalette &pal);
    void restoreDefaults();
    void testPythonEnvironment();
    void testSpiceSimulators();

    QString m_projectDir;
    bool m_supportsVi = false;
    bool m_loadingUi = false;
    bool m_fontUserEdited = false;
    bool m_probingPython = false;
    QString m_initialFontFamily;

    QListWidget *m_sidebar = nullptr;
    QLabel *m_pageTitleLabel = nullptr;
    QLabel *m_pageDescLabel = nullptr;
    QStackedWidget *m_pages = nullptr;

    // General & Workspace page
    QCheckBox *m_showPaletteCheck = nullptr;
    QCheckBox *m_showFilesCheck = nullptr;
    QCheckBox *m_showEditorCheck = nullptr;
    QCheckBox *m_showInspectorCheck = nullptr;
    QCheckBox *m_showSimOutputCheck = nullptr;
    QCheckBox *m_showPlotCheck = nullptr;
    QCheckBox *m_autoShowSimCheck = nullptr;
    QCheckBox *m_statusShowNgspiceCheck = nullptr;
    QCheckBox *m_statusShowCoordsCheck = nullptr;
    QCheckBox *m_statusShowZoomCheck = nullptr;
    QCheckBox *m_showScrollBarsCheck = nullptr;
    QComboBox *m_languageCombo = nullptr;

    // Schematic page
    QComboBox *m_wheelCombo = nullptr;
    QSpinBox *m_gridStepSpin = nullptr;
    QComboBox *m_gridStyleCombo = nullptr;
    QDoubleSpinBox *m_wireWidthSpin = nullptr;
    QDoubleSpinBox *m_symbolWidthScaleSpin = nullptr;

    // Appearance page
    AppearancePreviewWidget *m_previewWidget = nullptr;
    QComboBox *m_uiThemeCombo = nullptr;
    QFontComboBox *m_fontCombo = nullptr;
    QSpinBox *m_fontSizeSpin = nullptr;
    ColorSwatchButton *m_bgColorBtn = nullptr;
    ColorSwatchButton *m_gridColorBtn = nullptr;
    ColorSwatchButton *m_wireColorBtn = nullptr;
    ColorSwatchButton *m_junctionColorBtn = nullptr;
    ColorSwatchButton *m_symbolColorBtn = nullptr;
    ColorSwatchButton *m_textColorBtn = nullptr;
    ColorSwatchButton *m_netLabelColorBtn = nullptr;
    ColorSwatchButton *m_selectionColorBtn = nullptr;
    ColorSwatchButton *m_crosshairColorBtn = nullptr;
    QCheckBox *m_overrideCardsCheck = nullptr;
    ColorSwatchButton *m_cardBgBtn = nullptr;
    ColorSwatchButton *m_cardHeaderBtn = nullptr;
    ColorSwatchButton *m_cardBorderBtn = nullptr;
    ColorSwatchButton *m_cardTextBtn = nullptr;

    // Editor & Libraries page
    QComboBox *m_editorBackendCombo = nullptr;
    QCheckBox *m_viModeCheck = nullptr;
    QListWidget *m_symbolPathsList = nullptr;

    // Simulators & Tools page
    QLineEdit *m_ngspicePathEdit = nullptr;
    QLineEdit *m_xycePathEdit = nullptr;
    QLineEdit *m_spiceOpusPathEdit = nullptr;
    QLabel *m_spiceStatusLabel = nullptr;
    QLineEdit *m_pythonPathEdit = nullptr;
    QLineEdit *m_latexDirEdit = nullptr;
    QPushButton *m_pyTestBtn = nullptr;
    QLabel *m_pythonStatusLabel = nullptr;
};

} // namespace qucsse::app
