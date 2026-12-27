#include "main_window.h"

#include "app_theme.h"
#include "circuitikz_export_dialog.h"
#include "code_block_properties_dialog.h"
#include "component_palette_widget.h"
#include "component_properties_dialog.h"
#include "display_card_properties_dialog.h"
#include "notebook_widget.h"
#include "output_panel_widget.h"
#include "preferences_dialog.h"
#include "property_inspector_widget.h"
#include "result_table_properties_dialog.h"
#include "save_modified_dialog.h"
#include "scroll_fade_overlay.h"
#include "subckt_wizard_dialog.h"
#include "symbol_editor_dialog.h"
#include "tex_block_dialog.h"
#include "tool_dock_widget.h"

#include "qucsse/core/netlist_generator.h"
#include "qucsse/core/schematic_serializer.h"
#include "qucsse/core/version.h"
#include "qucsse/integrations/file_browser_host.h"
#include "qucsse/integrations/python_bridge.h"
#include "qucsse/integrations/syntax_highlight_service.h"
#include "qucsse/integrations/text_editor_host.h"
#include "qucsse/plotting/plot_workspace.h"
#include "qucsse/schematic/schematic_canvas.h"
#include "qucsse/simulation/simulation_engine.h"

#include <QAction>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QIcon>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTabWidget>
#include <QTimer>
#include <QToolBar>
#include <QUndoGroup>
#include <QVBoxLayout>

#include <algorithm>

namespace qucsse::app {

namespace {

class IntegrationsSyntaxAdapter final : public schematic::ICodeSyntaxProvider {
public:
    explicit IntegrationsSyntaxAdapter(integrations::ISyntaxHighlightService *service)
        : m_service(service) {}

    schematic::CodeCardTheme theme(const QPalette &fallbackPalette) const override {
        schematic::CodeCardTheme out;
        if (!m_service) {
            return out;
        }
        const integrations::EditorThemeColors c = m_service->themeColors(fallbackPalette);
        out.background = c.background;
        out.headerBackground = c.headerBackground;
        out.border = c.border;
        out.foreground = c.foreground;
        out.accent = c.accent;
        out.muted = c.muted;
        return out;
    }

    QList<schematic::HighlightedCodeLine> highlightSpice(
        const QString &code, const QPalette &fallbackPalette) const override {
        return highlightCode(code, QStringLiteral("SPICE"), fallbackPalette);
    }

