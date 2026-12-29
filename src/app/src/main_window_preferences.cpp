#include "main_window.h"

#include "app_theme.h"
#include "component_palette_widget.h"
#include "notebook_widget.h"
#include "output_panel_widget.h"
#include "preferences_dialog.h"
#include "property_inspector_widget.h"
#include "subckt_wizard_dialog.h"
#include "symbol_editor_dialog.h"
#include "tool_dock_widget.h"

#include "qucsse/integrations/file_browser_host.h"
#include "qucsse/integrations/python_bridge.h"
#include "qucsse/integrations/text_editor_host.h"
#include "qucsse/plotting/plot_workspace.h"

#include <QAction>
#include <QComboBox>
#include <QDir>
#include <QFileInfo>
#include <QLabel>
#include <QMessageBox>
#include <QSettings>
#include <QStatusBar>
#include <QToolBar>

#include <algorithm>

namespace qucsse::app {

void MainWindow::openPreferences() {
    AppPreferences current;
    current.wheelBehavior = m_wheelBehavior;
    current.showScrollBars = m_showScrollBars;
    current.uiLanguage = m_uiLanguage;
    current.uiTheme = m_uiTheme;
    current.fontFamily = m_fontFamily.isEmpty() ? AppTheme::defaultFontFamily() : m_fontFamily;
    current.fontSize = m_fontSize;
    current.gridStep = m_gridStep;
    current.editorBackend = m_editorBackend;
    current.kateViMode = m_textEditor->viModeEnabled();
    current.appearance = m_appearance;
    current.showPaletteOnStart = m_showPaletteOnStart;
    current.showFilesOnStart = m_showFilesOnStart;
    current.showEditorOnStart = m_showEditorOnStart;
    current.showInspectorOnStart = m_showInspectorOnStart;
    current.showSimOutputOnStart = m_showSimOutputOnStart;
    current.showPlotOnStart = m_showPlotOnStart;
    current.autoShowSimOutputOnRun = m_autoShowSimOutputOnRun;
    current.statusShowZoom = m_statusShowZoom;
    current.statusShowCoords = m_statusShowCoords;
    current.statusShowNgspiceVersion = m_statusShowNgspiceVersion;
    current.userSymbolPaths = m_userSymbolPaths;
    current.ngspiceExecutable = m_ngspiceExecutable;
    current.xyceExecutable = m_xyceExecutable;
    current.spiceOpusExecutable = m_spiceOpusExecutable;
    current.pythonExecutable = m_pythonExecutable;
    current.latexBinDir = m_latexBinDir;

    PreferencesDialog dialog(current, m_textEditor,
                             m_fileBrowser ? m_fileBrowser->rootDirectory() : QString(), this);
    connect(&dialog, &PreferencesDialog::preferencesApplied, this,
            [this](const AppPreferences &updated) { applyPreferences(updated, false); });

    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    applyPreferences(dialog.preferences(), true);
}

void MainWindow::applyPreferences(const AppPreferences &updated, bool applyDockVisibility) {
    const QString normTheme = AppTheme::normalizeThemeId(updated.uiTheme);
    const QString requestedFont =
        updated.fontFamily.trimmed().isEmpty() ? AppTheme::defaultFontFamily()
                                               : updated.fontFamily.trimmed();
    const int clampedFontSize = std::clamp(updated.fontSize, 7, 24);
    const bool themeChanged = (m_uiTheme != normTheme);
    const bool fontChanged = (m_fontFamily != requestedFont || m_fontSize != clampedFontSize);

    m_uiTheme = normTheme;
    m_fontFamily = requestedFont;
    m_fontSize = clampedFontSize;

    if (themeChanged) {
        AppTheme::applyTheme(m_uiTheme);
    }
    if (fontChanged || themeChanged) {
        AppTheme::applyFont(m_fontFamily, m_fontSize);
    }

    m_wheelBehavior = updated.wheelBehavior;
    m_showScrollBars = updated.showScrollBars;
    m_gridStep = updated.gridStep;
    m_appearance = updated.appearance;
    for (auto *c : allCanvases()) {
        c->setWheelBehavior(m_wheelBehavior);
        c->setAppearance(m_appearance);
        c->setScrollBarsVisible(m_showScrollBars);
        c->setGridStep(m_gridStep);
        if (themeChanged || fontChanged) {
            c->refreshTypographyAndTheme();
        }
    }
    if (themeChanged || fontChanged) {
        m_paletteWidget->refresh();
        m_plotWorkspace->update();
    }
    m_plotWorkspace->setScrollBarsVisible(m_showScrollBars);
    m_paletteWidget->setScrollBarsVisible(m_showScrollBars);
    m_inspectorWidget->setScrollBarsVisible(m_showScrollBars);
    if (m_outputPanel) {
        m_outputPanel->setScrollBarsVisible(m_showScrollBars);
    }
    for (auto *nb : allNotebooks()) {
        nb->setScrollBarsVisible(m_showScrollBars);
        nb->setViModeEnabled(updated.kateViMode);
    }
    m_textEditor->setViModeEnabled(updated.kateViMode);
    m_inspectorWidget->setKateViMode(updated.kateViMode);

    const bool startupDocksChanged =
        (m_showPaletteOnStart != updated.showPaletteOnStart ||
         m_showFilesOnStart != updated.showFilesOnStart ||
         m_showEditorOnStart != updated.showEditorOnStart ||
         m_showInspectorOnStart != updated.showInspectorOnStart ||
         m_showSimOutputOnStart != updated.showSimOutputOnStart ||
         m_showPlotOnStart != updated.showPlotOnStart);

    m_showPaletteOnStart = updated.showPaletteOnStart;
    m_showFilesOnStart = updated.showFilesOnStart;
    m_showEditorOnStart = updated.showEditorOnStart;
    m_showInspectorOnStart = updated.showInspectorOnStart;
    m_showSimOutputOnStart = updated.showSimOutputOnStart;
    m_showPlotOnStart = updated.showPlotOnStart;
    m_autoShowSimOutputOnRun = updated.autoShowSimOutputOnRun;
    m_statusShowZoom = updated.statusShowZoom;
    m_statusShowCoords = updated.statusShowCoords;
    m_statusShowNgspiceVersion = updated.statusShowNgspiceVersion;

    const bool pathsChanged = (m_userSymbolPaths != updated.userSymbolPaths);
    m_userSymbolPaths = updated.userSymbolPaths;

    m_ngspiceExecutable = updated.ngspiceExecutable;
    m_xyceExecutable = updated.xyceExecutable;
    m_spiceOpusExecutable = updated.spiceOpusExecutable;
    m_ngspiceRunner->setExecutableOverrides({
        {QStringLiteral("ngspice"), m_ngspiceExecutable},
        {QStringLiteral("xyce"), m_xyceExecutable},
        {QStringLiteral("spiceopus"), m_spiceOpusExecutable},
    });

    const bool pythonChanged = (m_pythonExecutable != updated.pythonExecutable);
    const bool latexChanged = (m_latexBinDir != updated.latexBinDir);
    m_pythonExecutable = updated.pythonExecutable;
    m_latexBinDir = updated.latexBinDir;

    const bool langChanged = (m_uiLanguage != updated.uiLanguage);
    m_uiLanguage = updated.uiLanguage;

    const bool editorBackendChanged = (m_editorBackend != updated.editorBackend);
    m_editorBackend = updated.editorBackend;
    integrations::setPreferredTextEditorBackend(m_editorBackend);

    savePreferences();
    if (pathsChanged) {
        reloadSymbolLibraries();
    }
    if (m_pythonBridge) {
        if (latexChanged) {
            m_pythonBridge->setLatexBinDir(m_latexBinDir);
        }
        if (pythonChanged) {
            m_pythonBridge->setPythonExecutable(m_pythonExecutable);
        }
    }
    if (applyDockVisibility && startupDocksChanged) {
        applyStartupDocks();
    }
    applyStatusBarVisibility();
    updateEngineStatusBadge();

    if (langChanged && editorBackendChanged) {
        QMessageBox::information(
            this, tr("Restart Required"),
            tr("Please restart Qucs-SE for the new interface language and text editor engine "
               "to take full effect."));
    } else if (langChanged) {
        QMessageBox::information(
            this, tr("Language Changed"),
            tr("Please restart Qucs-SE for the new interface language to take full effect."));
    } else if (editorBackendChanged) {
        QMessageBox::information(
            this, tr("Editor Engine Changed"),
            tr("Please restart Qucs-SE for the new text editor engine to take full effect."));
    }

    statusBar()->showMessage(tr("Preferences updated."), 3000);
}

void MainWindow::openSymbolEditor(const QString &symbolIdToLoad) {
    SymbolEditorDialog dialog(&m_symbolLibrary, core::SymbolLibrary::defaultUserSymbolsDir(),
                              m_showScrollBars, this);
    dialog.setToolPaths(m_pythonExecutable, m_latexBinDir);
    if (!symbolIdToLoad.isEmpty()) {
        if (const auto *sym = m_symbolLibrary.find(symbolIdToLoad)) {
            core::SymbolDefinition copy = *sym;
            if (!copy.sourceFilePath.startsWith(core::SymbolLibrary::defaultUserSymbolsDir())) {
                // Cloning a built-in symbol defaults to custom:<name> so standard pack isn't overwritten
                copy.id = QStringLiteral("custom:%1").arg(copy.id.section(QLatin1Char(':'), -1));
                copy.sourceFilePath.clear();
            }
            dialog.loadSymbol(copy);
        }
    }
    connect(&dialog, &SymbolEditorDialog::symbolSaved, this,
            [this](const QString &, const QString &symId) {
                reloadSymbolLibraries();
                statusBar()->showMessage(tr("Reloaded libraries — symbol '%1' ready.").arg(symId),
                                         4000);
            });
    dialog.exec();
}

void MainWindow::openSubcktWizard() {
    SubcktWizardDialog wizard(core::SymbolLibrary::defaultUserSymbolsDir(), this);
    connect(&wizard, &SubcktWizardDialog::symbolSaved, this,
            [this](const QString &, const QString &symId) {
                reloadSymbolLibraries();
                statusBar()->showMessage(
                    tr("Imported .subckt symbol '%1' into library.").arg(symId), 4000);
            });
    if (wizard.exec() == QDialog::Accepted && wizard.openInEditorRequested()) {
        SymbolEditorDialog editor(&m_symbolLibrary, core::SymbolLibrary::defaultUserSymbolsDir(),
                                  m_showScrollBars, this);
        editor.setToolPaths(m_pythonExecutable, m_latexBinDir);
        editor.loadSymbol(wizard.generatedSymbol());
        connect(&editor, &SymbolEditorDialog::symbolSaved, this,
                [this](const QString &, const QString &symId) {
                    reloadSymbolLibraries();
                    statusBar()->showMessage(
                        tr("Reloaded libraries — symbol '%1' ready.").arg(symId), 4000);
                });
        editor.exec();
    }
}

QStringList MainWindow::activeSymbolSearchPaths() const {
    QStringList extraPaths = m_userSymbolPaths;
    if (m_fileBrowser && !m_fileBrowser->rootDirectory().isEmpty()) {
        extraPaths << QDir(m_fileBrowser->rootDirectory()).filePath(QStringLiteral("symbols"));
    }
    const QString schPath = m_canvas ? m_canvas->document().filePath() : QString();
    if (!schPath.isEmpty()) {
        extraPaths << QDir(QFileInfo(schPath).absolutePath()).filePath(QStringLiteral("symbols"));
    }
    extraPaths.removeDuplicates();
    return extraPaths;
}

void MainWindow::reloadSymbolLibraries() {
    const QStringList extraPaths = activeSymbolSearchPaths();

    QStringList errors;
    m_symbolLibrary.loadAllSearchPaths(extraPaths, &errors);
    if (m_paletteWidget) {
        m_paletteWidget->setSymbolLibrary(&m_symbolLibrary);
    }
    for (auto *c : allCanvases()) {
        c->setSymbolLibrary(&m_symbolLibrary);
    }
    if (statusBar()) {
        statusBar()->showMessage(
            errors.isEmpty() ? tr("Loaded %1 symbols.").arg(m_symbolLibrary.count())
                             : tr("Loaded %1 symbols (%2 warnings).")
                                   .arg(m_symbolLibrary.count())
                                   .arg(errors.size()),
            3000);
    }
}

void MainWindow::loadPreferences() {
    QSettings settings;
    const int wheelMode =
        settings
            .value(QStringLiteral("schematic/wheelBehavior"),
                   static_cast<int>(schematic::WheelBehavior::PanWithCtrlZoom))
            .toInt();
    m_wheelBehavior = static_cast<schematic::WheelBehavior>(wheelMode);
    m_showScrollBars = settings.value(QStringLiteral("schematic/showScrollBars"), true).toBool();
    m_uiLanguage =
        settings.value(QStringLiteral("ui/language"), QStringLiteral("system")).toString();
    m_uiTheme = AppTheme::normalizeThemeId(
        settings.value(QStringLiteral("appearance/uiTheme"), AppTheme::defaultThemeId()).toString());
    m_fontFamily =
        settings.value(QStringLiteral("appearance/fontFamily"), AppTheme::defaultFontFamily())
            .toString()
            .trimmed();
    if (m_fontFamily.isEmpty()) {
        m_fontFamily = AppTheme::defaultFontFamily();
    }
    m_fontSize = std::clamp(
        settings.value(QStringLiteral("appearance/fontSize"), AppTheme::defaultFontSize()).toInt(),
        7, 24);
    m_gridStep = settings.value(QStringLiteral("schematic/gridStep"), 20).toInt();

    auto readColor = [&settings](const QString &key) -> QColor {
        const QString s = settings.value(key).toString().trimmed();
        return s.isEmpty() ? QColor() : QColor(s);
    };
    m_appearance = schematic::SchematicAppearance{};
    m_appearance.background = readColor(QStringLiteral("appearance/background"));
    m_appearance.gridStyle = static_cast<schematic::GridStyle>(
        settings.value(QStringLiteral("appearance/gridStyle"), 0).toInt());
    m_appearance.gridColor = readColor(QStringLiteral("appearance/gridColor"));
    m_appearance.wireColor = readColor(QStringLiteral("appearance/wireColor"));
    m_appearance.wireWidth = settings.value(QStringLiteral("appearance/wireWidth"), 2.0).toDouble();
    m_appearance.junctionColor = readColor(QStringLiteral("appearance/junctionColor"));
    m_appearance.symbolColor = readColor(QStringLiteral("appearance/symbolColor"));
    m_appearance.symbolWidthScale =
        settings.value(QStringLiteral("appearance/symbolWidthScale"), 1.0).toDouble();
    m_appearance.textColor = readColor(QStringLiteral("appearance/textColor"));
    m_appearance.netLabelColor = readColor(QStringLiteral("appearance/netLabelColor"));
    m_appearance.selectionColor = readColor(QStringLiteral("appearance/selectionColor"));
    m_appearance.crosshairColor = readColor(QStringLiteral("appearance/crosshairColor"));
    m_appearance.overrideCardColors =
        settings.value(QStringLiteral("appearance/overrideCardColors"), false).toBool();
    m_appearance.cardBackground = readColor(QStringLiteral("appearance/cardBackground"));
    m_appearance.cardHeaderBackground =
        readColor(QStringLiteral("appearance/cardHeaderBackground"));
    m_appearance.cardBorder = readColor(QStringLiteral("appearance/cardBorder"));
    m_appearance.cardText = readColor(QStringLiteral("appearance/cardText"));

    for (auto *c : allCanvases()) {
        c->setWheelBehavior(m_wheelBehavior);
        c->setAppearance(m_appearance);
        c->setScrollBarsVisible(m_showScrollBars);
        c->setGridStep(m_gridStep);
    }
    m_plotWorkspace->setScrollBarsVisible(m_showScrollBars);
    m_paletteWidget->setScrollBarsVisible(m_showScrollBars);
    m_inspectorWidget->setScrollBarsVisible(m_showScrollBars);
    if (m_outputPanel) {
        m_outputPanel->setScrollBarsVisible(m_showScrollBars);
    }

    m_editorBackend =
        settings.value(QStringLiteral("editor/backend"), QStringLiteral("auto")).toString();
    integrations::setPreferredTextEditorBackend(m_editorBackend);

    const bool viMode = settings.value(QStringLiteral("editor/kateViMode"), false).toBool();
    m_textEditor->setViModeEnabled(viMode);
    m_inspectorWidget->setKateViMode(viMode);
    for (auto *nb : allNotebooks()) {
        nb->setScrollBarsVisible(m_showScrollBars);
        nb->setViModeEnabled(viMode);
    }

    m_showPaletteOnStart = settings.value(QStringLiteral("startup/showPalette"), true).toBool();
    m_showFilesOnStart = settings.value(QStringLiteral("startup/showFiles"), true).toBool();
    m_showEditorOnStart = settings.value(QStringLiteral("startup/showEditor"), true).toBool();
    m_showInspectorOnStart = settings.value(QStringLiteral("startup/showInspector"), true).toBool();
    m_showSimOutputOnStart = settings.value(QStringLiteral("startup/showSimOutput"), true).toBool();
    m_showPlotOnStart = settings.value(QStringLiteral("startup/showPlot"), false).toBool();
    m_autoShowSimOutputOnRun =
        settings.value(QStringLiteral("simulation/autoShowOutput"), true).toBool();

    m_statusShowZoom = settings.value(QStringLiteral("statusbar/showZoom"), true).toBool();
    m_statusShowCoords = settings.value(QStringLiteral("statusbar/showCoords"), true).toBool();
    m_statusShowNgspiceVersion =
        settings.value(QStringLiteral("statusbar/showNgspiceVersion"), true).toBool();

    m_tbShowFile = settings.value(QStringLiteral("toolbar/showFile"), true).toBool();
    m_tbShowEdit = settings.value(QStringLiteral("toolbar/showEdit"), true).toBool();
    m_tbShowTools = settings.value(QStringLiteral("toolbar/showTools"), true).toBool();
    m_tbShowZoom = settings.value(QStringLiteral("toolbar/showZoom"), true).toBool();
    m_tbShowSim = settings.value(QStringLiteral("toolbar/showSimulation"), true).toBool();

    auto syncToggle = [](QAction *act, bool checked) {
        if (act) {
            const bool prev = act->blockSignals(true);
            act->setChecked(checked);
            act->blockSignals(prev);
        }
    };
    syncToggle(m_tbToggleFile, m_tbShowFile);
    syncToggle(m_tbToggleEdit, m_tbShowEdit);
    syncToggle(m_tbToggleTools, m_tbShowTools);
    syncToggle(m_tbToggleZoom, m_tbShowZoom);
    syncToggle(m_tbToggleSim, m_tbShowSim);
    rebuildMainToolbar();

    m_userSymbolPaths = settings.value(QStringLiteral("symbols/userPaths")).toStringList();
    m_ngspiceExecutable = settings.value(QStringLiteral("simulators/ngspice")).toString();
    m_xyceExecutable = settings.value(QStringLiteral("simulators/xyce")).toString();
    m_spiceOpusExecutable = settings.value(QStringLiteral("simulators/spiceopus")).toString();
    m_pythonExecutable = settings.value(QStringLiteral("python/executable")).toString();
    m_latexBinDir = settings.value(QStringLiteral("tools/latexBinDir")).toString();
    m_ngspiceRunner->setExecutableOverrides({
        {QStringLiteral("ngspice"), m_ngspiceExecutable},
        {QStringLiteral("xyce"), m_xyceExecutable},
        {QStringLiteral("spiceopus"), m_spiceOpusExecutable},
    });
}

void MainWindow::savePreferences() {
    QSettings settings;
    settings.setValue(QStringLiteral("schematic/wheelBehavior"),
                      static_cast<int>(m_wheelBehavior));
    settings.setValue(QStringLiteral("schematic/showScrollBars"), m_showScrollBars);
    settings.setValue(QStringLiteral("ui/language"), m_uiLanguage);
    settings.setValue(QStringLiteral("appearance/uiTheme"), m_uiTheme);
    settings.setValue(QStringLiteral("appearance/fontFamily"), m_fontFamily);
    settings.setValue(QStringLiteral("appearance/fontSize"), m_fontSize);
    settings.setValue(QStringLiteral("schematic/gridStep"), m_gridStep);
    settings.setValue(QStringLiteral("editor/backend"), m_editorBackend);
    settings.setValue(QStringLiteral("editor/kateViMode"), m_textEditor->viModeEnabled());

    auto writeColor = [&settings](const QString &key, const QColor &col) {
        if (col.isValid()) {
            settings.setValue(key, col.name(QColor::HexRgb));
        } else {
            settings.remove(key);
        }
    };
    writeColor(QStringLiteral("appearance/background"), m_appearance.background);
    settings.setValue(QStringLiteral("appearance/gridStyle"),
                      static_cast<int>(m_appearance.gridStyle));
    writeColor(QStringLiteral("appearance/gridColor"), m_appearance.gridColor);
    writeColor(QStringLiteral("appearance/wireColor"), m_appearance.wireColor);
    settings.setValue(QStringLiteral("appearance/wireWidth"), m_appearance.wireWidth);
    writeColor(QStringLiteral("appearance/junctionColor"), m_appearance.junctionColor);
    writeColor(QStringLiteral("appearance/symbolColor"), m_appearance.symbolColor);
    settings.setValue(QStringLiteral("appearance/symbolWidthScale"),
                      m_appearance.symbolWidthScale);
    writeColor(QStringLiteral("appearance/textColor"), m_appearance.textColor);
    writeColor(QStringLiteral("appearance/netLabelColor"), m_appearance.netLabelColor);
    writeColor(QStringLiteral("appearance/selectionColor"), m_appearance.selectionColor);
    writeColor(QStringLiteral("appearance/crosshairColor"), m_appearance.crosshairColor);
    settings.setValue(QStringLiteral("appearance/overrideCardColors"),
                      m_appearance.overrideCardColors);
    writeColor(QStringLiteral("appearance/cardBackground"), m_appearance.cardBackground);
    writeColor(QStringLiteral("appearance/cardHeaderBackground"),
               m_appearance.cardHeaderBackground);
    writeColor(QStringLiteral("appearance/cardBorder"), m_appearance.cardBorder);
    writeColor(QStringLiteral("appearance/cardText"), m_appearance.cardText);

    settings.setValue(QStringLiteral("startup/showPalette"), m_showPaletteOnStart);
    settings.setValue(QStringLiteral("startup/showFiles"), m_showFilesOnStart);
    settings.setValue(QStringLiteral("startup/showEditor"), m_showEditorOnStart);
    settings.setValue(QStringLiteral("startup/showInspector"), m_showInspectorOnStart);
    settings.setValue(QStringLiteral("startup/showSimOutput"), m_showSimOutputOnStart);
    settings.setValue(QStringLiteral("startup/showPlot"), m_showPlotOnStart);
    settings.setValue(QStringLiteral("simulation/autoShowOutput"), m_autoShowSimOutputOnRun);

    settings.setValue(QStringLiteral("statusbar/showZoom"), m_statusShowZoom);
    settings.setValue(QStringLiteral("statusbar/showCoords"), m_statusShowCoords);
    settings.setValue(QStringLiteral("statusbar/showNgspiceVersion"), m_statusShowNgspiceVersion);

    settings.setValue(QStringLiteral("toolbar/showFile"), m_tbShowFile);
    settings.setValue(QStringLiteral("toolbar/showEdit"), m_tbShowEdit);
    settings.setValue(QStringLiteral("toolbar/showTools"), m_tbShowTools);
    settings.setValue(QStringLiteral("toolbar/showZoom"), m_tbShowZoom);
    settings.setValue(QStringLiteral("toolbar/showSimulation"), m_tbShowSim);

    settings.setValue(QStringLiteral("symbols/userPaths"), m_userSymbolPaths);
    settings.setValue(QStringLiteral("simulators/ngspice"), m_ngspiceExecutable);
    settings.setValue(QStringLiteral("simulators/xyce"), m_xyceExecutable);
    settings.setValue(QStringLiteral("simulators/spiceopus"), m_spiceOpusExecutable);
    settings.setValue(QStringLiteral("python/executable"), m_pythonExecutable);
    settings.setValue(QStringLiteral("tools/latexBinDir"), m_latexBinDir);
}

void MainWindow::rebuildMainToolbar() {
    if (!m_mainToolbar) {
        return;
    }

    // Remove all current actions from the toolbar (deleting only transient separators)
    const QList<QAction *> existing = m_mainToolbar->actions();
    for (QAction *act : existing) {
        m_mainToolbar->removeAction(act);
        if (act->isSeparator()) {
            act->deleteLater();
        }
    }

    auto appendSection = [this](bool visible, const QList<QAction *> &acts, bool &anyAdded) {
        if (!visible || acts.isEmpty()) {
            return;
        }
        if (anyAdded) {
            m_mainToolbar->addSeparator();
        }
        for (QAction *act : acts) {
            if (act) {
                m_mainToolbar->addAction(act);
            }
        }
        anyAdded = true;
    };

    bool anyAdded = false;
    appendSection(m_tbShowFile, m_tbFileActions, anyAdded);
    appendSection(m_tbShowEdit, m_tbEditActions, anyAdded);
    appendSection(m_tbShowTools, m_tbToolsActions, anyAdded);
    appendSection(m_tbShowZoom, m_tbZoomActions, anyAdded);
    appendSection(m_tbShowSim, m_tbSimActions, anyAdded);

    if (m_engineCombo) {
        m_engineCombo->setVisible(m_tbShowSim);
    }
}

void MainWindow::applyStatusBarVisibility() {
    m_engineStatusLabel->setVisible(m_statusShowNgspiceVersion);
    m_coordsLabel->setVisible(m_statusShowCoords);
    m_zoomLabel->setVisible(m_statusShowZoom);
}

void MainWindow::applyStartupDocks() {
    auto applyDock = [](ToolDockWidget *dock, bool show) {
        if (dock->isPoppedOut()) {
            if (!show) {
                dock->dockBack(false);
            }
        } else {
            dock->setVisible(show);
        }
    };

    applyDock(m_paletteDock, m_showPaletteOnStart);
    applyDock(m_filesDock, m_showFilesOnStart);
    applyDock(m_editorDock, m_showEditorOnStart);
    applyDock(m_inspectorDock, m_showInspectorOnStart);
    applyDock(m_outputDock, m_showSimOutputOnStart);
    applyDock(m_plotDock, m_showPlotOnStart);

    if (m_showPaletteOnStart && !m_paletteDock->isPoppedOut()) {
        m_paletteDock->raise();
    }
    if (m_showSimOutputOnStart && !m_outputDock->isPoppedOut()) {
        m_outputDock->raise();
    }
}

} // namespace qucsse::app
