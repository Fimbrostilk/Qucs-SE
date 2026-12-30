#include "main_window.h"

#include "app_theme.h"
#include "code_block_properties_dialog.h"
#include "component_palette_widget.h"
#include "component_properties_dialog.h"
#include "display_card_properties_dialog.h"
#include "notebook_widget.h"
#include "output_panel_widget.h"
#include "property_inspector_widget.h"
#include "save_modified_dialog.h"
#include "scroll_fade_overlay.h"
#include "tex_block_dialog.h"
#include "tool_dock_widget.h"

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
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QStatusBar>
#include <QTabWidget>
#include <QTimer>
#include <QToolBar>
#include <QUndoGroup>
#include <QVBoxLayout>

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

    // Palette signals (always target active schematic tab)
    connect(m_paletteWidget, &ComponentPaletteWidget::symbolChosen, this,
            [this](const QString &symId) {
                if (m_canvas) {
                    m_canvas->startPlaceComponent(symId);
                }
            });
    connect(m_paletteWidget, &ComponentPaletteWidget::selectModeRequested, this, [this]() {
        if (m_canvas) {
            m_canvas->setSelectMode();
        }
    });
    connect(m_paletteWidget, &ComponentPaletteWidget::wireModeRequested, this, [this]() {
        if (m_canvas) {
            m_canvas->startDrawWire();
        }
    });
    connect(m_paletteWidget, &ComponentPaletteWidget::labelModeRequested, this, [this]() {
        if (m_canvas) {
            m_canvas->startPlaceLabel();
        }
    });
    connect(m_paletteWidget, &ComponentPaletteWidget::codeBlockModeRequested, this, [this]() {
        if (!m_canvas) {
            return;
        }
        if (activeSimulationEngine() == QStringLiteral("lcapy")) {
            m_canvas->startPlaceLcapyBlock(
                QStringLiteral("Lcapy Script"),
                QStringLiteral("# cct (numeric) & cct_sym (symbolic)\n# show('label', expr)\n"));
        } else {
            m_canvas->startPlaceCodeBlock();
        }
    });
    connect(m_paletteWidget, &ComponentPaletteWidget::liveDisplayRequested, this,
            [this](const QString &mode, const QString &title) {
                if (m_canvas) {
                    m_canvas->startPlaceLiveDisplay(mode, title);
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
                if (m_canvas) {
                    m_canvas->updateComponentInstance(updated, mergeable);
                }
            });
    connect(m_inspectorWidget, &PropertyInspectorWidget::codeBlockEdited, this,
            [this](const core::CodeBlockInstance &updated, bool mergeable) {
                if (m_canvas) {
                    m_canvas->updateCodeBlockInstance(updated, mergeable);
                }
            });
    connect(m_inspectorWidget, &PropertyInspectorWidget::symbolicCardEdited, this,
            [this](const core::SymbolicCardInstance &updated, bool mergeable) {
                if (!m_canvas) {
                    return;
                }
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
                if (m_canvas) {
                    m_canvas->updateLabelName(labelId, name, mergeable);
                }
            });
    connect(m_inspectorWidget, &PropertyInspectorWidget::documentTitleEdited, this,
            [this](const QString &title, bool mergeable) {
                if (m_canvas) {
                    m_canvas->updateDocumentTitle(title, mergeable);
                }
            });
    connect(m_inspectorWidget, &PropertyInspectorWidget::addCodeBlockRequested, this,
            [this](const QString &title, const QString &initialCode,
                   core::CodeBlockPlacement placement) {
                if (!m_canvas) {
                    return;
                }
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
                if (result.success) {
                    if (!result.dataset.isEmpty()) {
                        m_lastRawFilePath = result.rawFilePath;
                        m_plotWorkspace->setDataset(result.dataset);
                    }
                    if (m_canvas) {
                        m_canvas->setSimulationOutput(result.dataset, result.logOutput);
                    }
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
        if (auto *c = qobject_cast<schematic::SchematicCanvas *>(m_canvasTabs->widget(i))) {
            if (c->isModified()) {
                unsaved.push_back({i, c->document().title(), c->document().filePath(),
                                   UnsavedItemKind::Schematic});
            }
        } else if (auto *nb = qobject_cast<NotebookWidget *>(m_canvasTabs->widget(i))) {
            if (nb->isModified()) {
                unsaved.push_back(
                    {i, nb->displayTitle(), nb->filePath(), UnsavedItemKind::NotebookTab});
            }
        }
    }
    if (m_dockNotebook && m_dockNotebook->isModified()) {
        unsaved.push_back({-1, tr("Docked Notebook — %1").arg(m_dockNotebook->displayTitle()),
                           m_dockNotebook->filePath(), UnsavedItemKind::DockNotebook});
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
            for (const auto &item : dialog.selectedItems()) {
                if (item.kind == UnsavedItemKind::Schematic) {
                    auto *c =
                        qobject_cast<schematic::SchematicCanvas *>(m_canvasTabs->widget(item.tabIndex));
                    if (!c) {
                        continue;
                    }
                    m_canvasTabs->setCurrentIndex(item.tabIndex);
                    if (!saveSchematicCanvas(c, false)) {
                        event->ignore();
                        return;
                    }
                } else if (item.kind == UnsavedItemKind::NotebookTab) {
                    auto *nb = qobject_cast<NotebookWidget *>(m_canvasTabs->widget(item.tabIndex));
                    if (!nb) {
                        continue;
                    }
                    m_canvasTabs->setCurrentIndex(item.tabIndex);
                    if (!saveNotebookWidget(nb)) {
                        event->ignore();
                        return;
                    }
                } else if (item.kind == UnsavedItemKind::DockNotebook && m_dockNotebook) {
                    m_notebookDock->showPanel();
                    if (!saveNotebookWidget(m_dockNotebook)) {
                        event->ignore();
                        return;
                    }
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
    AppTheme::applyIconsToSubtree(m_textEditor->widget());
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

    // Bottom: Unified Dynamic Output + Plot Workspace + Docked Notebook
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
                                           tr("&Save"), this, &MainWindow::saveSchematicFile);
    saveSchAct->setShortcut(QKeySequence::Save);

    auto *saveSchAsAct = fileMenu->addAction(AppTheme::icon(QStringLiteral("document-save-as")),
                                             tr("Save &As..."), this,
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
                                                if (m_canvas) {
                                                    m_canvas->startMoveTextMode();
                                                }
                                            });

    auto *rotateAct = editMenu->addAction(AppTheme::icon(QStringLiteral("object-rotate-right")),
                                          tr("&Rotate (R)"), this, [this]() {
                                              if (m_canvas) {
                                                  m_canvas->rotateSelected();
                                              }
                                          });
    auto *mirrorAct = editMenu->addAction(AppTheme::icon(QStringLiteral("object-flip-horizontal")),
                                          tr("&Mirror X (M)"), this, [this]() {
                                              if (m_canvas) {
                                                  m_canvas->mirrorSelected();
                                              }
                                          });
    auto *deleteAct = editMenu->addAction(AppTheme::icon(QStringLiteral("edit-delete")),
                                          tr("&Delete (Del)"), this, [this]() {
                                              if (m_canvas) {
                                                  m_canvas->deleteSelected();
                                              }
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
                                             if (m_canvas) {
                                                 m_canvas->setSelectMode();
                                             }
                                         });
    auto *wireAct = schMenu->addAction(AppTheme::icon(QStringLiteral("draw-line")),
                                       tr("Draw &Wire (W)"), this, [this]() {
                                           if (m_canvas) {
                                               m_canvas->startDrawWire();
                                           }
                                       });
    auto *labelAct = schMenu->addAction(AppTheme::icon(QStringLiteral("tag")),
                                        tr("Place Net &Label (L)"), this, [this]() {
                                            if (m_canvas) {
                                                m_canvas->startPlaceLabel();
                                            }
                                        });
    schMenu->addAction(AppTheme::icon(QStringLiteral("draw-connector")),
                       tr("Place &Ground (G)"), this, [this]() {
                           if (m_canvas) {
                               m_canvas->startPlaceComponent(QStringLiteral("circuitikz:ground"));
                           }
                       });
    auto *codeBlockAct = schMenu->addAction(
        AppTheme::icon(QStringLiteral("code-context")), tr("Place Simulator &Code Block"), this,
        [this]() {
            if (!m_canvas) {
                return;
            }
            if (activeSimulationEngine() == QStringLiteral("lcapy")) {
                m_canvas->startPlaceLcapyBlock(
                    QStringLiteral("Lcapy Script"),
                    QStringLiteral("# cct (numeric) & cct_sym (symbolic)\n# show('label', expr)\n"));
            } else {
                m_canvas->startPlaceCodeBlock();
            }
        });
    schMenu->addAction(AppTheme::icon(QStringLiteral("view-preview")),
                       tr("Place &Results Display Block"), this, [this]() {
                           if (!m_canvas) {
                               return;
                           }
                           const bool isLcapy =
                               (activeSimulationEngine() == QStringLiteral("lcapy"));
                           m_canvas->startPlaceLiveDisplay(
                               isLcapy ? QStringLiteral("live_show") : QStringLiteral("live_raw"),
                               tr("Results Display"));
                       });
    auto *probeAct = schMenu->addAction(AppTheme::icon(QStringLiteral("crosshairs")),
                                        tr("&Probe Net / Current (P)"), this, [this]() {
                                            if (m_canvas) {
                                                m_canvas->startProbeMode();
                                            }
                                        });
    schMenu->addSeparator();
    schMenu->addAction(tr("Load Starter RLC Filter"), this,
                       &MainWindow::loadStarterRcFilter);

    // View menu
    auto *viewMenu = menuBar()->addMenu(tr("&View"));
    auto *zoomInAct = viewMenu->addAction(AppTheme::icon(QStringLiteral("zoom-in")),
                                          tr("Zoom &In"), this, [this]() {
                                              if (m_canvas) {
                                                  m_canvas->zoomIn();
                                              }
                                          });
    zoomInAct->setShortcuts({
        QKeySequence::ZoomIn,
        QKeySequence(Qt::CTRL | Qt::Key_Equal),
        QKeySequence(Qt::CTRL | Qt::Key_Plus),
    });

    auto *zoomOutAct = viewMenu->addAction(AppTheme::icon(QStringLiteral("zoom-out")),
                                           tr("Zoom &Out"), this, [this]() {
                                               if (m_canvas) {
                                                   m_canvas->zoomOut();
                                               }
                                           });
    zoomOutAct->setShortcuts({
        QKeySequence::ZoomOut,
        QKeySequence(Qt::CTRL | Qt::Key_Minus),
    });

    auto *resetViewAct = viewMenu->addAction(AppTheme::icon(QStringLiteral("zoom-original")),
                                             tr("&Reset View"), this, [this]() {
                                                 if (m_canvas) {
                                                     m_canvas->resetView();
                                                 }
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
        engineMenu->addAction(eng.displayName, this,
                              [this, id = eng.id]() { onSimulationEngineSelected(id); });
    }

    simMenu->addSeparator();
    simMenu->addAction(AppTheme::icon(QStringLiteral("view-refresh")),
                       tr("Re&generate Netlist / Script"), this,
                       [this]() { syncNetlistToEditor(true); });
    simMenu->addAction(AppTheme::icon(QStringLiteral("system-run")), tr("Check &Simulators"), this,
                       &MainWindow::checkSimulators);

    // Tools menu (Symbol authoring, LaTeX export & libraries)
    auto *toolsMenu = menuBar()->addMenu(tr("&Tools"));
    toolsMenu->addAction(AppTheme::icon(QStringLiteral("draw-freehand")), tr("&Symbol Editor..."),
                         this, [this]() { openSymbolEditor(QString()); });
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
        AppTheme::icon(QStringLiteral("document-export")), tr("Export LaTeX / &CircuiTikZ..."),
        this, &MainWindow::openCircuitikzExportDialog);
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
    m_mainToolbar->setIconSize(QSize(24, 20));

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
    m_tbToolsActions = {selectAct, wireAct,   labelAct,  codeBlockAct, probeAct,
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

bool MainWindow::canReuseSoleEmptyTab() const {
    return m_canvasTabs && m_canvasTabs->count() == 1 && m_canvas &&
           m_canvasTabs->widget(0) == m_canvas && !m_canvas->isModified() &&
           m_canvas->document().filePath().isEmpty() &&
           m_canvas->document().components().isEmpty() && m_canvas->document().wires().isEmpty() &&
           m_canvas->document().labels().isEmpty() && m_canvas->document().codeBlocks().isEmpty();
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
            statusBar()->showMessage(tr("Added v(%1) to active plot.").arg(netName), 2500);
        } else {
            statusBar()->showMessage(
                tr("Open a plot tab in Plot Workspace (+ Plot) after F5 to probe v(%1).")
                    .arg(netName),
                3500);
        }
    });
    connect(canvas, &schematic::SchematicCanvas::componentCurrentProbed, this,
            [this](const QString &designator) {
                if (m_plotWorkspace->probeCurrent(designator)) {
                    statusBar()->showMessage(tr("Added i(%1) to active plot.").arg(designator),
                                             2500);
                } else {
                    statusBar()->showMessage(
                        tr("Open a plot tab in Plot Workspace (+ Plot) with current vector i(%1).")
                            .arg(designator),
                        3500);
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
        nb->setLinkedCircuitTitle(m_canvas ? m_canvas->document().title() : QString());
        updateWindowTitle();
    }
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
    if (m_canvasTabs) {
        if (auto *nb = qobject_cast<NotebookWidget *>(m_canvasTabs->currentWidget())) {
            QString name = nb->displayTitle();
            if (nb->isModified()) {
                name += QStringLiteral(" *");
            }
            setWindowTitle(QStringLiteral("%1 — %2").arg(core::applicationName(), name));
            return;
        }
    }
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

    schematic::SchematicCanvas *target = nullptr;
    if (canReuseSoleEmptyTab()) {
        m_canvas->setDocument(std::move(*doc));
        updateTabTitle(m_canvas);
        updateWindowTitle();
        applyActiveEngineUi(m_canvas->document().simulationEngine());
        for (auto *nb : allNotebooks()) {
            nb->setLinkedCircuitTitle(m_canvas->document().title());
        }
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
                                  [this, path]() { openExampleNotebook(path); });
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
    if (canReuseSoleEmptyTab()) {
        m_canvas->setDocument(std::move(*doc));
        updateTabTitle(m_canvas);
        updateWindowTitle();
        applyActiveEngineUi(m_canvas->document().simulationEngine());
        for (auto *nb : allNotebooks()) {
            nb->setLinkedCircuitTitle(m_canvas->document().title());
        }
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
    const QString prevPath = canvas->document().filePath();
    QString path = prevPath;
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

    // Keep the document title (used in the auto-generated SPICE netlist header) in sync with
    // the filename on Save As, first save, or when saving over a file that still carries a
    // default starter title ("Untitled" / "RC Low-Pass Filter").
    const QString prevTitle = canvas->document().title();
    const bool pathChanged = (path != prevPath);
    const bool hasDefaultTitle =
        prevTitle.trimmed().isEmpty() ||
        prevTitle.compare(QStringLiteral("Untitled"), Qt::CaseInsensitive) == 0 ||
        prevTitle.compare(QStringLiteral("RC Low-Pass Filter"), Qt::CaseInsensitive) == 0 ||
        prevTitle.compare(QStringLiteral("RLC Band-Pass Filter"), Qt::CaseInsensitive) == 0;
    const bool shouldSyncTitle = forceSaveAs || pathChanged || hasDefaultTitle;
    bool titleChanged = false;
    if (shouldSyncTitle) {
        QString newTitle = QFileInfo(path).fileName();
        if (newTitle.endsWith(QStringLiteral(".qse.json"), Qt::CaseInsensitive)) {
            newTitle.chop(9);
        } else {
            newTitle = QFileInfo(path).completeBaseName();
        }
        newTitle = newTitle.trimmed();
        if (!newTitle.isEmpty() && newTitle != prevTitle) {
            canvas->mutableDocument().setTitle(newTitle);
            titleChanged = true;
        }
    }

    if (canvas == m_canvas) {
        canvas->mutableDocument().setWorkspacePlots(m_plotWorkspace->exportWorkspaceFigures());
    }
    QString err;
    if (!core::SchematicSerializer::saveToFile(canvas->document(), path, &err)) {
        if (titleChanged) {
            canvas->mutableDocument().setTitle(prevTitle);
        }
        QMessageBox::warning(this, tr("Save Schematic Failed"), err);
        return false;
    }
    canvas->mutableDocument().setFilePath(path);
    canvas->markClean();
    updateTabTitle(canvas);
    if (canvas == m_canvas) {
        updateWindowTitle();
        if (titleChanged || pathChanged) {
            syncNetlistToEditor();
            refreshInspector();
            for (auto *nb : allNotebooks()) {
                nb->setLinkedCircuitTitle(m_canvas->document().title());
            }
        }
    }
    statusBar()->showMessage(tr("Saved schematic to %1").arg(path), 3000);
    return true;
}

void MainWindow::saveSchematicFile() {
    if (auto *nb = qobject_cast<NotebookWidget *>(m_canvasTabs->currentWidget())) {
        saveNotebookWidget(nb);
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
            if (btn == QMessageBox::Save && !saveNotebookWidget(nb)) {
                return;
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

    const bool wasActive = (canvas == m_canvas);
    m_undoGroup->removeStack(canvas->undoStack());
    m_canvasTabs->removeTab(index);
    if (wasActive) {
        m_canvas.clear();
    }
    canvas->deleteLater();

    if (m_canvasTabs->count() == 0) {
        createSchematicTab(core::SchematicDocument(tr("Untitled Circuit")), true);
        return;
    }

    // If the newly active tab is a Notebook tab, ensure m_canvas points to a valid remaining
    // schematic (or nullptr if none remain) instead of dangling.
    if (!m_canvas) {
        const auto remaining = allCanvases();
        if (!remaining.isEmpty()) {
            m_canvas = remaining.first();
            m_undoGroup->setActiveStack(m_canvas->undoStack());
        } else {
            m_undoGroup->setActiveStack(nullptr);
        }
        const QString linkedTitle = m_canvas ? m_canvas->document().title() : QString();
        for (auto *nb : allNotebooks()) {
            nb->setLinkedCircuitTitle(linkedTitle);
        }
        updateWindowTitle();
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
    bool loadedStarter = false;
    for (const QString &path : candidatePaths) {
        if (QFileInfo::exists(path)) {
            auto loaded = core::SchematicSerializer::loadFromFile(path);
            if (loaded.has_value()) {
                loaded->setFilePath(QString());
                starterDoc = std::move(*loaded);
                loadedStarter = true;
                break;
            }
        }
    }
    if (!loadedStarter) {
        QFile resFile(QStringLiteral(":/examples/circuit.qse.json"));
        if (resFile.open(QIODevice::ReadOnly)) {
            auto loaded = core::SchematicSerializer::fromJsonBytes(resFile.readAll());
            if (loaded.has_value()) {
                loaded->setFilePath(QString());
                starterDoc = std::move(*loaded);
            }
        }
    }

    if (m_canvasTabs->count() == 0) {
        createSchematicTab(std::move(starterDoc), true);
    } else if (canReuseSoleEmptyTab()) {
        m_canvas->setDocument(std::move(starterDoc));
        updateTabTitle(m_canvas);
        updateWindowTitle();
        applyActiveEngineUi(m_canvas->document().simulationEngine());
        for (auto *nb : allNotebooks()) {
            nb->setLinkedCircuitTitle(m_canvas->document().title());
        }
    } else {
        createSchematicTab(std::move(starterDoc), true);
    }

    if (m_canvas && m_canvas->scene()) {
        const QRectF bounds = m_canvas->scene()->itemsBoundingRect();
        if (!bounds.isEmpty()) {
            m_canvas->centerOn(bounds.center());
        }
    }
}

void MainWindow::openProjectFolder() {
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Open Project Folder"),
                                                          m_fileBrowser->rootDirectory());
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

    DisplayCardPropertiesDialog dialog(*card, activeSimulationEngine(), this);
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