    QList<schematic::HighlightedCodeLine> highlightCode(
        const QString &code, const QString &mode, const QPalette &fallbackPalette) const override {
        QList<schematic::HighlightedCodeLine> out;
        if (!m_service) {
            return out;
        }
        const auto lines = m_service->highlight(code, mode, fallbackPalette);
        out.reserve(lines.size());
        for (const auto &l : lines) {
            schematic::HighlightedCodeLine hl;
            hl.text = l.text;
            hl.spans.reserve(l.spans.size());
            for (const auto &sp : l.spans) {
                hl.spans.push_back({sp.start, sp.length, sp.color, sp.bold, sp.italic});
            }
            out.push_back(std::move(hl));
        }
        return out;
    }

private:
    integrations::ISyntaxHighlightService *m_service = nullptr;
};

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent),
      m_ngspiceRunner(new simulation::NgspiceRunner(this)),
      m_pythonBridge(new integrations::PythonBridge(this)),
      m_undoGroup(new QUndoGroup(this)) {
    resize(1440, 880);
    setDockNestingEnabled(true);

    m_symbolLibrary.loadDefaultSearchPaths();

    m_syntaxService = integrations::createSyntaxHighlightService(this);
    m_canvasSyntaxProvider = std::make_unique<IntegrationsSyntaxAdapter>(m_syntaxService);

    m_canvasTabs = new QTabWidget(this);
    m_canvasTabs->setDocumentMode(true);
    m_canvasTabs->setTabsClosable(true);
    m_canvasTabs->setMovable(true);
    m_canvasTabs->setTabBarAutoHide(true);
    setCentralWidget(m_canvasTabs);

    connect(m_canvasTabs, &QTabWidget::currentChanged, this, &MainWindow::onActiveTabChanged);
    connect(m_canvasTabs, &QTabWidget::tabCloseRequested, this, &MainWindow::closeSchematicTab);

    connect(m_syntaxService, &integrations::ISyntaxHighlightService::themeChanged, this, [this]() {
        for (auto *c : allCanvases()) {
            c->refreshCodeBlockThemes();
        }
    });

    setupDocks();
    setupMenusAndToolbars();
    setupStatusBar();

    // Workspace signals (always target active schematic tab)
    connect(m_plotWorkspace, &plotting::PlotWorkspace::embedFigureRequested, this,
            [this](const QJsonObject &figureJson) {
                if (m_canvas) {
                    m_canvas->addEmbeddedPlot(figureJson);
                    statusBar()->showMessage(tr("Embedded plot placed on schematic."), 3000);
                }
            });
    connect(m_plotWorkspace, &plotting::PlotWorkspace::embedResultTableRequested, this,
            [this](const core::ResultTableInstance &table) {
                if (m_canvas) {
                    m_canvas->addResultTableAtSuggestedPos(table);
                    statusBar()->showMessage(tr("Embedded results table placed on schematic."),
                                             3000);
                }
            });

    // Palette signals (always target active schematic tab)
    connect(m_paletteWidget, &ComponentPaletteWidget::symbolChosen, this,
            [this](const QString &symId) {
                if (m_canvas) m_canvas->startPlaceComponent(symId);
            });
    connect(m_paletteWidget, &ComponentPaletteWidget::selectModeRequested, this, [this]() {
        if (m_canvas) m_canvas->setSelectMode();
    });
    connect(m_paletteWidget, &ComponentPaletteWidget::wireModeRequested, this, [this]() {
        if (m_canvas) m_canvas->startDrawWire();
    });
    connect(m_paletteWidget, &ComponentPaletteWidget::labelModeRequested, this, [this]() {
        if (m_canvas) m_canvas->startPlaceLabel();
    });
    connect(m_paletteWidget, &ComponentPaletteWidget::codeBlockModeRequested, this, [this]() {
        if (m_canvas) m_canvas->startPlaceCodeBlock();
    });
    connect(m_paletteWidget, &ComponentPaletteWidget::equationsBlockModeRequested, this, [this]() {
        if (m_canvas) m_canvas->startPlaceEquationsBlock();
    });
    connect(m_paletteWidget, &ComponentPaletteWidget::resultTableModeRequested, this, [this]() {
        if (m_canvas) m_canvas->startPlaceResultTable();
    });
    connect(m_paletteWidget, &ComponentPaletteWidget::liveDisplayRequested, this,
            [this](const QString &mode, const QString &title) {
                if (m_canvas) m_canvas->startPlaceLiveDisplay(mode, title);
            });
    connect(m_paletteWidget, &ComponentPaletteWidget::simulationBoxRequested, this,
            [this](const QString &title, const QString &code, const QString &kind) {
                if (m_canvas) {
                    m_canvas->startPlaceCodeBlock(title, code, core::CodeBlockPlacement::Footer,
                                                  kind);
                }
            });
    connect(m_paletteWidget, &ComponentPaletteWidget::symbolEditorRequested, this,
            &MainWindow::openSymbolEditor);
    connect(m_paletteWidget, &ComponentPaletteWidget::subcktWizardRequested, this,
            &MainWindow::openSubcktWizard);
    connect(m_paletteWidget, &ComponentPaletteWidget::reloadLibrariesRequested, this,
            &MainWindow::reloadSymbolLibraries);

    // Unified Properties dock signals (live updates with merged undo on active tab)
    connect(m_inspectorWidget, &PropertyInspectorWidget::componentInstanceEdited, this,
            [this](const core::ComponentInstance &updated, bool mergeable) {
                if (m_canvas) m_canvas->updateComponentInstance(updated, mergeable);
            });
    connect(m_inspectorWidget, &PropertyInspectorWidget::codeBlockEdited, this,
            [this](const core::CodeBlockInstance &updated, bool mergeable) {
                if (m_canvas) m_canvas->updateCodeBlockInstance(updated, mergeable);
            });
    connect(m_inspectorWidget, &PropertyInspectorWidget::resultTableEdited, this,
            [this](const core::ResultTableInstance &updated, bool mergeable) {
                if (m_canvas) m_canvas->updateResultTableInstance(updated, mergeable);
            });
    connect(m_inspectorWidget, &PropertyInspectorWidget::symbolicCardEdited, this,
            [this](const core::SymbolicCardInstance &updated, bool mergeable) {
                if (!m_canvas) return;
                m_canvas->updateSymbolicCardInstance(updated, mergeable);
                if (updated.isTexBlock() && !updated.texCode.trimmed().isEmpty()) {
                    const auto *cur = m_canvas->document().findSymbolicCard(updated.id);
                    if (!cur || !cur->hasFreshCachedSvg()) {
                        renderSymbolicCardSvg(updated);
                    }
                }
            });
    connect(m_inspectorWidget, &PropertyInspectorWidget::labelEdited, this,
            [this](const QString &labelId, const QString &name, bool mergeable) {
                if (m_canvas) m_canvas->updateLabelName(labelId, name, mergeable);
            });
    connect(m_inspectorWidget, &PropertyInspectorWidget::documentTitleEdited, this,
            [this](const QString &title, bool mergeable) {
                if (m_canvas) m_canvas->updateDocumentTitle(title, mergeable);
            });
    connect(m_inspectorWidget, &PropertyInspectorWidget::addCodeBlockRequested, this,
            [this](const QString &title, const QString &initialCode,
                   core::CodeBlockPlacement placement) {
                if (!m_canvas) return;
                core::CodeBlockInstance block;
                block.id = core::SchematicDocument::generateId(QStringLiteral("code"));
                block.title = title;
                block.code = initialCode;
                block.placement = placement;
                m_canvas->addCodeBlockAtSuggestedPos(std::move(block));
            });

    connect(m_textEditor, &integrations::ITextEditorHost::editorConfigChanged, this, [this]() {
        for (auto *c : allCanvases()) {
            c->refreshCodeBlockThemes();
        }
    });

    // File browser signals (open .qse.json on canvas, .ipynb in Notebook, other files in editor)
    connect(m_fileBrowser, &integrations::IFileBrowserHost::fileActivated, this,
            [this](const QString &filePath) {
                if (filePath.endsWith(QStringLiteral(".qse.json"), Qt::CaseInsensitive)) {
                    openSchematicPath(filePath);
                    return;
                }
                if (filePath.endsWith(QStringLiteral(".ipynb"), Qt::CaseInsensitive)) {
                    openNotebookPath(filePath, false);
                    return;
                }
                if (m_textEditor->openFile(filePath)) {
                    m_liveSyncCheck->setChecked(false);
                    m_editorDock->showPanel();
                    statusBar()->showMessage(
                        tr("Opened %1 in editor (Live Netlist Sync paused)").arg(filePath), 4000);
                } else {
                    statusBar()->showMessage(tr("Failed to open %1").arg(filePath), 4000);
                }
            });

    // SPICE CLI runner signals (NGSpice, Xyce, SpiceOpus)
    connect(m_ngspiceRunner, &simulation::NgspiceRunner::started, this, [this]() {
        const auto spec = simulation::SimulationEngineRegistry::findEngine(activeSimulationEngine());
        m_runSimAction->setEnabled(false);
        m_stopSimAction->setEnabled(true);
        m_outputPanel->resetForNewSpiceRun(spec.displayName);
        if (m_autoShowSimOutputOnRun) {
            m_outputDock->showPanel();
        }
        statusBar()->showMessage(tr("Running %1 simulation...").arg(spec.displayName));
    });

    connect(m_ngspiceRunner, &simulation::NgspiceRunner::outputReceived, m_outputPanel,
            &OutputPanelWidget::appendSpiceLog);

    connect(m_ngspiceRunner, &simulation::NgspiceRunner::finished, this,
            [this](const simulation::SimulationRunResult &result) {
                m_runSimAction->setEnabled(true);
                m_stopSimAction->setEnabled(false);
                m_outputPanel->showSpiceResult(result);
                if (result.success && !result.dataset.isEmpty()) {
                    m_lastRawFilePath = result.rawFilePath;
                    m_plotWorkspace->setDataset(result.dataset);
                    if (m_canvas) {
                        m_canvas->setSimulationDataset(result.dataset);
                    }
                    m_plotDock->showPanel();
                }
                statusBar()->showMessage(
                    result.success ? tr("Simulation finished.")
                                   : tr("Simulation failed: %1").arg(result.errorMessage),
                    5000);
            });

    // Python / Lcapy bridge signals
    connect(m_pythonBridge, &integrations::PythonBridge::environmentReady, this,
            [this](const integrations::PythonEnvironmentInfo &) { updateEngineStatusBadge(); });
    connect(m_pythonBridge, &integrations::PythonBridge::responseReceived, this,
            &MainWindow::onPythonBridgeResponse);

    loadPreferences();
    reloadSymbolLibraries();
    loadStarterRcFilter();
    applyStartupDocks();
    applyStatusBarVisibility();
    if (m_canvas) {
        m_canvas->setSelectMode();
        applyActiveEngineUi(m_canvas->document().simulationEngine());
    }
    m_pythonBridge->setLatexBinDir(m_latexBinDir);
    m_pythonBridge->setPythonExecutable(m_pythonExecutable);
}

void MainWindow::closeEvent(QCloseEvent *event) {
    QList<UnsavedSchematicItem> unsaved;
    for (int i = 0; i < m_canvasTabs->count(); ++i) {
        auto *c = qobject_cast<schematic::SchematicCanvas *>(m_canvasTabs->widget(i));
        if (c && c->isModified()) {
            unsaved.push_back({i, c->document().title(), c->document().filePath()});
        }
    }

    if (!unsaved.isEmpty()) {
        SaveModifiedDialog dialog(unsaved, this);
        dialog.exec();
        const auto decision = dialog.decision();
        if (decision == SaveModifiedDialog::Decision::Cancel) {
            event->ignore();
            return;
        }
        if (decision == SaveModifiedDialog::Decision::SaveSelected) {
            const QList<int> indices = dialog.selectedTabIndices();
            for (int idx : indices) {
                auto *c = qobject_cast<schematic::SchematicCanvas *>(m_canvasTabs->widget(idx));
                if (!c) {
                    continue;
                }
                m_canvasTabs->setCurrentIndex(idx);
                if (!saveSchematicCanvas(c, false)) {
                    event->ignore();
                    return;
                }
            }
        }
    }

    if (m_pythonBridge) {
        m_pythonBridge->stop();
    }
    for (ToolDockWidget *dock : {m_filesDock, m_paletteDock, m_editorDock, m_inspectorDock,
                                 m_outputDock, m_plotDock, m_notebookDock}) {
        if (dock) {
            dock->closePoppedOutWindow();
        }
    }
    QMainWindow::closeEvent(event);
}

void MainWindow::setupDocks() {
    // Note: Per Qt documentation, never call setMinimumWidth/Height directly on QDockWidget
    // wrappers, as that breaks Wayland resize/maximize negotiation. Use resizeDocks() instead.

    // Left: Project Files + Component Palette (tabbed)
    m_filesDock = new ToolDockWidget(tr("Project Files"), this);
    m_filesDock->setObjectName(QStringLiteral("ProjectFilesDock"));
    m_fileBrowser = integrations::createFileBrowserHost(m_filesDock, this);
    AppTheme::applyIconsToSubtree(m_fileBrowser->widget());
    m_filesDock->setPanelWidget(m_fileBrowser->widget());
    addDockWidget(Qt::LeftDockWidgetArea, m_filesDock);

    m_paletteDock = new ToolDockWidget(tr("Components"), this);
    m_paletteDock->setObjectName(QStringLiteral("ComponentPaletteDock"));
    m_paletteWidget = new ComponentPaletteWidget(m_paletteDock);
    m_paletteWidget->setSymbolLibrary(&m_symbolLibrary);
    m_paletteDock->setPanelWidget(m_paletteWidget);
    addDockWidget(Qt::LeftDockWidgetArea, m_paletteDock);
    tabifyDockWidget(m_filesDock, m_paletteDock);
    m_paletteDock->raise();

    // Right top: Embedded Kate / Text Editor with Live Sync header
    m_editorDock = new ToolDockWidget(tr("Netlist & Editor"), this);
    m_editorDock->setObjectName(QStringLiteral("TextEditorDock"));
    auto *editorContainer = new QWidget(m_editorDock);
    auto *editorLayout = new QVBoxLayout(editorContainer);
    editorLayout->setContentsMargins(0, 0, 0, 0);
    editorLayout->setSpacing(2);

    auto *syncBar = new QHBoxLayout();
    syncBar->setContentsMargins(6, 4, 6, 2);
    m_liveSyncCheck = new QCheckBox(tr("Live Sync from Schematic"), editorContainer);
    m_liveSyncCheck->setChecked(true);
    m_liveSyncCheck->setToolTip(
        tr("When checked, schematic edits regenerate the active engine's netlist/script automatically.\n"
           "Uncheck to hand-edit before running (F5)."));
    connect(m_liveSyncCheck, &QCheckBox::toggled, this, [this](bool checked) {
        if (checked) {
            syncNetlistToEditor(true);
        }
    });

    auto *regenBtn = new QPushButton(tr("Regenerate"), editorContainer);
    connect(regenBtn, &QPushButton::clicked, this, [this]() { syncNetlistToEditor(true); });

    syncBar->addWidget(m_liveSyncCheck);
    syncBar->addStretch(1);
    syncBar->addWidget(regenBtn);
    editorLayout->addLayout(syncBar);

    m_textEditor = integrations::createTextEditorHost(editorContainer, this);
    editorLayout->addWidget(m_textEditor->widget(), 1);
    m_editorDock->setPanelWidget(editorContainer);
    addDockWidget(Qt::RightDockWidgetArea, m_editorDock);

    // Right bottom: Unified Properties inspector
    m_inspectorDock = new ToolDockWidget(tr("Properties"), this);
    m_inspectorDock->setObjectName(QStringLiteral("PropertyInspectorDock"));
    m_inspectorWidget = new PropertyInspectorWidget(m_inspectorDock);
    m_inspectorDock->setPanelWidget(m_inspectorWidget);
    addDockWidget(Qt::RightDockWidgetArea, m_inspectorDock);
    splitDockWidget(m_editorDock, m_inspectorDock, Qt::Vertical);

    // Bottom: Unified Dynamic Output + Plot Workspace
    m_outputDock = new ToolDockWidget(tr("Output"), this);
    m_outputDock->setObjectName(QStringLiteral("OutputDock"));
    m_outputPanel = new OutputPanelWidget(m_outputDock);
    m_outputDock->setPanelWidget(m_outputPanel);
    addDockWidget(Qt::BottomDockWidgetArea, m_outputDock);

    m_plotDock = new ToolDockWidget(tr("Plot Workspace"), this);
    m_plotDock->setObjectName(QStringLiteral("PlotWorkspaceDock"));
    m_plotWorkspace = new plotting::PlotWorkspace(m_plotDock);
    AppTheme::applyIconsToSubtree(m_plotWorkspace);
    for (QScrollArea *sa : m_plotWorkspace->findChildren<QScrollArea *>()) {
        ScrollFadeOverlay::attach(sa);
    }
    m_plotDock->setPanelWidget(m_plotWorkspace);
    addDockWidget(Qt::BottomDockWidgetArea, m_plotDock);
    tabifyDockWidget(m_outputDock, m_plotDock);

    m_notebookDock = new ToolDockWidget(tr("Notebook (.ipynb)"), this);
    m_notebookDock->setObjectName(QStringLiteral("NotebookDock"));
    m_dockNotebook = new NotebookWidget(m_pythonBridge, m_notebookDock);
    wireNotebookWidget(m_dockNotebook);
    m_notebookDock->setPanelWidget(m_dockNotebook);
    addDockWidget(Qt::BottomDockWidgetArea, m_notebookDock);
    tabifyDockWidget(m_plotDock, m_notebookDock);
    m_outputDock->raise();
    m_notebookDock->hide();

    connect(m_outputPanel, &OutputPanelWidget::embedSymbolicCardRequested, this,
            [this](const core::SymbolicCardInstance &card) {
                if (m_canvas) {
                    m_canvas->addSymbolicCardAtSuggestedPos(card);
                    statusBar()->showMessage(tr("Embedded Lcapy symbolic result on schematic."),
                                             3500);
                }
            });
    connect(m_outputPanel, &OutputPanelWidget::statusMessageRequested, this,
            [this](const QString &msg) { statusBar()->showMessage(msg, 3500); });

    // Ensure status bar stays visible and properly laid out whenever bottom docks toggle/close
    for (ToolDockWidget *dock : {m_outputDock, m_plotDock, m_notebookDock}) {
        connect(dock, &QDockWidget::visibilityChanged, this, [this](bool) {
            QTimer::singleShot(0, this, [this]() {
                if (auto *sb = statusBar()) {
                    sb->show();
                    sb->updateGeometry();
                }
            });
        });
    }

    resizeDocks({m_paletteDock, m_editorDock}, {250, 360}, Qt::Horizontal);
    resizeDocks({m_outputDock, m_plotDock}, {240, 240}, Qt::Vertical);
}

void MainWindow::setupMenusAndToolbars() {
    auto *fileMenu = menuBar()->addMenu(tr("&File"));

    auto *newSchAct = fileMenu->addAction(AppTheme::icon(QStringLiteral("document-new")),
                                          tr("&New Schematic"), this, &MainWindow::newSchematic);
    newSchAct->setShortcut(QKeySequence::New);

    auto *openSchAct = fileMenu->addAction(AppTheme::icon(QStringLiteral("document-open")),
                                           tr("&Open Schematic (.qse.json)..."), this,
                                           &MainWindow::openSchematicFile);
    openSchAct->setShortcut(QKeySequence::Open);

    auto *fileExamplesMenu = fileMenu->addMenu(
        AppTheme::icon(QStringLiteral("help-contents"), QStringLiteral("document-open-folder")),
        tr("Examples && &Tutorials"));
    populateExamplesMenu(fileExamplesMenu);

    auto *saveSchAct = fileMenu->addAction(AppTheme::icon(QStringLiteral("document-save")),
                                           tr("&Save Schematic"), this,
                                           &MainWindow::saveSchematicFile);
    saveSchAct->setShortcut(QKeySequence::Save);

    auto *saveSchAsAct = fileMenu->addAction(AppTheme::icon(QStringLiteral("document-save-as")),
                                             tr("Save Schematic &As..."), this,
                                             &MainWindow::saveSchematicFileAs);
    saveSchAsAct->setShortcut(QKeySequence::SaveAs);

    auto *closeSchAct = fileMenu->addAction(AppTheme::icon(QStringLiteral("document-close")),
                                            tr("&Close Tab"), this,
                                            &MainWindow::closeCurrentSchematicTab);
    closeSchAct->setShortcut(QKeySequence::Close);

    fileMenu->addSeparator();
    fileMenu->addAction(AppTheme::icon(QStringLiteral("code-context")),
                        tr("New &Notebook (.ipynb)"), this, &MainWindow::newNotebookTab);
    fileMenu->addAction(AppTheme::icon(QStringLiteral("document-open")),
                        tr("Open Notebook (.ipynb)..."), this, &MainWindow::openNotebookFile);

    fileMenu->addSeparator();
    auto *openFolderAct = fileMenu->addAction(
        AppTheme::icon(QStringLiteral("folder-open")), tr("Open Project &Folder..."), this,
        &MainWindow::openProjectFolder);
    openFolderAct->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_O));

    fileMenu->addAction(AppTheme::icon(QStringLiteral("document-edit")),
                        tr("Open Text File in &Editor..."), this, &MainWindow::openEditorFile);
    fileMenu->addAction(AppTheme::icon(QStringLiteral("document-save")),
                        tr("Save Editor Netlist/File"), this, &MainWindow::saveEditorFile);
    fileMenu->addAction(AppTheme::icon(QStringLiteral("document-save-as")),
                        tr("Save Editor Netlist/File As..."), this, &MainWindow::saveEditorFileAs);

    fileMenu->addSeparator();
    fileMenu->addAction(AppTheme::icon(QStringLiteral("system-file-manager")),
                        tr("Reveal Project in File Manager"), this,
                        &MainWindow::revealProjectInFileManager);

    fileMenu->addSeparator();
    auto *quitAct = fileMenu->addAction(AppTheme::icon(QStringLiteral("application-exit")),
                                        tr("&Quit"), this, &QWidget::close);
    quitAct->setShortcut(QKeySequence::Quit);

    // Edit menu
    auto *editMenu = menuBar()->addMenu(tr("&Edit"));
    QAction *undoAct = m_undoGroup->createUndoAction(this, tr("&Undo"));
    undoAct->setIcon(AppTheme::icon(QStringLiteral("edit-undo")));
    undoAct->setShortcut(QKeySequence::Undo);
    editMenu->addAction(undoAct);

    QAction *redoAct = m_undoGroup->createRedoAction(this, tr("&Redo"));
    redoAct->setIcon(AppTheme::icon(QStringLiteral("edit-redo")));
    redoAct->setShortcut(QKeySequence::Redo);
    editMenu->addAction(redoAct);

    editMenu->addSeparator();
    auto *moveTextAct = editMenu->addAction(AppTheme::icon(QStringLiteral("transform-move")),
                                            tr("Move Component &Label (K)"), this, [this]() {
                                                if (m_canvas) m_canvas->startMoveTextMode();
                                            });

    auto *rotateAct = editMenu->addAction(AppTheme::icon(QStringLiteral("object-rotate-right")),
                                          tr("&Rotate (R)"), this, [this]() {
                                              if (m_canvas) m_canvas->rotateSelected();
                                          });
    auto *mirrorAct = editMenu->addAction(AppTheme::icon(QStringLiteral("object-flip-horizontal")),
                                          tr("&Mirror X (M)"), this, [this]() {
                                              if (m_canvas) m_canvas->mirrorSelected();
                                          });
    auto *deleteAct = editMenu->addAction(AppTheme::icon(QStringLiteral("edit-delete")),
                                          tr("&Delete (Del)"), this, [this]() {
                                              if (m_canvas) m_canvas->deleteSelected();
                                          });

    editMenu->addSeparator();
    auto *prefsAct = editMenu->addAction(AppTheme::icon(QStringLiteral("configure")),
                                         tr("&Preferences..."), this,
                                         &MainWindow::openPreferences);
    prefsAct->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Comma));

    // Schematic menu
    auto *schMenu = menuBar()->addMenu(tr("S&chematic"));
    auto *selectAct = schMenu->addAction(AppTheme::icon(QStringLiteral("edit-select")),
                                         tr("&Select / Move (Esc)"), this, [this]() {
                                             if (m_canvas) m_canvas->setSelectMode();
                                         });
    auto *wireAct = schMenu->addAction(AppTheme::icon(QStringLiteral("draw-line")),
                                       tr("Draw &Wire (W)"), this, [this]() {
                                           if (m_canvas) m_canvas->startDrawWire();
                                       });
    auto *labelAct = schMenu->addAction(AppTheme::icon(QStringLiteral("tag")),
                                        tr("Place Net &Label (L)"), this, [this]() {
                                            if (m_canvas) m_canvas->startPlaceLabel();
                                        });
    auto *codeBlockAct = schMenu->addAction(AppTheme::icon(QStringLiteral("code-context")),
                                            tr("Place SPICE &Code Block"), this, [this]() {
                                                if (m_canvas) m_canvas->startPlaceCodeBlock();
                                            });
    schMenu->addAction(AppTheme::icon(QStringLiteral("accessories-calculator")),
                       tr("Place &Equations Block (fx)"), this, [this]() {
                           if (m_canvas) m_canvas->startPlaceEquationsBlock();
                       });
    schMenu->addAction(AppTheme::icon(QStringLiteral("view-form-table")),
                       tr("Place Results &Table (Σ)"), this, [this]() {
                           if (m_canvas) m_canvas->startPlaceResultTable();
                       });
    schMenu->addAction(AppTheme::icon(QStringLiteral("view-preview")),
                       tr("Place Live &Display Block"), this, [this]() {
                           if (!m_canvas) return;
                           const bool isLcapy =
                               (activeSimulationEngine() == QStringLiteral("lcapy"));
                           m_canvas->startPlaceLiveDisplay(
                               isLcapy ? QStringLiteral("live_show") : QStringLiteral("live_vars"),
                               isLcapy ? tr("Lcapy Output") : tr("Variables"));
                       });
    auto *probeAct = schMenu->addAction(AppTheme::icon(QStringLiteral("crosshairs")),
                                        tr("&Probe Net / Current (P)"), this, [this]() {
                                            if (m_canvas) m_canvas->startProbeMode();
                                        });
    schMenu->addSeparator();
    schMenu->addAction(tr("Load Starter RC Low-Pass Filter"), this,
                       &MainWindow::loadStarterRcFilter);

    // View menu
    auto *viewMenu = menuBar()->addMenu(tr("&View"));
    auto *zoomInAct = viewMenu->addAction(AppTheme::icon(QStringLiteral("zoom-in")),
                                          tr("Zoom &In"), this, [this]() {
                                              if (m_canvas) m_canvas->zoomIn();
                                          });
    zoomInAct->setShortcuts({
        QKeySequence::ZoomIn,
        QKeySequence(Qt::CTRL | Qt::Key_Equal),
        QKeySequence(Qt::CTRL | Qt::Key_Plus),
    });

    auto *zoomOutAct = viewMenu->addAction(AppTheme::icon(QStringLiteral("zoom-out")),
                                           tr("Zoom &Out"), this, [this]() {
                                               if (m_canvas) m_canvas->zoomOut();
                                           });
    zoomOutAct->setShortcuts({
        QKeySequence::ZoomOut,
        QKeySequence(Qt::CTRL | Qt::Key_Minus),
    });

    auto *resetViewAct = viewMenu->addAction(AppTheme::icon(QStringLiteral("zoom-original")),
                                             tr("&Reset View"), this, [this]() {
                                                 if (m_canvas) m_canvas->resetView();
                                             });
    resetViewAct->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_0));

    viewMenu->addSeparator();
    m_editorDock->toggleViewAction()->setText(tr("Netlist && Editor"));
    viewMenu->addAction(m_paletteDock->toggleViewAction());
    viewMenu->addAction(m_filesDock->toggleViewAction());
    viewMenu->addAction(m_editorDock->toggleViewAction());
    viewMenu->addAction(m_inspectorDock->toggleViewAction());
    viewMenu->addAction(m_outputDock->toggleViewAction());
    viewMenu->addAction(m_plotDock->toggleViewAction());
    viewMenu->addAction(m_notebookDock->toggleViewAction());
    viewMenu->addSeparator();
    auto *toolbarMenu = viewMenu->addMenu(tr("&Main Toolbar"));

    // Simulation menu
    auto *simMenu = menuBar()->addMenu(tr("&Simulation"));
    m_runSimAction = simMenu->addAction(AppTheme::icon(QStringLiteral("media-playback-start")),
                                        tr("&Run Simulation"), this,
                                        &MainWindow::runActiveSimulation);
    m_runSimAction->setShortcut(QKeySequence(Qt::Key_F5));

    m_stopSimAction = simMenu->addAction(AppTheme::icon(QStringLiteral("media-playback-stop")),
                                         tr("&Stop Simulation"), this,
                                         &MainWindow::stopActiveSimulation);
    m_stopSimAction->setShortcut(QKeySequence(Qt::SHIFT | Qt::Key_F5));
    m_stopSimAction->setEnabled(false);

    simMenu->addSeparator();
    auto *engineMenu = simMenu->addMenu(tr("Simulation &Engine"));
    for (const auto &eng : simulation::SimulationEngineRegistry::allEngines()) {
        engineMenu->addAction(eng.displayName, this, [this, id = eng.id]() {
            onSimulationEngineSelected(id);
        });
    }

    simMenu->addSeparator();
    simMenu->addAction(AppTheme::icon(QStringLiteral("view-refresh")),
                       tr("Re&generate Netlist / Script"), this,
                       [this]() { syncNetlistToEditor(true); });
    simMenu->addAction(AppTheme::icon(QStringLiteral("system-run")),
                       tr("Check &Simulators"), this, &MainWindow::checkSimulators);

    // Tools menu (Symbol authoring, LaTeX export & libraries)
    auto *toolsMenu = menuBar()->addMenu(tr("&Tools"));
    toolsMenu->addAction(AppTheme::icon(QStringLiteral("draw-freehand")),
                         tr("&Symbol Editor..."), this,
                         [this]() { openSymbolEditor(QString()); });
    toolsMenu->addAction(AppTheme::icon(QStringLiteral("document-import")),
                         tr("Import SPICE &.subckt Symbol Wizard..."), this,
                         &MainWindow::openSubcktWizard);
    toolsMenu->addSeparator();
    toolsMenu->addAction(
        AppTheme::icon(QStringLiteral("insert-math-expression"),
                       QStringLiteral("accessories-character-map")),
        tr("Add &TeX..."), this, [this]() {
            if (m_canvas) {
                m_canvas->startPlaceTexBlock();
            }
        });
    m_exportLatexAction = toolsMenu->addAction(
        AppTheme::icon(QStringLiteral("document-export")),
        tr("Export LaTeX / &CircuiTikZ..."), this, &MainWindow::openCircuitikzExportDialog);
    toolsMenu->addAction(AppTheme::icon(QStringLiteral("code-context")),
                         tr("Open / Create Circuit &Notebook (.ipynb)..."), this,
                         &MainWindow::openOrCreateCircuitNotebook);
    toolsMenu->addSeparator();
    toolsMenu->addAction(AppTheme::icon(QStringLiteral("view-refresh")),
                         tr("&Reload Symbol Libraries"), this,
                         &MainWindow::reloadSymbolLibraries);

    // Help menu
    auto *helpMenu = menuBar()->addMenu(tr("&Help"));
    auto *helpTutorialsMenu = helpMenu->addMenu(
        AppTheme::icon(QStringLiteral("help-contents"), QStringLiteral("document-open-folder")),
        tr("&Tutorials && Examples"));
    populateExamplesMenu(helpTutorialsMenu);
    helpMenu->addSeparator();
    helpMenu->addAction(AppTheme::icon(QStringLiteral("help-about")), tr("&About Qucs-SE"), this,
                        &MainWindow::showAboutDialog);

    // Main Toolbar (modular sections toggleable from View -> Main Toolbar)
    m_mainToolbar = addToolBar(tr("Main"));
    m_mainToolbar->setObjectName(QStringLiteral("MainToolBar"));

    m_engineCombo = new QComboBox(m_mainToolbar);
    m_engineCombo->setToolTip(tr("Select the simulation engine for the active schematic"));
    for (const auto &eng : simulation::SimulationEngineRegistry::allEngines()) {
        m_engineCombo->addItem(eng.displayName, eng.id);
    }
    connect(m_engineCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (idx >= 0) {
            onSimulationEngineSelected(m_engineCombo->itemData(idx).toString());
        }
    });
    m_engineComboAction = m_mainToolbar->addWidget(m_engineCombo);
    m_engineComboAction->setParent(this);

    m_tbFileActions = {newSchAct, openSchAct, saveSchAct};
    m_tbEditActions = {undoAct, redoAct};
    m_tbToolsActions = {selectAct, wireAct, labelAct, codeBlockAct, probeAct,
                        moveTextAct, rotateAct, mirrorAct, deleteAct};
    m_tbZoomActions = {zoomInAct, zoomOutAct, resetViewAct};
    m_tbSimActions = {m_engineComboAction, m_runSimAction, m_stopSimAction};

    toolbarMenu->addAction(m_mainToolbar->toggleViewAction());
    toolbarMenu->addSeparator();

    auto makeSectionToggle = [this, toolbarMenu](const QString &label, bool &flag) -> QAction * {
        auto *act = toolbarMenu->addAction(label);
        act->setCheckable(true);
        act->setChecked(flag);
        connect(act, &QAction::toggled, this, [this, &flag](bool checked) {
            flag = checked;
            rebuildMainToolbar();
            savePreferences();
        });
        return act;
    };
    m_tbToggleFile = makeSectionToggle(tr("File (New / Open / Save)"), m_tbShowFile);
    m_tbToggleEdit = makeSectionToggle(tr("Undo / Redo"), m_tbShowEdit);
    m_tbToggleTools = makeSectionToggle(tr("Schematic Tools"), m_tbShowTools);
    m_tbToggleZoom = makeSectionToggle(tr("Zoom Controls"), m_tbShowZoom);
    m_tbToggleSim = makeSectionToggle(tr("Simulation Controls"), m_tbShowSim);

    rebuildMainToolbar();
}

