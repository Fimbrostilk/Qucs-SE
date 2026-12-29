#pragma once

#include "qucsse/core/symbol_library.h"
#include "qucsse/schematic/code_syntax_highlighter.h"
#include "qucsse/schematic/schematic_appearance.h"
#include "qucsse/schematic/schematic_canvas.h"
#include "qucsse/simulation/ngspice_runner.h"

#include <QList>
#include <QMainWindow>
#include <QMap>
#include <QPointer>

#include <memory>

class QAction;
class QCheckBox;
class QCloseEvent;
class QComboBox;
class QJsonArray;
class QJsonObject;
class QLabel;
class QMenu;
class QTabWidget;
class QToolBar;
class QUndoGroup;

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

struct AppPreferences;
class ComponentPaletteWidget;
class NotebookWidget;
class OutputPanelWidget;
class PropertyInspectorWidget;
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
    void openExampleSchematic(const QString &filePath);
    void newNotebookTab();
    void openNotebookFile();
    void openNotebookPath(const QString &filePath, bool inDock = false);
    void openExampleNotebook(const QString &filePath);
    void openOrCreateCircuitNotebook();
    void saveSchematicFile();
    void saveSchematicFileAs();
    void closeCurrentSchematicTab();
    void closeSchematicTab(int index);
    void onActiveTabChanged(int index);
    void loadStarterRcFilter();

    void openProjectFolder();
    void openEditorFile();
    void saveEditorFile();
    void saveEditorFileAs();
    void revealProjectInFileManager();

    void syncNetlistToEditor(bool force = false);
    void runActiveSimulation();
    void stopActiveSimulation();
    void onSimulationEngineSelected(const QString &engineId);
    void openCircuitikzExportDialog();
    void checkSimulators();
    void openPreferences();
    void openSymbolEditor(const QString &symbolIdToLoad = QString());
    void openSubcktWizard();
    void reloadSymbolLibraries();
    void openComponentPropertiesDialog(const QString &compId);
    void openCodeBlockPropertiesDialog(const QString &codeBlockId);
    void openResultTablePropertiesDialog(const QString &tableId);
    void openSymbolicCardPropertiesDialog(const QString &cardId);
    void createTexBlockAt(const QPointF &scenePos);
    void openLabelRenameDialog(const QString &labelId);
    void showAboutDialog();

    void refreshInspector();

