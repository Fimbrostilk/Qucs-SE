#pragma once

#include "qucsse/core/symbol_library.h"
#include "qucsse/schematic/code_syntax_highlighter.h"
#include "qucsse/simulation/ngspice_runner.h"

#include <QMainWindow>

#include <memory>

class QAction;
class QCheckBox;
class QCloseEvent;
class QLabel;

namespace qucsse::integrations {
class IFileBrowserHost;
class ISyntaxHighlightService;
class ITextEditorHost;
class PythonBridge;
} // namespace qucsse::integrations

namespace qucsse::plotting {
class PlotWorkspace;
} // namespace qucsse::plotting

namespace qucsse::schematic {
class SchematicCanvas;
} // namespace qucsse::schematic

namespace qucsse::app {

class ComponentPaletteWidget;
class LcapyPanelWidget;
class PropertyInspectorWidget;
class SimulationPanelWidget;
class ToolDockWidget;

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);

protected:
    void closeEvent(QCloseEvent *event) override;

private slots:
    void newSchematic();
    void openSchematicFile();
    void openSchematicPath(const QString &filePath);
    void saveSchematicFile();
    void saveSchematicFileAs();
    void loadStarterRcFilter();

    void openProjectFolder();
    void openEditorFile();
    void saveEditorFile();
    void saveEditorFileAs();
    void revealProjectInFileManager();

    void syncNetlistToEditor(bool force = false);
    void runNgspiceSimulation();
    void stopNgspiceSimulation();
    void checkSimulators();
    void openPreferences();
    void openSymbolEditor(const QString &symbolIdToLoad = QString());
    void openSubcktWizard();
    void reloadSymbolLibraries();
    void openComponentPropertiesDialog(const QString &compId);
    void openCodeBlockPropertiesDialog(const QString &codeBlockId);
    void openResultTablePropertiesDialog(const QString &tableId);
    void openLabelRenameDialog(const QString &labelId);
    void showAboutDialog();

    void refreshInspector();

private:
    void setupDocks();
    void setupMenusAndToolbars();
    void setupStatusBar();
    void loadPreferences();
    void savePreferences();
    void applyStartupDocks();
    void applyStatusBarVisibility();
    void updateWindowTitle();
    void syncLcapyContext();
    QStringList activeSymbolSearchPaths() const;

    core::SymbolLibrary m_symbolLibrary;
    simulation::NgspiceRunner *m_ngspiceRunner = nullptr;
    integrations::PythonBridge *m_pythonBridge = nullptr;

    schematic::SchematicCanvas *m_canvas = nullptr;
    plotting::PlotWorkspace *m_plotWorkspace = nullptr;
    integrations::IFileBrowserHost *m_fileBrowser = nullptr;
    integrations::ITextEditorHost *m_textEditor = nullptr;
    integrations::ISyntaxHighlightService *m_syntaxService = nullptr;
    std::unique_ptr<schematic::ICodeSyntaxProvider> m_canvasSyntaxProvider;

    ComponentPaletteWidget *m_paletteWidget = nullptr;
    PropertyInspectorWidget *m_inspectorWidget = nullptr;
    SimulationPanelWidget *m_simulationPanel = nullptr;
    LcapyPanelWidget *m_lcapyPanel = nullptr;
    QCheckBox *m_liveSyncCheck = nullptr;

    ToolDockWidget *m_filesDock = nullptr;
    ToolDockWidget *m_paletteDock = nullptr;
    ToolDockWidget *m_editorDock = nullptr;
    ToolDockWidget *m_inspectorDock = nullptr;
    ToolDockWidget *m_simDock = nullptr;
    ToolDockWidget *m_plotDock = nullptr;
    ToolDockWidget *m_lcapyDock = nullptr;

    QAction *m_runSimAction = nullptr;
    QAction *m_stopSimAction = nullptr;

    QLabel *m_modeLabel = nullptr;
    QLabel *m_ngspiceVersionLabel = nullptr;
    QLabel *m_coordsLabel = nullptr;
    QLabel *m_zoomLabel = nullptr;

    bool m_showPaletteOnStart = true;
    bool m_showFilesOnStart = true;
    bool m_showEditorOnStart = true;
    bool m_showInspectorOnStart = true;
    bool m_showSimOutputOnStart = true;
    bool m_showPlotOnStart = false;
    bool m_showLcapyOnStart = false;
    bool m_autoShowSimOutputOnRun = true;

    bool m_statusShowZoom = true;
    bool m_statusShowCoords = true;
    bool m_statusShowNgspiceVersion = true;

    QStringList m_userSymbolPaths;
    QString m_pythonExecutable;
};

} // namespace qucsse::app