void MainWindow::setupStatusBar() {
    auto *sb = statusBar();
    sb->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    sb->setMinimumHeight(24);

    m_modeLabel = new QLabel(tr("Mode: Select"), sb);
    sb->addWidget(m_modeLabel);

    m_engineStatusLabel = new QLabel(tr("NGSpice"), sb);
    m_coordsLabel = new QLabel(tr("X: 0  Y: 0"), sb);
    m_zoomLabel = new QLabel(tr("100%"), sb);

    m_engineStatusLabel->setContentsMargins(8, 0, 8, 0);
    m_coordsLabel->setContentsMargins(8, 0, 8, 0);
    m_zoomLabel->setContentsMargins(8, 0, 4, 0);

    sb->addPermanentWidget(m_engineStatusLabel);
    sb->addPermanentWidget(m_coordsLabel);
    sb->addPermanentWidget(m_zoomLabel);
    updateEngineStatusBadge();
}

QList<schematic::SchematicCanvas *> MainWindow::allCanvases() const {
    QList<schematic::SchematicCanvas *> out;
    if (!m_canvasTabs) {
        return out;
    }
    for (int i = 0; i < m_canvasTabs->count(); ++i) {
        if (auto *c = qobject_cast<schematic::SchematicCanvas *>(m_canvasTabs->widget(i))) {
            out.push_back(c);
        }
    }
    return out;
}