private:
    void setupDocks();
    void setupMenusAndToolbars();
    void populateExamplesMenu(QMenu *menu);
    QString findExamplesRootDir() const;
    void setupStatusBar();
    void loadPreferences();
    void savePreferences();
    void applyPreferences(const AppPreferences &updated, bool applyDockVisibility);
    void applyStartupDocks();
    void applyStatusBarVisibility();
    void rebuildMainToolbar();
    void updateWindowTitle();
    void updateTabTitle(schematic::SchematicCanvas *canvas);
    bool canReuseSoleEmptyTab() const;
    void applyActiveEngineUi(const QString &engineId);
    void updateEngineStatusBadge();
    void executeLcapyScriptFromEditor();
    bool isTexCompilerAvailable() const;
    void renderSymbolicCardSvg(const core::SymbolicCardInstance &card);
    void rehydrateSymbolicCardSvgs(schematic::SchematicCanvas *canvas);
    void onPythonBridgeResponse(quint64 requestId, const QJsonObject &result, const QString &error);
    QStringList activeSymbolSearchPaths() const;
    QString activeSimulationEngine() const;

    schematic::SchematicCanvas *createSchematicTab(core::SchematicDocument doc,
                                                   bool makeCurrent = true);
    NotebookWidget *createNotebookTab(const QString &filePath = QString(), bool makeCurrent = true);
    void wireNotebookWidget(NotebookWidget *nb);
    void applyNotebookCanvasActions(const QJsonArray &actions);
    void updateNotebookTabTitle(NotebookWidget *nb);
    bool saveNotebookWidget(NotebookWidget *nb);
    QList<schematic::SchematicCanvas *> allCanvases() const;
    QList<NotebookWidget *> allNotebooks() const;
    bool saveSchematicCanvas(schematic::SchematicCanvas *canvas, bool forceSaveAs);

    core::SymbolLibrary m_symbolLibrary;
    simulation::NgspiceRunner *m_ngspiceRunner = nullptr;
    integrations::PythonBridge *m_pythonBridge = nullptr;

    QTabWidget *m_canvasTabs = nullptr;
    QUndoGroup *m_undoGroup = nullptr;
    QPointer<schematic::SchematicCanvas> m_canvas;
    plotting::PlotWorkspace *m_plotWorkspace = nullptr;
    integrations::IFileBrowserHost *m_fileBrowser = nullptr;
    integrations::ITextEditorHost *m_textEditor = nullptr;
    integrations::ISyntaxHighlightService *m_syntaxService = nullptr;
    std::unique_ptr<schematic::ICodeSyntaxProvider> m_canvasSyntaxProvider;

    ComponentPaletteWidget *m_paletteWidget = nullptr;
    PropertyInspectorWidget *m_inspectorWidget = nullptr;
    OutputPanelWidget *m_outputPanel = nullptr;
    NotebookWidget *m_dockNotebook = nullptr;
    QCheckBox *m_liveSyncCheck = nullptr;
    QComboBox *m_engineCombo = nullptr;

    ToolDockWidget *m_filesDock = nullptr;
    ToolDockWidget *m_paletteDock = nullptr;
    ToolDockWidget *m_editorDock = nullptr;
    ToolDockWidget *m_inspectorDock = nullptr;
    ToolDockWidget *m_outputDock = nullptr;
    ToolDockWidget *m_plotDock = nullptr;
    ToolDockWidget *m_notebookDock = nullptr;

    QAction *m_runSimAction = nullptr;
    QAction *m_stopSimAction = nullptr;
    QAction *m_exportLatexAction = nullptr;

    QToolBar *m_mainToolbar = nullptr;
    QAction *m_engineComboAction = nullptr;
    QList<QAction *> m_tbFileActions;
    QList<QAction *> m_tbEditActions;
    QList<QAction *> m_tbToolsActions;
    QList<QAction *> m_tbZoomActions;
    QList<QAction *> m_tbSimActions;
    QAction *m_tbToggleFile = nullptr;
    QAction *m_tbToggleEdit = nullptr;
    QAction *m_tbToggleTools = nullptr;
    QAction *m_tbToggleZoom = nullptr;
    QAction *m_tbToggleSim = nullptr;
    bool m_tbShowFile = true;
    bool m_tbShowEdit = true;
    bool m_tbShowTools = true;
    bool m_tbShowZoom = true;
    bool m_tbShowSim = true;

    QLabel *m_modeLabel = nullptr;
    QLabel *m_engineStatusLabel = nullptr;
    QLabel *m_coordsLabel = nullptr;
    QLabel *m_zoomLabel = nullptr;

    quint64 m_pendingLcapySyncId = 0;
    quint64 m_pendingLcapyRunId = 0;
    QPointer<schematic::SchematicCanvas> m_pendingLcapyRunCanvas;
    bool m_runLcapyAfterSync = false;
    QMap<quint64, QString> m_pendingCardSvgIds;

    bool m_showPaletteOnStart = true;
    bool m_showFilesOnStart = true;
    bool m_showEditorOnStart = true;
    bool m_showInspectorOnStart = true;
    bool m_showSimOutputOnStart = true;
    bool m_showPlotOnStart = false;
    bool m_autoShowSimOutputOnRun = true;

    bool m_statusShowZoom = true;
    bool m_statusShowCoords = true;
    bool m_statusShowNgspiceVersion = true;

    schematic::WheelBehavior m_wheelBehavior = schematic::WheelBehavior::PanWithCtrlZoom;
    schematic::SchematicAppearance m_appearance;
    bool m_showScrollBars = true;
    QString m_uiLanguage = QStringLiteral("system");
    QString m_editorBackend = QStringLiteral("auto");
    QString m_uiTheme = QStringLiteral("breeze-dark");
    QString m_fontFamily;
    int m_fontSize = 10;
    int m_gridStep = 20;

    QStringList m_userSymbolPaths;
    QString m_ngspiceExecutable;
    QString m_xyceExecutable;
    QString m_spiceOpusExecutable;
    QString m_pythonExecutable;
    QString m_latexBinDir;
    QString m_lastRawFilePath;
};

} // namespace qucsse::app