schematic::SchematicCanvas *MainWindow::createSchematicTab(core::SchematicDocument doc,
                                                           bool makeCurrent) {
    auto *canvas = new schematic::SchematicCanvas(m_canvasTabs);
    canvas->setSymbolLibrary(&m_symbolLibrary);
    canvas->setCodeSyntaxProvider(m_canvasSyntaxProvider.get());
    canvas->setWheelBehavior(m_wheelBehavior);
    canvas->setAppearance(m_appearance);
    canvas->setScrollBarsVisible(m_showScrollBars);
    canvas->setGridStep(m_gridStep);
    canvas->setDocument(std::move(doc));

    m_undoGroup->addStack(canvas->undoStack());

    connect(canvas, &schematic::SchematicCanvas::cursorPositionChanged, this,
            [this, canvas](const QPointF &pos) {
                if (canvas == m_canvas && m_coordsLabel) {
                    m_coordsLabel->setText(
                        tr("X: %1  Y: %2").arg(pos.x(), 0, 'f', 0).arg(pos.y(), 0, 'f', 0));
                }
            });
    connect(canvas, &schematic::SchematicCanvas::zoomChanged, this,
            [this, canvas](double factor) {
                if (canvas == m_canvas && m_zoomLabel) {
                    m_zoomLabel->setText(tr("%1%").arg(qRound(factor * 100.0)));
                }
            });
    connect(canvas, &schematic::SchematicCanvas::editorModeChanged, this,
            [this, canvas](schematic::EditorMode, const QString &hint) {
                if (canvas == m_canvas && m_modeLabel) {
                    m_modeLabel->setText(hint);
                }
            });
    connect(canvas, &schematic::SchematicCanvas::documentChanged, this, [this, canvas]() {
        updateTabTitle(canvas);
        if (canvas == m_canvas) {
            m_plotWorkspace->setEquationBlocks(canvas->document().codeBlocks());
            refreshInspector();
            syncNetlistToEditor(false);
            updateWindowTitle();
        }
    });
    connect(canvas, &schematic::SchematicCanvas::modifiedChanged, this, [this, canvas](bool) {
        updateTabTitle(canvas);
        if (canvas == m_canvas) {
            updateWindowTitle();
        }
    });
    connect(canvas, &schematic::SchematicCanvas::selectionChanged, this, [this, canvas]() {
        if (canvas == m_canvas) {
            refreshInspector();
        }
    });
    connect(canvas, &schematic::SchematicCanvas::componentDoubleClicked, this,
            &MainWindow::openComponentPropertiesDialog);
    connect(canvas, &schematic::SchematicCanvas::codeBlockDoubleClicked, this,
            &MainWindow::openCodeBlockPropertiesDialog);
    connect(canvas, &schematic::SchematicCanvas::resultTableDoubleClicked, this,
            &MainWindow::openResultTablePropertiesDialog);
    connect(canvas, &schematic::SchematicCanvas::symbolicCardDoubleClicked, this,
            &MainWindow::openSymbolicCardPropertiesDialog);
    connect(canvas, &schematic::SchematicCanvas::texBlockPlacementRequested, this,
            &MainWindow::createTexBlockAt);
    connect(canvas, &schematic::SchematicCanvas::labelDoubleClicked, this,
            &MainWindow::openLabelRenameDialog);
    connect(canvas, &schematic::SchematicCanvas::embeddedPlotDoubleClicked, this,
            [this, canvas](const QString &plotId) {
                if (canvas != m_canvas) {
                    return;
                }
                if (const auto *ep = canvas->document().findEmbeddedPlot(plotId)) {
                    m_plotWorkspace->openOrFocusFigure(ep->figureJson);
                    m_plotDock->showPanel();
                }
            });
    connect(canvas, &schematic::SchematicCanvas::netProbed, this, [this](const QString &netName) {
        if (m_plotWorkspace->probeNet(netName)) {
            m_plotDock->showPanel();
            statusBar()->showMessage(tr("Probed v(%1)").arg(netName), 2500);
        } else {
            statusBar()->showMessage(tr("Run NGSpice (F5) first to probe v(%1)").arg(netName),
                                     3500);
        }
    });
    connect(canvas, &schematic::SchematicCanvas::componentCurrentProbed, this,
            [this](const QString &designator) {
                if (m_plotWorkspace->probeCurrent(designator)) {
                    m_plotDock->showPanel();
                    statusBar()->showMessage(tr("Probed i(%1)").arg(designator), 2500);
                } else {
                    statusBar()->showMessage(
                        tr("No current vector i(%1) in active simulation").arg(designator), 3000);
                }
            });

    const int idx = m_canvasTabs->addTab(canvas, QString());
    updateTabTitle(canvas);
    if (makeCurrent) {
        m_canvasTabs->setCurrentIndex(idx);
    }
    return canvas;
}

void MainWindow::onActiveTabChanged(int index) {
    QWidget *w = m_canvasTabs->widget(index);
    if (auto *canvas = qobject_cast<schematic::SchematicCanvas *>(w)) {
        m_canvas = canvas;
        m_undoGroup->setActiveStack(m_canvas->undoStack());
        m_plotWorkspace->setEquationBlocks(m_canvas->document().codeBlocks());
        if (!m_canvas->simulationDataset().isEmpty()) {
            m_plotWorkspace->setDataset(m_canvas->simulationDataset());
        }
        if (m_zoomLabel) {
            m_zoomLabel->setText(tr("%1%").arg(qRound(m_canvas->zoomFactor() * 100.0)));
        }
        if (m_modeLabel) {
            m_modeLabel->setText(tr("Mode: Select"));
        }
        for (auto *nb : allNotebooks()) {
            nb->setLinkedCircuitTitle(m_canvas->document().title());
        }
        refreshInspector();
        applyActiveEngineUi(m_canvas->document().simulationEngine());
        updateWindowTitle();
        return;
    }
    if (auto *nb = qobject_cast<NotebookWidget *>(w)) {
        if (m_canvas) {
            nb->setLinkedCircuitTitle(m_canvas->document().title());
        }
        setWindowTitle(QStringLiteral("%1 — %2").arg(core::applicationName(), nb->displayTitle()));
    }
}

QList<NotebookWidget *> MainWindow::allNotebooks() const {
    QList<NotebookWidget *> out;
    if (m_dockNotebook) {
        out.push_back(m_dockNotebook);
    }
    if (m_canvasTabs) {
        for (int i = 0; i < m_canvasTabs->count(); ++i) {
            if (auto *nb = qobject_cast<NotebookWidget *>(m_canvasTabs->widget(i))) {
                out.push_back(nb);
            }
        }
    }
    return out;
}

void MainWindow::wireNotebookWidget(NotebookWidget *nb) {
    if (!nb) return;
    nb->setViModeEnabled(m_textEditor ? m_textEditor->viModeEnabled() : false);
    nb->setScrollBarsVisible(m_showScrollBars);
    if (m_canvas) {
        nb->setLinkedCircuitTitle(m_canvas->document().title());
    }
    nb->setContextProvider([this]() -> NotebookCircuitContext {
        NotebookCircuitContext ctx;
        ctx.symbolPaths = activeSymbolSearchPaths();
        ctx.lastRawPath = m_lastRawFilePath;
        ctx.ngspiceExecutable = m_ngspiceExecutable;
        if (m_canvas) {
            ctx.circuitTitle = m_canvas->document().title();
            ctx.schematicJson = core::SchematicSerializer::toJsonObject(m_canvas->document());
        }
        return ctx;
    });
    connect(nb, &NotebookWidget::statusMessageRequested, this,
            [this](const QString &msg) { statusBar()->showMessage(msg, 3500); });
    connect(nb, &NotebookWidget::canvasActionsRequested, this,
            &MainWindow::applyNotebookCanvasActions);
}

NotebookWidget *MainWindow::createNotebookTab(const QString &filePath, bool makeCurrent) {
    auto *nb = new NotebookWidget(m_pythonBridge, m_canvasTabs);
    wireNotebookWidget(nb);
    if (!filePath.isEmpty()) {
        QString err;
        if (!nb->loadFromFile(filePath, &err)) {
            QMessageBox::warning(this, tr("Open Notebook Failed"), err);
            nb->deleteLater();
            return nullptr;
        }
    } else if (m_canvas) {
        nb->newNotebook(m_canvas->document().title());
    }

    connect(nb, &NotebookWidget::titleChanged, this,
            [this, nb](const QString &) { updateNotebookTabTitle(nb); });
    connect(nb, &NotebookWidget::modifiedChanged, this,
            [this, nb](bool) { updateNotebookTabTitle(nb); });

    const int idx = m_canvasTabs->addTab(nb, nb->displayTitle());
    updateNotebookTabTitle(nb);
    if (makeCurrent) {
        m_canvasTabs->setCurrentIndex(idx);
    }
    return nb;
}

void MainWindow::updateNotebookTabTitle(NotebookWidget *nb) {
    if (!nb || !m_canvasTabs) return;
    const int idx = m_canvasTabs->indexOf(nb);
    if (idx < 0) return;
    QString label = nb->displayTitle();
    if (nb->isModified()) {
        label += QStringLiteral(" *");
    }
    m_canvasTabs->setTabText(idx, label);
    m_canvasTabs->setTabToolTip(idx, nb->filePath().isEmpty() ? nb->displayTitle() : nb->filePath());
}

void MainWindow::newNotebookTab() {
    createNotebookTab(QString(), true);
    statusBar()->showMessage(tr("Opened new Jupyter Notebook tab."), 3000);
}

void MainWindow::openNotebookFile() {
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Open Jupyter Notebook"), m_fileBrowser->rootDirectory(),
        tr("Jupyter Notebooks (*.ipynb);;All Files (*)"));
    if (!path.isEmpty()) {
        openNotebookPath(path, false);
    }
}

void MainWindow::openNotebookPath(const QString &filePath, bool inDock) {
    const QString absPath = QFileInfo(filePath).absoluteFilePath();
    if (inDock && m_dockNotebook) {
        QString err;
        if (m_dockNotebook->loadFromFile(absPath, &err)) {
            m_notebookDock->showPanel();
        } else {
            QMessageBox::warning(this, tr("Open Notebook Failed"), err);
        }
        return;
    }

    for (int i = 0; i < m_canvasTabs->count(); ++i) {
        auto *nb = qobject_cast<NotebookWidget *>(m_canvasTabs->widget(i));
        if (nb && !nb->filePath().isEmpty() &&
            QFileInfo(nb->filePath()).absoluteFilePath() == absPath) {
            m_canvasTabs->setCurrentIndex(i);
            return;
        }
    }
    createNotebookTab(absPath, true);
}

void MainWindow::openOrCreateCircuitNotebook() {
    if (!m_canvas) {
        m_notebookDock->showPanel();
        return;
    }
    const QString schPath = m_canvas->document().filePath();
    QString linkedPath = m_canvas->document().notebookPath().trimmed();

    QString resolved;
    if (!linkedPath.isEmpty()) {
        QFileInfo fi(linkedPath);
        if (fi.isRelative() && !schPath.isEmpty()) {
            resolved = QFileInfo(schPath).dir().filePath(linkedPath);
        } else {
            resolved = fi.absoluteFilePath();
        }
    }
    if ((resolved.isEmpty() || !QFileInfo::exists(resolved)) && !schPath.isEmpty()) {
        QString stem = schPath;
        if (stem.endsWith(QStringLiteral(".qse.json"), Qt::CaseInsensitive)) {
            stem.chop(9);
        } else {
            stem = QFileInfo(schPath).dir().filePath(QFileInfo(schPath).completeBaseName());
        }
        const QString autoPath = stem + QStringLiteral(".ipynb");
        if (QFileInfo::exists(autoPath)) {
            resolved = autoPath;
        }
    }

    if (!resolved.isEmpty() && QFileInfo::exists(resolved)) {
        openNotebookPath(resolved, true);
        statusBar()->showMessage(tr("Opened companion notebook: %1").arg(resolved), 3500);
        return;
    }

    // Create a fresh companion notebook side-by-side in the dock
    m_dockNotebook->newNotebook(m_canvas->document().title());
    if (!schPath.isEmpty()) {
        QString stem = schPath;
        if (stem.endsWith(QStringLiteral(".qse.json"), Qt::CaseInsensitive)) {
            stem.chop(9);
        }
        const QString suggested = stem + QStringLiteral(".ipynb");
        QString err;
        if (m_dockNotebook->saveToFile(suggested, &err)) {
            const QString rel = QFileInfo(schPath).dir().relativeFilePath(suggested);
            m_canvas->mutableDocument().setNotebookPath(rel);
        }
    }
    m_notebookDock->showPanel();
    statusBar()->showMessage(tr("Opened companion notebook side-by-side with circuit."), 3500);
}

void MainWindow::applyNotebookCanvasActions(const QJsonArray &actions) {
    if (!m_canvas || actions.isEmpty()) {
        return;
    }

    // Collect all set_param edits into ONE atomic QUndoStack macro (single Ctrl+Z reverts entire cell)
    QList<QJsonObject> paramEdits;
    QList<QJsonObject> pushOps;
    for (const QJsonValue &v : actions) {
        if (!v.isObject()) continue;
        const QJsonObject obj = v.toObject();
        if (obj.value(QStringLiteral("action")).toString() == QStringLiteral("set_param")) {
            paramEdits.push_back(obj);
        } else {
            pushOps.push_back(obj);
        }
    }

    if (!paramEdits.isEmpty()) {
        m_canvas->undoStack()->beginMacro(tr("Notebook cell edits"));
        for (const QJsonObject &edit : paramEdits) {
            const QString desig = edit.value(QStringLiteral("designator")).toString().trimmed();
            const QString param = edit.value(QStringLiteral("param")).toString(QStringLiteral("value")).trimmed();
            const QString value = edit.value(QStringLiteral("value")).toString();
            for (const auto &comp : m_canvas->document().components()) {
                if (comp.designator.compare(desig, Qt::CaseInsensitive) == 0) {
                    core::ComponentInstance updated = comp;
                    updated.parameters.insert(param.isEmpty() ? QStringLiteral("value") : param, value);
                    m_canvas->updateComponentInstance(updated, false);
                    break;
                }
            }
        }
        m_canvas->undoStack()->endMacro();
    }

    for (const QJsonObject &op : pushOps) {
        const QString act = op.value(QStringLiteral("action")).toString();
        if (act == QStringLiteral("push_display")) {
            const QString title = op.value(QStringLiteral("title")).toString(QStringLiteral("Notebook Result"));
            const QString summary = op.value(QStringLiteral("summary")).toString();
            const QString latex = op.value(QStringLiteral("latex")).toString();
            const QString svg = op.value(QStringLiteral("svg")).toString();

            bool updatedExisting = false;
            for (const auto &sc : m_canvas->document().symbolicCards()) {
                if (sc.title == title) {
                    m_canvas->setSymbolicCardLiveOutput(sc.id, summary, latex, svg);
                    updatedExisting = true;
                    break;
                }
            }
            if (!updatedExisting) {
                core::SymbolicCardInstance card;
                card.id = core::SchematicDocument::generateId(QStringLiteral("nbdisp"));
                card.title = title;
                card.analysisType = QStringLiteral("script");
                card.summaryText = summary;
                card.latex = latex;
                card.cachedSvg = svg;
                card.cachedSvgHash = card.computeSourceHash();
                m_canvas->addSymbolicCardAtSuggestedPos(std::move(card));
            }
        } else if (act == QStringLiteral("push_table")) {
            core::ResultTableInstance tbl;
            tbl.id = core::SchematicDocument::generateId(QStringLiteral("nbtbl"));
            tbl.title = op.value(QStringLiteral("title")).toString(QStringLiteral("Notebook Table"));
            for (const QJsonValue &rv : op.value(QStringLiteral("rows")).toArray()) {
                const QJsonObject ro = rv.toObject();
                core::ResultTableRow row;
                row.label = ro.value(QStringLiteral("label")).toString();
                row.expression = ro.value(QStringLiteral("expression")).toString();
                row.unit = ro.value(QStringLiteral("unit")).toString();
                if (!row.expression.trimmed().isEmpty()) {
                    tbl.rows.push_back(std::move(row));
                }
            }
            if (!tbl.rows.isEmpty()) {
                m_canvas->addResultTableAtSuggestedPos(std::move(tbl));
            }
        } else if (act == QStringLiteral("push_plot")) {
            const QString title =
                op.value(QStringLiteral("title")).toString(QStringLiteral("Notebook Plot"));
            const QString svg = op.value(QStringLiteral("svg")).toString();
            const QString summary = op.value(QStringLiteral("summary")).toString(title);

            bool updatedExisting = false;
            for (const auto &sc : m_canvas->document().symbolicCards()) {
                if (sc.title == title) {
                    m_canvas->setSymbolicCardLiveOutput(sc.id, summary, QString(), svg);
                    updatedExisting = true;
                    break;
                }
            }
            if (!updatedExisting) {
                core::SymbolicCardInstance card;
                card.id = core::SchematicDocument::generateId(QStringLiteral("nbplot"));
                card.title = title;
                card.analysisType = QStringLiteral("diagram");
                card.summaryText = summary;
                card.cachedSvg = svg;
                card.cachedSvgHash = card.computeSourceHash();
                m_canvas->addSymbolicCardAtSuggestedPos(std::move(card));
            }
        }
    }

    statusBar()->showMessage(tr("Applied %1 notebook action(s) to schematic.").arg(actions.size()), 3000);
}

void MainWindow::updateTabTitle(schematic::SchematicCanvas *canvas) {
    if (!canvas || !m_canvasTabs) {
        return;
    }
    const int idx = m_canvasTabs->indexOf(canvas);
    if (idx < 0) {
        return;
    }
    const QString path = canvas->document().filePath();
    QString label = path.isEmpty() ? canvas->document().title() : QFileInfo(path).fileName();
    if (canvas->isModified()) {
        label += QStringLiteral(" *");
    }
    m_canvasTabs->setTabText(idx, label);
    m_canvasTabs->setTabToolTip(idx, path.isEmpty() ? canvas->document().title() : path);
}

void MainWindow::updateWindowTitle() {
    if (!m_canvas) {
        setWindowTitle(core::applicationName());
        return;
    }
    const QString path = m_canvas->document().filePath();
    QString name = path.isEmpty() ? m_canvas->document().title() : QFileInfo(path).fileName();
    if (m_canvas->isModified()) {
        name += QStringLiteral(" *");
    }
    setWindowTitle(QStringLiteral("%1 — %2").arg(core::applicationName(), name));
}

void MainWindow::newSchematic() {
    m_liveSyncCheck->setChecked(true);
    createSchematicTab(core::SchematicDocument(tr("Untitled Circuit")), true);
    statusBar()->showMessage(tr("Opened new empty schematic tab."), 3000);
}

void MainWindow::openSchematicFile() {
    const QString filePath = QFileDialog::getOpenFileName(
        this, tr("Open Schematic"), m_fileBrowser->rootDirectory(),
        tr("Qucs-SE Schematic (*.qse.json);;JSON Files (*.json);;All Files (*)"));
    if (!filePath.isEmpty()) {
        openSchematicPath(filePath);
    }
}

void MainWindow::openSchematicPath(const QString &filePath) {
    const QString absPath = QFileInfo(filePath).absoluteFilePath();

    // If already open in a tab, switch to it instead of opening a duplicate
    for (int i = 0; i < m_canvasTabs->count(); ++i) {
        auto *c = qobject_cast<schematic::SchematicCanvas *>(m_canvasTabs->widget(i));
        if (c && !c->document().filePath().isEmpty() &&
            QFileInfo(c->document().filePath()).absoluteFilePath() == absPath) {
            m_canvasTabs->setCurrentIndex(i);
            statusBar()->showMessage(tr("Switched to %1").arg(QFileInfo(absPath).fileName()), 2500);
            return;
        }
    }

    QString err;
    auto doc = core::SchematicSerializer::loadFromFile(absPath, &err);
    if (!doc.has_value()) {
        QMessageBox::warning(this, tr("Open Schematic Failed"), err);
        return;
    }
    m_liveSyncCheck->setChecked(true);
    const QList<QJsonObject> savedPlots = doc->workspacePlots();

    // Reuse current tab only if it is the sole tab and completely empty & unmodified
    schematic::SchematicCanvas *target = nullptr;
    if (m_canvasTabs->count() == 1 && m_canvas && !m_canvas->isModified() &&
        m_canvas->document().filePath().isEmpty() && m_canvas->document().components().isEmpty() &&
        m_canvas->document().wires().isEmpty() && m_canvas->document().labels().isEmpty() &&
        m_canvas->document().codeBlocks().isEmpty()) {
        m_canvas->setDocument(std::move(*doc));
        updateTabTitle(m_canvas);
        target = m_canvas;
    } else {
        target = createSchematicTab(std::move(*doc), true);
    }

    reloadSymbolLibraries();
    if (!savedPlots.isEmpty()) {
        m_plotWorkspace->restoreWorkspaceFigures(savedPlots);
    }
    if (target && !target->document().symbolicCards().isEmpty()) {
        rehydrateSymbolicCardSvgs(target);
    }
    statusBar()->showMessage(tr("Loaded schematic %1").arg(absPath), 3000);
}

QString MainWindow::findExamplesRootDir() const {
    QStringList candidates;
    const QString appDir = QCoreApplication::applicationDirPath();
    if (!appDir.isEmpty()) {
        candidates << QDir(appDir).filePath(QStringLiteral("examples"));
        candidates << QDir(appDir).filePath(QStringLiteral("../share/qucs-se/examples"));
    }
#ifdef QUCSSE_SOURCE_EXAMPLES_DIR
    candidates << QStringLiteral(QUCSSE_SOURCE_EXAMPLES_DIR);
#endif
    candidates << QDir::current().filePath(QStringLiteral("examples"));

    for (const QString &cand : candidates) {
        if (QFileInfo(cand).isDir()) {
            return QFileInfo(cand).absoluteFilePath();
        }
    }
    return {};
}

void MainWindow::populateExamplesMenu(QMenu *menu) {
    if (!menu) {
        return;
    }
    menu->clear();
    const QString rootPath = findExamplesRootDir();
    if (rootPath.isEmpty()) {
        auto *emptyAct = menu->addAction(tr("(No examples directory found)"));
        emptyAct->setEnabled(false);
        return;
    }

    auto readTitle = [](const QString &filePath) -> QString {
        QFile f(filePath);
        if (f.open(QIODevice::ReadOnly)) {
            const QJsonDocument jd = QJsonDocument::fromJson(f.readAll());
            const QString t = jd.object().value(QStringLiteral("title")).toString().trimmed();
            if (!t.isEmpty()) {
                return t;
            }
        }
        return QFileInfo(filePath).completeBaseName();
    };

    auto addFolderEntries = [this, &readTitle](QMenu *targetMenu, const QString &dirPath) -> int {
        const QDir dir(dirPath);
        if (!dir.exists()) {
            return 0;
        }
        const QFileInfoList files =
            dir.entryInfoList({QStringLiteral("*.qse.json")}, QDir::Files, QDir::Name);
        for (const QFileInfo &fi : files) {
            const QString path = fi.absoluteFilePath();
            targetMenu->addAction(AppTheme::icon(QStringLiteral("application-x-designer"),
                                                 QStringLiteral("document-open")),
                                  readTitle(path), this,
                                  [this, path]() { openExampleSchematic(path); });
        }
        return static_cast<int>(files.size());
    };

    int totalAdded = 0;
    const QString esDir = QDir(rootPath).filePath(QStringLiteral("tutorials/es"));
    if (QFileInfo(esDir).isDir()) {
        auto *esMenu = menu->addMenu(tr("Español (Tutoriales)"));
        totalAdded += addFolderEntries(esMenu, esDir);
    }

    const QString enDir = QDir(rootPath).filePath(QStringLiteral("tutorials/en"));
    if (QFileInfo(enDir).isDir()) {
        auto *enMenu = menu->addMenu(tr("English (Tutorials)"));
        totalAdded += addFolderEntries(enMenu, enDir);
    }

    const QString nbDir = QDir(rootPath).filePath(QStringLiteral("notebooks"));
    if (QFileInfo(nbDir).isDir()) {
        const QFileInfoList nbs =
            QDir(nbDir).entryInfoList({QStringLiteral("*.ipynb")}, QDir::Files, QDir::Name);
        if (!nbs.isEmpty()) {
            auto *nbMenu = menu->addMenu(AppTheme::icon(QStringLiteral("code-context")),
                                         tr("Jupyter Notebooks (.ipynb)"));
            for (const QFileInfo &fi : nbs) {
                const QString path = fi.absoluteFilePath();
                nbMenu->addAction(AppTheme::icon(QStringLiteral("code-context")),
                                  fi.completeBaseName(), this,
                                  [this, path]() { openNotebookPath(path, false); });
                ++totalAdded;
            }
        }
    }

    const QDir rootDir(rootPath);
    const QFileInfoList rootFiles =
        rootDir.entryInfoList({QStringLiteral("*.qse.json")}, QDir::Files, QDir::Name);
    if (!rootFiles.isEmpty()) {
        if (totalAdded > 0) {
            menu->addSeparator();
        }
        totalAdded += addFolderEntries(menu, rootPath);
    }

    if (totalAdded == 0) {
        auto *emptyAct = menu->addAction(tr("(No example schematics found)"));
        emptyAct->setEnabled(false);
    }
}

void MainWindow::openExampleSchematic(const QString &filePath) {
    QString err;
    auto doc = core::SchematicSerializer::loadFromFile(filePath, &err);
    if (!doc.has_value()) {
        QMessageBox::warning(this, tr("Open Tutorial Failed"), err);
        return;
    }

    // Open as an editable untitled copy so Ctrl+S prompts Save As into the user's folder
    // instead of trying to write inside a read-only AppImage or installation folder.
    doc->setFilePath(QString());
    const QString title = doc->title();
    const QList<QJsonObject> savedPlots = doc->workspacePlots();
    m_liveSyncCheck->setChecked(true);

    schematic::SchematicCanvas *target = nullptr;
    if (m_canvasTabs->count() == 1 && m_canvas && !m_canvas->isModified() &&
        m_canvas->document().filePath().isEmpty() && m_canvas->document().components().isEmpty() &&
        m_canvas->document().wires().isEmpty() && m_canvas->document().labels().isEmpty() &&
        m_canvas->document().codeBlocks().isEmpty()) {
        m_canvas->setDocument(std::move(*doc));
        updateTabTitle(m_canvas);
        target = m_canvas;
    } else {
        target = createSchematicTab(std::move(*doc), true);
    }

    if (!savedPlots.isEmpty()) {
        m_plotWorkspace->restoreWorkspaceFigures(savedPlots);
    }
    if (target && !target->document().symbolicCards().isEmpty()) {
        rehydrateSymbolicCardSvgs(target);
    }
    statusBar()->showMessage(
        tr("Opened '%1' — press F5 to simulate, or Ctrl+S to save your own copy.").arg(title),
        4500);
}

bool MainWindow::saveSchematicCanvas(schematic::SchematicCanvas *canvas, bool forceSaveAs) {
    if (!canvas) {
        return false;
    }
    QString path = canvas->document().filePath();
    if (forceSaveAs || path.isEmpty()) {
        const QString baseName =
            path.isEmpty() ? QStringLiteral("circuit.qse.json") : QFileInfo(path).fileName();
        const QString startDir =
            path.isEmpty() ? m_fileBrowser->rootDirectory() : QFileInfo(path).absolutePath();
        QString filePath = QFileDialog::getSaveFileName(
            this, tr("Save Schematic As"), QDir(startDir).filePath(baseName),
            tr("Qucs-SE Schematic (*.qse.json);;All Files (*)"));
        if (filePath.isEmpty()) {
            return false;
        }
        if (!filePath.endsWith(QStringLiteral(".qse.json"), Qt::CaseInsensitive)) {
            filePath += QStringLiteral(".qse.json");
        }
        path = filePath;
    }

    if (canvas == m_canvas) {
        canvas->mutableDocument().setWorkspacePlots(m_plotWorkspace->exportWorkspaceFigures());
    }
    QString err;
    if (!core::SchematicSerializer::saveToFile(canvas->document(), path, &err)) {
        QMessageBox::warning(this, tr("Save Schematic Failed"), err);
        return false;
    }
    canvas->mutableDocument().setFilePath(path);
    canvas->markClean();
    updateTabTitle(canvas);
    if (canvas == m_canvas) {
        updateWindowTitle();
    }
    statusBar()->showMessage(tr("Saved schematic to %1").arg(path), 3000);
    return true;
}

void MainWindow::saveSchematicFile() {
    if (auto *nb = qobject_cast<NotebookWidget *>(m_canvasTabs->currentWidget())) {
        QString err;
        if (!nb->saveToFile(nb->filePath(), &err) && !err.isEmpty()) {
            QMessageBox::warning(this, tr("Save Notebook Failed"), err);
        }
        return;
    }
    saveSchematicCanvas(m_canvas, false);
}

void MainWindow::saveSchematicFileAs() {
    if (auto *nb = qobject_cast<NotebookWidget *>(m_canvasTabs->currentWidget())) {
        nb->saveAsInteractive();
        return;
    }
    saveSchematicCanvas(m_canvas, true);
}

void MainWindow::closeCurrentSchematicTab() {
    if (m_canvasTabs && m_canvasTabs->currentIndex() >= 0) {
        closeSchematicTab(m_canvasTabs->currentIndex());
    }
}

void MainWindow::closeSchematicTab(int index) {
    if (!m_canvasTabs || index < 0 || index >= m_canvasTabs->count()) {
        return;
    }
    if (auto *nb = qobject_cast<NotebookWidget *>(m_canvasTabs->widget(index))) {
        if (nb->isModified()) {
            m_canvasTabs->setCurrentIndex(index);
            const auto btn = QMessageBox::warning(
                this, tr("Unsaved Changes"),
                tr("Notebook '%1' has unsaved changes.\nDo you want to save them before closing?")
                    .arg(nb->displayTitle()),
                QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
            if (btn == QMessageBox::Cancel) {
                return;
            }
            if (btn == QMessageBox::Save) {
                QString err;
                if (!nb->saveToFile(nb->filePath(), &err)) {
                    if (!err.isEmpty()) {
                        QMessageBox::warning(this, tr("Save Notebook Failed"), err);
                    }
                    return;
                }
            }
        }
        m_canvasTabs->removeTab(index);
        nb->deleteLater();
        if (m_canvasTabs->count() == 0) {
            createSchematicTab(core::SchematicDocument(tr("Untitled Circuit")), true);
        }
        return;
    }
    auto *canvas = qobject_cast<schematic::SchematicCanvas *>(m_canvasTabs->widget(index));
    if (!canvas) {
        return;
    }

    if (canvas->isModified()) {
        m_canvasTabs->setCurrentIndex(index);
        const QString name = canvas->document().filePath().isEmpty()
                                 ? canvas->document().title()
                                 : QFileInfo(canvas->document().filePath()).fileName();
        const auto btn = QMessageBox::warning(
            this, tr("Unsaved Changes"),
            tr("Schematic '%1' has unsaved changes.\nDo you want to save them before closing?")
                .arg(name),
            QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
        if (btn == QMessageBox::Cancel) {
            return;
        }
        if (btn == QMessageBox::Save && !saveSchematicCanvas(canvas, false)) {
            return;
        }
    }

    m_undoGroup->removeStack(canvas->undoStack());
    m_canvasTabs->removeTab(index);
    canvas->deleteLater();

    if (m_canvasTabs->count() == 0) {
        createSchematicTab(core::SchematicDocument(tr("Untitled Circuit")), true);
    }
}

void MainWindow::loadStarterRcFilter() {
    m_liveSyncCheck->setChecked(true);

    QStringList candidatePaths;
    candidatePaths << QDir::current().filePath(QStringLiteral("examples/circuit.qse.json"));
    const QString appDir = QCoreApplication::applicationDirPath();
    if (!appDir.isEmpty()) {
        candidatePaths << QDir(appDir).filePath(QStringLiteral("examples/circuit.qse.json"));
        candidatePaths << QDir(appDir).filePath(
            QStringLiteral("../share/qucs-se/examples/circuit.qse.json"));
    }
#ifdef QUCSSE_SOURCE_EXAMPLES_DIR
    candidatePaths << QDir(QStringLiteral(QUCSSE_SOURCE_EXAMPLES_DIR))
                          .filePath(QStringLiteral("circuit.qse.json"));
#endif

    core::SchematicDocument starterDoc = core::SchematicDocument::createStarterRcFilter();
    for (const QString &path : candidatePaths) {
        if (QFileInfo::exists(path)) {
            auto loaded = core::SchematicSerializer::loadFromFile(path);
            if (loaded.has_value()) {
                loaded->setFilePath(QString());
                starterDoc = std::move(*loaded);
                break;
            }
        }
    }

    if (m_canvasTabs->count() == 0) {
        createSchematicTab(std::move(starterDoc), true);
    } else if (m_canvas && !m_canvas->isModified() && m_canvas->document().filePath().isEmpty()) {
        m_canvas->setDocument(std::move(starterDoc));
        updateTabTitle(m_canvas);
    } else {
        createSchematicTab(std::move(starterDoc), true);
    }
}

void MainWindow::openProjectFolder() {
    const QString dir = QFileDialog::getExistingDirectory(
        this, tr("Open Project Folder"), m_fileBrowser->rootDirectory());
    if (!dir.isEmpty()) {
        m_fileBrowser->setRootDirectory(dir);
        reloadSymbolLibraries();
        statusBar()->showMessage(tr("Project folder: %1").arg(dir), 3000);
    }
}

void MainWindow::openEditorFile() {
    const QString filePath = QFileDialog::getOpenFileName(
        this, tr("Open File in Editor"), m_fileBrowser->rootDirectory(),
        tr("SPICE & Text Files (*.cir *.sp *.spice *.net *.tex *.py *.json *.txt);;All Files (*)"));
    if (!filePath.isEmpty() && m_textEditor->openFile(filePath)) {
        m_liveSyncCheck->setChecked(false);
        m_editorDock->showPanel();
    }
}

void MainWindow::saveEditorFile() {
    if (m_textEditor->currentFilePath().isEmpty()) {
        saveEditorFileAs();
        return;
    }
    if (m_textEditor->save()) {
        statusBar()->showMessage(tr("Saved %1").arg(m_textEditor->currentFilePath()), 3000);
    } else {
        QMessageBox::warning(this, tr("Save Failed"),
                             tr("Could not save file: %1").arg(m_textEditor->currentFilePath()));
    }
}

void MainWindow::saveEditorFileAs() {
    const QString filePath = QFileDialog::getSaveFileName(
        this, tr("Save Editor File As"),
        QDir(m_fileBrowser->rootDirectory()).filePath(QStringLiteral("circuit.cir")),
        tr("SPICE Netlist (*.cir *.sp *.spice);;All Files (*)"));
    if (filePath.isEmpty()) {
        return;
    }
    if (m_textEditor->saveAs(filePath)) {
        statusBar()->showMessage(tr("Saved %1").arg(filePath), 3000);
    } else {
        QMessageBox::warning(this, tr("Save Failed"),
                             tr("Could not save file: %1").arg(filePath));
    }
}

void MainWindow::revealProjectInFileManager() {
    m_fileBrowser->revealInSystemFileManager(m_fileBrowser->rootDirectory());
}

QString MainWindow::activeSimulationEngine() const {
    if (m_canvas) {
        return m_canvas->document().simulationEngine();
    }
    return QStringLiteral("ngspice");
}

void MainWindow::onSimulationEngineSelected(const QString &engineId) {
    const QString key =
        engineId.trimmed().isEmpty() ? QStringLiteral("ngspice") : engineId.trimmed().toLower();
    if (m_canvas && m_canvas->document().simulationEngine() != key) {
        m_canvas->mutableDocument().setSimulationEngine(key);
    }
    applyActiveEngineUi(key);
    const auto spec = simulation::SimulationEngineRegistry::findEngine(key);
    statusBar()->showMessage(tr("Simulation engine switched to %1.").arg(spec.displayName), 3000);
}

void MainWindow::applyActiveEngineUi(const QString &engineId) {
    const auto spec = simulation::SimulationEngineRegistry::findEngine(engineId);
    if (m_engineCombo) {
        const int idx = m_engineCombo->findData(spec.id);
        if (idx >= 0 && m_engineCombo->currentIndex() != idx) {
            m_engineCombo->blockSignals(true);
            m_engineCombo->setCurrentIndex(idx);
            m_engineCombo->blockSignals(false);
        }
    }
    if (m_paletteWidget) {
        m_paletteWidget->setActiveEngine(spec.id);
    }
    if (m_outputPanel) {
        m_outputPanel->setActiveEngine(spec.id, spec.displayName);
    }
    if (m_runSimAction) {
        m_runSimAction->setText(tr("&Run %1").arg(spec.displayName));
    }
    if (m_exportLatexAction) {
        const bool isLcapy = (spec.id == QStringLiteral("lcapy"));
        m_exportLatexAction->setEnabled(isLcapy);
        m_exportLatexAction->setToolTip(
            isLcapy ? tr("Export the active schematic to LaTeX / CircuiTikZ with SVG preview")
                    : tr("LaTeX / CircuiTikZ export is currently enabled when using Lcapy (Symbolic)"));
    }
    updateEngineStatusBadge();
    syncNetlistToEditor(true);
}

void MainWindow::updateEngineStatusBadge() {
    if (!m_engineStatusLabel) {
        return;
    }
    const QString engId = activeSimulationEngine();
    const auto spec = simulation::SimulationEngineRegistry::findEngine(engId);
    if (spec.kind == simulation::EngineKind::PythonSymbolic) {
        const auto info = m_pythonBridge ? m_pythonBridge->environmentInfo()
                                         : integrations::PythonEnvironmentInfo{};
        if (info.available && info.hasPackage(QStringLiteral("lcapy"))) {
            m_engineStatusLabel->setText(
                tr("Lcapy %1").arg(info.packages.value(QStringLiteral("lcapy"))));
        } else if (info.available) {
            m_engineStatusLabel->setText(tr("Lcapy: missing (Python %1)").arg(info.pythonVersion));
        } else {
            m_engineStatusLabel->setText(tr("Lcapy: checking..."));
        }
        return;
    }

    const simulation::SimulatorInfo cli = m_ngspiceRunner->detectEngine(spec.id);
    const QString txt = cli.available
                            ? (cli.version.isEmpty() ? cli.displayName : cli.version)
                            : tr("%1: not found").arg(spec.displayName);
    m_engineStatusLabel->setText(txt);
}

void MainWindow::openCircuitikzExportDialog() {
    if (!m_canvas || activeSimulationEngine() != QStringLiteral("lcapy")) {
        return;
    }
    CircuitikzExportDialog dialog(m_pythonBridge, m_canvas->document(), activeSymbolSearchPaths(),
                                  m_showScrollBars, this);
    connect(&dialog, &CircuitikzExportDialog::openTextInEditorRequested, this,
            [this](const QString &text, const QString &mode) {
                m_liveSyncCheck->setChecked(false);
                m_textEditor->setText(text);
                m_textEditor->setHighlightingMode(mode);
                m_editorDock->showPanel();
                statusBar()->showMessage(
                    tr("Opened CircuiTikZ LaTeX in editor (Live Sync paused)."), 3500);
            });
    dialog.exec();
}

void MainWindow::syncNetlistToEditor(bool force) {
    if (!m_canvas || (!force && (!m_liveSyncCheck || !m_liveSyncCheck->isChecked()))) {
        return;
    }

    const QString engId = activeSimulationEngine();
    if (engId == QStringLiteral("lcapy")) {
        if (!m_pythonBridge) {
            return;
        }
        QJsonObject params;
        params.insert(QStringLiteral("schematic"),
                      core::SchematicSerializer::toJsonObject(m_canvas->document()));
        QJsonArray symPaths;
        for (const QString &p : activeSymbolSearchPaths()) {
            symPaths.append(p);
        }
        params.insert(QStringLiteral("symbol_paths"), symPaths);
        m_pendingLcapySyncId =
            m_pythonBridge->sendRequest(QStringLiteral("export_lcapy_script"), params);
        return;
    }

    const core::NetlistResult net = core::NetlistGenerator::generate(
        m_canvas->document(), m_symbolLibrary, core::NetlistGenerator::dialectForEngine(engId));
    QString text = net.netlist;
    if (!net.warnings.isEmpty()) {
        QString header;
        for (const QString &w : net.warnings) {
            header += QStringLiteral("* WARNING: %1\n").arg(w);
        }
        text = header + QLatin1Char('\n') + text;
    }
    m_textEditor->setText(text);
    m_textEditor->setHighlightingMode(QStringLiteral("SPICE"));
}

void MainWindow::runActiveSimulation() {
    const QString engId = activeSimulationEngine();
    if (engId == QStringLiteral("lcapy")) {
        if (m_liveSyncCheck->isChecked()) {
            m_runLcapyAfterSync = true;
            syncNetlistToEditor(true);
        } else {
            executeLcapyScriptFromEditor();
        }
        return;
    }

    if (m_liveSyncCheck->isChecked()) {
        syncNetlistToEditor(true);
    }
    const QString netlistText = m_textEditor->text();
    if (netlistText.trimmed().isEmpty()) {
        QMessageBox::information(this, tr("Empty Netlist"),
                                 tr("The netlist editor is empty."));
        return;
    }

    QString workDir;
    const QString schPath = m_canvas ? m_canvas->document().filePath() : QString();
    if (!schPath.isEmpty()) {
        workDir = QFileInfo(schPath).absolutePath();
    }

    m_ngspiceRunner->runNetlistForEngine(engId, netlistText, workDir);
}

void MainWindow::executeLcapyScriptFromEditor() {
    if (!m_pythonBridge) {
        return;
    }
    const QString scriptText = m_textEditor->text();
    if (scriptText.trimmed().isEmpty()) {
        QMessageBox::information(this, tr("Empty Lcapy Script"),
                                 tr("The Lcapy script editor is empty."));
        return;
    }

    m_runSimAction->setEnabled(false);
    m_stopSimAction->setEnabled(true);
    m_outputPanel->resetForNewLcapyRun();
    if (m_autoShowSimOutputOnRun) {
        m_outputDock->showPanel();
    }
    statusBar()->showMessage(tr("Running Lcapy symbolic script..."));

    QJsonObject params;
    params.insert(QStringLiteral("script"), scriptText);
    m_pendingLcapyRunCanvas = m_canvas;
    if (m_canvas) {
        params.insert(QStringLiteral("schematic"),
                      core::SchematicSerializer::toJsonObject(m_canvas->document()));
        QJsonArray targets;
        for (const auto &card : m_canvas->document().symbolicCards()) {
            if (!card.isLiveDisplay()) {
                continue;
            }
            QJsonObject tObj;
            tObj.insert(QStringLiteral("id"), card.id);
            if (card.analysisType == QStringLiteral("live_show")) {
                tObj.insert(QStringLiteral("mode"), QStringLiteral("show"));
                tObj.insert(QStringLiteral("target"), card.targetFilter);
            } else if (card.analysisType == QStringLiteral("live_draw")) {
                tObj.insert(QStringLiteral("mode"), QStringLiteral("draw"));
                tObj.insert(QStringLiteral("target"), card.targetFilter);
            } else if (card.analysisType == QStringLiteral("live_vars")) {
                tObj.insert(QStringLiteral("mode"), QStringLiteral("variables"));
                tObj.insert(QStringLiteral("variables"), card.variablesText);
            }
            targets.append(tObj);
        }
        if (!targets.isEmpty()) {
            params.insert(QStringLiteral("display_targets"), targets);
        }
    }
    QJsonArray symPaths;
    for (const QString &p : activeSymbolSearchPaths()) {
        symPaths.append(p);
    }
    params.insert(QStringLiteral("symbol_paths"), symPaths);
    params.insert(QStringLiteral("render_svg"), true);
    params.insert(QStringLiteral("fg_hex"), palette().color(QPalette::Text).name(QColor::HexRgb));
    m_pendingLcapyRunId = m_pythonBridge->sendRequest(QStringLiteral("run_lcapy_script"), params);
}

void MainWindow::stopActiveSimulation() {
    if (activeSimulationEngine() == QStringLiteral("lcapy")) {
        if (m_pythonBridge) {
            m_pythonBridge->restart();
        }
        m_pendingLcapyRunId = 0;
        m_runLcapyAfterSync = false;
        m_runSimAction->setEnabled(true);
        m_stopSimAction->setEnabled(false);
        statusBar()->showMessage(tr("Lcapy execution aborted (Python worker restarted)."), 3500);
        return;
    }
    m_ngspiceRunner->stop();
}

bool MainWindow::isTexCompilerAvailable() const {
    if (m_pythonBridge) {
        const auto env = m_pythonBridge->environmentInfo();
        if (env.available) {
            return env.hasLatex && env.hasDvisvgm;
        }
    }
    auto findTool = [this](const QString &name) -> bool {
        if (!m_latexBinDir.trimmed().isEmpty()) {
            const QDir dir(m_latexBinDir.trimmed());
            for (const QString &cand : {name, name + QStringLiteral(".exe")}) {
                if (QFileInfo::exists(dir.filePath(cand))) {
                    return true;
                }
            }
        }
        return !QStandardPaths::findExecutable(name).isEmpty();
    };
    return (findTool(QStringLiteral("latex")) || findTool(QStringLiteral("pdflatex"))) &&
           findTool(QStringLiteral("dvisvgm"));
}

void MainWindow::renderSymbolicCardSvg(const core::SymbolicCardInstance &card) {
    if (!m_pythonBridge) {
        return;
    }
    if (!isTexCompilerAvailable()) {
        if (m_canvas) {
            m_canvas->setSymbolicCardLiveOutput(
                card.id, card.summaryText, card.latex, card.cachedSvg,
                tr("TeX (latex/dvisvgm) not detected — configure path in Preferences → Simulators."));
        }
        return;
    }
    const QString fgHex = palette().color(QPalette::Text).name(QColor::HexRgb);
    if (card.isTexBlock()) {
        if (card.texCode.trimmed().isEmpty()) {
            return;
        }
        QJsonObject params;
        params.insert(QStringLiteral("tex"), card.texCode);
        params.insert(QStringLiteral("mode"), QStringLiteral("auto"));
        params.insert(QStringLiteral("fg_hex"), fgHex);
        if (card.texAdvancedMode && !card.texPreamble.trimmed().isEmpty()) {
            params.insert(QStringLiteral("preamble"), card.texPreamble);
        }
        const quint64 reqId = m_pythonBridge->sendRequest(QStringLiteral("render_svg"), params);
        m_pendingCardSvgIds.insert(reqId, card.id);
        return;
    }
    if (card.latex.trimmed().isEmpty()) {
        return;
    }
    QJsonObject params;
    params.insert(QStringLiteral("tex"), card.latex);
    const bool isDiagram = (card.analysisType == QStringLiteral("diagram") ||
                            card.analysisType == QStringLiteral("live_draw"));
    params.insert(QStringLiteral("is_math"), !isDiagram);
    params.insert(QStringLiteral("fg_hex"), fgHex);
    const quint64 reqId = m_pythonBridge->sendRequest(QStringLiteral("render_svg"), params);
    m_pendingCardSvgIds.insert(reqId, card.id);
}

void MainWindow::rehydrateSymbolicCardSvgs(schematic::SchematicCanvas *canvas) {
    if (!m_pythonBridge || !canvas) {
        return;
    }
    // Precompiled SVGs embedded in .qse.json display offline without ever recompiling.
    // Only rehydrate cards that have NO cached SVG (e.g. older files) when TeX is available.
    if (!isTexCompilerAvailable()) {
        return;
    }
    for (const auto &card : canvas->document().symbolicCards()) {
        if (!card.cachedSvg.trimmed().isEmpty()) {
            continue;
        }
        if (card.isTexBlock() ? !card.texCode.trimmed().isEmpty()
                              : !card.latex.trimmed().isEmpty()) {
            renderSymbolicCardSvg(card);
        }
    }
}

void MainWindow::onPythonBridgeResponse(quint64 requestId,
                                        const QJsonObject &result,
                                        const QString &error) {
    if (requestId == m_pendingLcapySyncId && requestId != 0) {
        m_pendingLcapySyncId = 0;
        const bool runNext = m_runLcapyAfterSync;
        m_runLcapyAfterSync = false;

        if (!error.isEmpty()) {
            m_textEditor->setText(tr("# Error generating Lcapy script:\n# %1\n").arg(error));
            m_textEditor->setHighlightingMode(QStringLiteral("Python"));
            return;
        }
        if (activeSimulationEngine() == QStringLiteral("lcapy")) {
            m_textEditor->setText(result.value(QStringLiteral("script")).toString());
            m_textEditor->setHighlightingMode(QStringLiteral("Python"));
            if (runNext) {
                executeLcapyScriptFromEditor();
            }
        }
        return;
    }

    if (requestId == m_pendingLcapyRunId && requestId != 0) {
        m_pendingLcapyRunId = 0;
        m_runSimAction->setEnabled(true);
        m_stopSimAction->setEnabled(false);
        auto *targetCanvas = m_pendingLcapyRunCanvas ? m_pendingLcapyRunCanvas.data() : m_canvas;
        m_pendingLcapyRunCanvas.clear();

        const QString title =
            targetCanvas ? targetCanvas->document().title() : QStringLiteral("Lcapy Result");
        m_outputPanel->showLcapyResult(result, error, title);

        if (targetCanvas) {
            const QJsonArray updates = result.value(QStringLiteral("display_updates")).toArray();
            for (const QJsonValue &uv : updates) {
                const QJsonObject uo = uv.toObject();
                const QString cardId = uo.value(QStringLiteral("id")).toString();
                if (cardId.isEmpty()) {
                    continue;
                }
                targetCanvas->setSymbolicCardLiveOutput(
                    cardId, uo.value(QStringLiteral("summary_text")).toString(),
                    uo.value(QStringLiteral("latex")).toString(),
                    uo.value(QStringLiteral("svg")).toString(),
                    uo.value(QStringLiteral("error")).toString());
            }
        }

        const bool ok = error.isEmpty() && result.value(QStringLiteral("ok")).toBool(false);
        statusBar()->showMessage(ok ? tr("Lcapy symbolic evaluation finished.")
                                    : tr("Lcapy evaluation failed."),
                                 4000);
        return;
    }

    if (m_pendingCardSvgIds.contains(requestId)) {
        const QString cardId = m_pendingCardSvgIds.take(requestId);
        const bool ok = error.isEmpty() && result.value(QStringLiteral("ok")).toBool(false);
        const QString svg = ok ? result.value(QStringLiteral("svg")).toString() : QString();
        const QString errMsg =
            !error.isEmpty() ? error : result.value(QStringLiteral("error")).toString();
        for (auto *c : allCanvases()) {
            if (const auto *card = c->document().findSymbolicCard(cardId)) {
                if (ok && !svg.isEmpty()) {
                    c->setSymbolicCardCachedSvg(cardId, svg);
                } else {
                    c->setSymbolicCardLiveOutput(cardId, card->summaryText, card->latex, QString(),
                                                 errMsg);
                }
                break;
            }
        }
    }
}

void MainWindow::checkSimulators() {
    QStringList lines;
    for (const auto &spec : simulation::SimulationEngineRegistry::allEngines()) {
        if (spec.kind == simulation::EngineKind::PythonSymbolic) {
            const auto info = m_pythonBridge ? m_pythonBridge->environmentInfo()
                                             : integrations::PythonEnvironmentInfo{};
            lines << QStringLiteral("• %1: %2").arg(spec.displayName, info.summaryString());
        } else {
            const auto cli = m_ngspiceRunner->detectEngine(spec.id);
            lines << QStringLiteral("• %1: %2")
                         .arg(spec.displayName,
                              cli.available ? cli.executablePath : tr("Not found in PATH"));
        }
    }
    QMessageBox::information(this, tr("Simulation Engines Status"), lines.join(QLatin1Char('\n')));
}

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
    const QString resolvedFont = AppTheme::resolveFontFamily(updated.fontFamily);
    const int clampedFontSize = std::clamp(updated.fontSize, 7, 24);
    const bool themeChanged = (m_uiTheme != normTheme);
    const bool fontChanged = (m_fontFamily != resolvedFont || m_fontSize != clampedFontSize);

    m_uiTheme = normTheme;
    m_fontFamily = resolvedFont;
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
    if (applyDockVisibility) {
        applyStartupDocks();
    }
    applyStatusBarVisibility();
    updateEngineStatusBadge();

    if (langChanged) {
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
            errors.isEmpty()
                ? tr("Loaded %1 symbols.").arg(m_symbolLibrary.count())
                : tr("Loaded %1 symbols (%2 warnings).").arg(m_symbolLibrary.count()).arg(errors.size()),
            3000);
    }
}

void MainWindow::openComponentPropertiesDialog(const QString &compId) {
    if (!m_canvas) {
        return;
    }
    const auto *comp = m_canvas->document().findComponent(compId);
    if (!comp) {
        return;
    }
    const auto *sym = m_symbolLibrary.find(comp->symbolId);
    ComponentPropertiesDialog dialog(*comp, sym, m_showScrollBars, this);
    if (dialog.exec() == QDialog::Accepted) {
        m_canvas->updateComponentInstance(dialog.resultInstance());
    }
}

void MainWindow::openCodeBlockPropertiesDialog(const QString &codeBlockId) {
    if (!m_canvas) {
        return;
    }
    const auto *cb = m_canvas->document().findCodeBlock(codeBlockId);
    if (!cb) {
        return;
    }
    CodeBlockPropertiesDialog dialog(*cb, m_textEditor->viModeEnabled(), this);
    if (dialog.exec() == QDialog::Accepted) {
        m_canvas->updateCodeBlockInstance(dialog.resultInstance());
    }
}

void MainWindow::openResultTablePropertiesDialog(const QString &tableId) {
    if (!m_canvas) {
        return;
    }
    const auto *rt = m_canvas->document().findResultTable(tableId);
    if (!rt) {
        return;
    }
    ResultTablePropertiesDialog dialog(*rt, this);
    if (dialog.exec() == QDialog::Accepted) {
        m_canvas->updateResultTableInstance(dialog.resultInstance());
    }
}

void MainWindow::openSymbolicCardPropertiesDialog(const QString &cardId) {
    if (!m_canvas) {
        return;
    }
    const auto *card = m_canvas->document().findSymbolicCard(cardId);
    if (!card) {
        return;
    }
    if (card->isTexBlock()) {
        TexBlockDialog dialog(*card, m_textEditor->viModeEnabled(), this);
        if (dialog.exec() == QDialog::Accepted) {
            const auto updated = dialog.resultInstance();
            m_canvas->updateSymbolicCardInstance(updated);
            if (!updated.texCode.trimmed().isEmpty()) {
                const auto *cur = m_canvas->document().findSymbolicCard(updated.id);
                if (!cur || !cur->hasFreshCachedSvg()) {
                    renderSymbolicCardSvg(updated);
                }
            }
        }
        return;
    }

    DisplayCardPropertiesDialog dialog(*card, this);
    if (dialog.exec() == QDialog::Accepted) {
        const auto updated = dialog.resultInstance();
        m_canvas->updateSymbolicCardInstance(updated);
        if (updated.isLiveDisplay() && activeSimulationEngine() == QStringLiteral("lcapy")) {
            statusBar()->showMessage(
                tr("Display block updated. Press F5 to refresh live Lcapy output."), 3500);
        }
    }
}

void MainWindow::createTexBlockAt(const QPointF &scenePos) {
    if (!m_canvas) {
        return;
    }
    core::SymbolicCardInstance draft;
    draft.id = core::SchematicDocument::generateId(QStringLiteral("tex"));
    draft.analysisType = QStringLiteral("tex_block");
    draft.title = tr("TeX");
    draft.texCode = QStringLiteral("Z(j\\omega) = R + \\frac{1}{j\\omega C}");
    draft.showFrame = true;
    draft.position = scenePos;

    TexBlockDialog dialog(draft, m_textEditor->viModeEnabled(), this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const auto created = dialog.resultInstance();
    if (created.texCode.trimmed().isEmpty()) {
        return;
    }
    m_canvas->addSymbolicCard(created);
    renderSymbolicCardSvg(created);
    statusBar()->showMessage(tr("Added TeX block."), 3000);
}

void MainWindow::openLabelRenameDialog(const QString &labelId) {
    if (!m_canvas) {
        return;
    }
    const auto *lbl = m_canvas->document().findLabel(labelId);
    if (!lbl) {
        return;
    }
    bool ok = false;
    const QString name = QInputDialog::getText(
        this, tr("Edit Net Label"), tr("Net name (e.g. in, out, vcc, 0):"), QLineEdit::Normal,
        lbl->name, &ok);
    if (ok && !name.trimmed().isEmpty()) {
        m_canvas->updateLabelName(labelId, name.trimmed());
    }
}

void MainWindow::loadPreferences() {
    QSettings settings;
    const int wheelMode = settings.value(
        QStringLiteral("schematic/wheelBehavior"),
        static_cast<int>(schematic::WheelBehavior::PanWithCtrlZoom)).toInt();
    m_wheelBehavior = static_cast<schematic::WheelBehavior>(wheelMode);
    m_showScrollBars = settings.value(QStringLiteral("schematic/showScrollBars"), true).toBool();
    m_uiLanguage =
        settings.value(QStringLiteral("ui/language"), QStringLiteral("system")).toString();
    m_uiTheme = AppTheme::normalizeThemeId(
        settings.value(QStringLiteral("appearance/uiTheme"), AppTheme::defaultThemeId()).toString());
    m_fontFamily = AppTheme::resolveFontFamily(
        settings.value(QStringLiteral("appearance/fontFamily"), AppTheme::defaultFontFamily())
            .toString());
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
    QSettings settings;
    m_showScrollBars = settings.value(QStringLiteral("schematic/showScrollBars"), true).toBool();
    m_uiLanguage =
        settings.value(QStringLiteral("ui/language"), QStringLiteral("system")).toString();
    m_uiTheme = AppTheme::normalizeThemeId(
        settings.value(QStringLiteral("appearance/uiTheme"), AppTheme::defaultThemeId()).toString());
    m_fontFamily = AppTheme::resolveFontFamily(
        settings.value(QStringLiteral("appearance/fontFamily"), AppTheme::defaultFontFamily())
            .toString());
    m_fontSize = std::clamp(
        settings.value(QStringLiteral("appearance/fontSize"), AppTheme::defaultFontSize()).toInt(),
        7, 24);
    m_gridStep = settings.value(QStringLiteral("schematic/gridStep"), 20).toInt();
    for (auto *c : allCanvases()) {
        c->setScrollBarsVisible(m_showScrollBars);
        c->setGridStep(m_gridStep);
    }
    m_plotWorkspace->setScrollBarsVisible(m_showScrollBars);
    m_paletteWidget->setScrollBarsVisible(m_showScrollBars);
    m_inspectorWidget->setScrollBarsVisible(m_showScrollBars);
    if (m_outputPanel) {
        m_outputPanel->setScrollBarsVisible(m_showScrollBars);
    }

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

void MainWindow::showAboutDialog() {
    const simulation::SimulatorInfo ngspice = m_ngspiceRunner->detectBackend();
    const integrations::PythonEnvironmentInfo pyInfo =
        m_pythonBridge ? m_pythonBridge->environmentInfo() : integrations::PythonEnvironmentInfo{};

    QMessageBox aboutBox(this);
    aboutBox.setWindowTitle(tr("About %1").arg(core::applicationName()));
    aboutBox.setTextFormat(Qt::RichText);
    const QPixmap iconPm = windowIcon().pixmap(96, 96);
    if (!iconPm.isNull()) {
        aboutBox.setIconPixmap(iconPm);
    }
    aboutBox.setText(
        tr("<h3>%1 %2</h3>"
           "<p>Modern, clean-room electronic schematic, SPICE simulation, and symbolic analysis studio.</p>"
           "<p><b>License:</b> MIT</p>"
           "<p><b>Loaded Symbols:</b> %3</p>"
           "<p><b>Active Backends:</b><br>"
           "• Text Editor: %4<br>"
           "• File Browser: %5<br>"
           "• NGSpice: %6<br>"
           "• Python / Lcapy: %7</p>")
            .arg(core::applicationName(), core::applicationVersion())
            .arg(m_symbolLibrary.allSymbols().size())
            .arg(m_textEditor->backendName(), m_fileBrowser->backendName(),
                 ngspice.available ? ngspice.executablePath : tr("Not detected"),
                 pyInfo.summaryString()));
    aboutBox.exec();
}

void MainWindow::refreshInspector() {
    if (!m_canvas || m_inspectorWidget->isSelfUpdating()) {
        return;
    }

    const QString scId = m_canvas->selectedSymbolicCardId();
    if (!scId.isEmpty()) {
        if (const auto *sc = m_canvas->document().findSymbolicCard(scId)) {
            m_inspectorWidget->showSymbolicCard(*sc);
            return;
        }
    }

    const QString rtId = m_canvas->selectedResultTableId();
    if (!rtId.isEmpty()) {
        if (const auto *rt = m_canvas->document().findResultTable(rtId)) {
            m_inspectorWidget->showResultTable(*rt);
            return;
        }
    }

    const QString cbId = m_canvas->selectedCodeBlockId();
    if (!cbId.isEmpty()) {
        if (const auto *cb = m_canvas->document().findCodeBlock(cbId)) {
            m_inspectorWidget->showCodeBlock(*cb);
            return;
        }
    }

    const QString compId = m_canvas->selectedComponentId();
    if (!compId.isEmpty()) {
        if (const auto *comp = m_canvas->document().findComponent(compId)) {
            const auto *sym = m_symbolLibrary.find(comp->symbolId);
            m_inspectorWidget->showComponent(*comp, sym);
            return;
        }
    }

    const QString lblId = m_canvas->selectedLabelId();
    if (!lblId.isEmpty()) {
        if (const auto *lbl = m_canvas->document().findLabel(lblId)) {
            m_inspectorWidget->showLabel(*lbl);
            return;
        }
    }

    m_inspectorWidget->showDocument(m_canvas->document().title(),
                                    static_cast<int>(m_canvas->document().codeBlocks().size()));
}

} // namespace qucsse::app
