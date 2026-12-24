#include "main_window.h"

#include "code_block_properties_dialog.h"
#include "component_palette_widget.h"
#include "component_properties_dialog.h"
#include "lcapy_panel_widget.h"
#include "preferences_dialog.h"
#include "property_inspector_widget.h"
#include "result_table_properties_dialog.h"
#include "scroll_fade_overlay.h"
#include "simulation_panel_widget.h"
#include "subckt_wizard_dialog.h"
#include "symbol_editor_dialog.h"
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

#include <QAction>
#include <QCheckBox>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QIcon>
#include <QInputDialog>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QStatusBar>
#include <QTimer>
#include <QToolBar>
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
        QList<schematic::HighlightedCodeLine> out;
        if (!m_service) {
            return out;
        }
        const auto lines = m_service->highlight(code, QStringLiteral("SPICE"), fallbackPalette);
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
      m_pythonBridge(new integrations::PythonBridge(this)) {
    resize(1440, 880);
    setDockNestingEnabled(true);

    m_symbolLibrary.loadDefaultSearchPaths();

    m_syntaxService = integrations::createSyntaxHighlightService(this);
    m_canvasSyntaxProvider = std::make_unique<IntegrationsSyntaxAdapter>(m_syntaxService);

    m_canvas = new schematic::SchematicCanvas(this);
    m_canvas->setSymbolLibrary(&m_symbolLibrary);
    m_canvas->setCodeSyntaxProvider(m_canvasSyntaxProvider.get());
    setCentralWidget(m_canvas);

    connect(m_syntaxService, &integrations::ISyntaxHighlightService::themeChanged, this,
            [this]() { m_canvas->refreshCodeBlockThemes(); });

    setupDocks();
    setupMenusAndToolbars();
    setupStatusBar();

    // Canvas signals
    connect(m_canvas, &schematic::SchematicCanvas::cursorPositionChanged, this,
            [this](const QPointF &pos) {
                m_coordsLabel->setText(
                    tr("X: %1  Y: %2").arg(pos.x(), 0, 'f', 0).arg(pos.y(), 0, 'f', 0));
            });

    connect(m_canvas, &schematic::SchematicCanvas::zoomChanged, this, [this](double factor) {
        m_zoomLabel->setText(tr("%1%").arg(qRound(factor * 100.0)));
    });

    connect(m_canvas, &schematic::SchematicCanvas::editorModeChanged, this,
            [this](schematic::EditorMode, const QString &hint) { m_modeLabel->setText(hint); });

    connect(m_canvas, &schematic::SchematicCanvas::documentChanged, this, [this]() {
        m_plotWorkspace->setEquationBlocks(m_canvas->document().codeBlocks());
        refreshInspector();
        syncNetlistToEditor(false);
        syncLcapyContext();
        updateWindowTitle();
    });

    connect(m_canvas, &schematic::SchematicCanvas::selectionChanged, this,
            &MainWindow::refreshInspector);
    connect(m_canvas, &schematic::SchematicCanvas::componentDoubleClicked, this,
            &MainWindow::openComponentPropertiesDialog);
    connect(m_canvas, &schematic::SchematicCanvas::codeBlockDoubleClicked, this,
            &MainWindow::openCodeBlockPropertiesDialog);
    connect(m_canvas, &schematic::SchematicCanvas::resultTableDoubleClicked, this,
            &MainWindow::openResultTablePropertiesDialog);
    connect(m_canvas, &schematic::SchematicCanvas::symbolicCardDoubleClicked, this,
            [this](const QString &cardId) {
                if (const auto *sc = m_canvas->document().findSymbolicCard(cardId)) {
                    syncLcapyContext();
                    m_lcapyDock->showPanel();
                    m_lcapyPanel->loadSymbolicCardForEdit(*sc);
                }
            });
    connect(m_canvas, &schematic::SchematicCanvas::labelDoubleClicked, this,
            &MainWindow::openLabelRenameDialog);
    connect(m_canvas, &schematic::SchematicCanvas::embeddedPlotDoubleClicked, this,
            [this](const QString &plotId) {
                if (const auto *ep = m_canvas->document().findEmbeddedPlot(plotId)) {
                    m_plotWorkspace->openOrFocusFigure(ep->figureJson);
                    m_plotDock->showPanel();
                }
            });
    connect(m_canvas, &schematic::SchematicCanvas::netProbed, this, [this](const QString &netName) {
        if (m_plotWorkspace->probeNet(netName)) {
            m_plotDock->showPanel();
            statusBar()->showMessage(tr("Probed v(%1)").arg(netName), 2500);
        } else {
            statusBar()->showMessage(
                tr("Run NGSpice (F5) first to probe v(%1)").arg(netName), 3500);
        }
    });
    connect(m_canvas, &schematic::SchematicCanvas::componentCurrentProbed, this,
            [this](const QString &designator) {
                if (m_plotWorkspace->probeCurrent(designator)) {
                    m_plotDock->showPanel();
                    statusBar()->showMessage(tr("Probed i(%1)").arg(designator), 2500);
                } else {
                    statusBar()->showMessage(
                        tr("No current vector i(%1) in active simulation").arg(designator), 3000);
                }
            });
    connect(m_plotWorkspace, &plotting::PlotWorkspace::embedFigureRequested, this,
            [this](const QJsonObject &figureJson) {
                m_canvas->addEmbeddedPlot(figureJson);
                statusBar()->showMessage(tr("Embedded plot placed on schematic."), 3000);
            });
    connect(m_plotWorkspace, &plotting::PlotWorkspace::embedResultTableRequested, this,
            [this](const core::ResultTableInstance &table) {
                m_canvas->addResultTableAtSuggestedPos(table);
                statusBar()->showMessage(tr("Embedded results table placed on schematic."), 3000);
            });

    // Palette signals
    connect(m_paletteWidget, &ComponentPaletteWidget::symbolChosen, m_canvas,
            &schematic::SchematicCanvas::startPlaceComponent);
    connect(m_paletteWidget, &ComponentPaletteWidget::selectModeRequested, m_canvas,
            &schematic::SchematicCanvas::setSelectMode);
    connect(m_paletteWidget, &ComponentPaletteWidget::wireModeRequested, m_canvas,
            &schematic::SchematicCanvas::startDrawWire);
    connect(m_paletteWidget, &ComponentPaletteWidget::labelModeRequested, m_canvas,
            &schematic::SchematicCanvas::startPlaceLabel);
    connect(m_paletteWidget, &ComponentPaletteWidget::codeBlockModeRequested, m_canvas,
            [this]() { m_canvas->startPlaceCodeBlock(); });
    connect(m_paletteWidget, &ComponentPaletteWidget::equationsBlockModeRequested, m_canvas,
            &schematic::SchematicCanvas::startPlaceEquationsBlock);
    connect(m_paletteWidget, &ComponentPaletteWidget::resultTableModeRequested, m_canvas,
            &schematic::SchematicCanvas::startPlaceResultTable);
    connect(m_paletteWidget, &ComponentPaletteWidget::symbolEditorRequested, this,
            &MainWindow::openSymbolEditor);
    connect(m_paletteWidget, &ComponentPaletteWidget::subcktWizardRequested, this,
            &MainWindow::openSubcktWizard);
    connect(m_paletteWidget, &ComponentPaletteWidget::reloadLibrariesRequested, this,
            &MainWindow::reloadSymbolLibraries);

    // Unified Properties dock signals (live updates with merged undo)
    connect(m_inspectorWidget, &PropertyInspectorWidget::componentInstanceEdited, m_canvas,
            &schematic::SchematicCanvas::updateComponentInstance);
    connect(m_inspectorWidget, &PropertyInspectorWidget::codeBlockEdited, m_canvas,
            &schematic::SchematicCanvas::updateCodeBlockInstance);
    connect(m_inspectorWidget, &PropertyInspectorWidget::resultTableEdited, m_canvas,
            &schematic::SchematicCanvas::updateResultTableInstance);
    connect(m_inspectorWidget, &PropertyInspectorWidget::labelEdited, m_canvas,
            &schematic::SchematicCanvas::updateLabelName);
    connect(m_inspectorWidget, &PropertyInspectorWidget::documentTitleEdited, m_canvas,
            &schematic::SchematicCanvas::updateDocumentTitle);
    connect(m_inspectorWidget, &PropertyInspectorWidget::addCodeBlockRequested, this,
            [this](const QString &title, const QString &initialCode,
                   core::CodeBlockPlacement placement) {
                core::CodeBlockInstance block;
                block.id = core::SchematicDocument::generateId(QStringLiteral("code"));
                block.title = title;
                block.code = initialCode;
                block.placement = placement;
                m_canvas->addCodeBlockAtSuggestedPos(std::move(block));
            });

    connect(m_textEditor, &integrations::ITextEditorHost::editorConfigChanged, this,
            [this]() { m_canvas->refreshCodeBlockThemes(); });

    // File browser signals (open .qse.json on canvas, other files in Kate)
    connect(m_fileBrowser, &integrations::IFileBrowserHost::fileActivated, this,
            [this](const QString &filePath) {
                if (filePath.endsWith(QStringLiteral(".qse.json"), Qt::CaseInsensitive)) {
                    openSchematicPath(filePath);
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

    // NGSpice runner signals
    connect(m_ngspiceRunner, &simulation::NgspiceRunner::started, this, [this]() {
        m_runSimAction->setEnabled(false);
        m_stopSimAction->setEnabled(true);
        m_simulationPanel->resetForNewRun();
        if (m_autoShowSimOutputOnRun) {
            m_simDock->showPanel();
        }
        statusBar()->showMessage(tr("Running NGSpice simulation..."));
    });

    connect(m_ngspiceRunner, &simulation::NgspiceRunner::outputReceived, m_simulationPanel,
            &SimulationPanelWidget::appendLog);

    connect(m_ngspiceRunner, &simulation::NgspiceRunner::finished, this,
            [this](const simulation::SimulationRunResult &result) {
                m_runSimAction->setEnabled(true);
                m_stopSimAction->setEnabled(false);
                m_simulationPanel->showResult(result);
                if (result.success && !result.dataset.isEmpty()) {
                    m_plotWorkspace->setDataset(result.dataset);
                    m_canvas->setSimulationDataset(result.dataset);
                    m_plotDock->showPanel();
                }
                statusBar()->showMessage(
                    result.success ? tr("NGSpice simulation finished.")
                                   : tr("NGSpice failed: %1").arg(result.errorMessage),
                    5000);
            });

    loadPreferences();
    reloadSymbolLibraries();
    loadStarterRcFilter();
    applyStartupDocks();
    applyStatusBarVisibility();
    m_canvas->setSelectMode();
    m_pythonBridge->setPythonExecutable(m_pythonExecutable);
    syncLcapyContext();
}

void MainWindow::closeEvent(QCloseEvent *event) {
    if (m_pythonBridge) {
        m_pythonBridge->stop();
    }
    for (ToolDockWidget *dock : {m_filesDock, m_paletteDock, m_editorDock, m_inspectorDock,
                                 m_simDock, m_plotDock, m_lcapyDock}) {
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
    m_filesDock->setPanelWidget(m_fileBrowser->widget());
    addDockWidget(Qt::LeftDockWidgetArea, m_filesDock);

    m_paletteDock = new ToolDockWidget(tr("Components (CircuiTikZ)"), this);
    m_paletteDock->setObjectName(QStringLiteral("ComponentPaletteDock"));
    m_paletteWidget = new ComponentPaletteWidget(m_paletteDock);
    m_paletteWidget->setSymbolLibrary(&m_symbolLibrary);
    m_paletteDock->setPanelWidget(m_paletteWidget);
    addDockWidget(Qt::LeftDockWidgetArea, m_paletteDock);
    tabifyDockWidget(m_filesDock, m_paletteDock);
    m_paletteDock->raise();

    // Right top: Embedded Kate / Text Editor with Live Sync header
    m_editorDock = new ToolDockWidget(tr("SPICE Netlist & Editor"), this);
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
        tr("When checked, schematic edits regenerate the netlist automatically.\n"
           "Uncheck to hand-edit custom SPICE directly before running NGSpice."));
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

    // Bottom: Simulation Log & Parsed Vectors + Plot Workspace
    m_simDock = new ToolDockWidget(tr("Simulation Output (NGSpice)"), this);
    m_simDock->setObjectName(QStringLiteral("SimulationOutputDock"));
    m_simulationPanel = new SimulationPanelWidget(m_simDock);
    m_simDock->setPanelWidget(m_simulationPanel);
    addDockWidget(Qt::BottomDockWidgetArea, m_simDock);

    m_plotDock = new ToolDockWidget(tr("Plot Workspace"), this);
    m_plotDock->setObjectName(QStringLiteral("PlotWorkspaceDock"));
    m_plotWorkspace = new plotting::PlotWorkspace(m_plotDock);
    for (QScrollArea *sa : m_plotWorkspace->findChildren<QScrollArea *>()) {
        ScrollFadeOverlay::attach(sa);
    }
    m_plotDock->setPanelWidget(m_plotWorkspace);
    addDockWidget(Qt::BottomDockWidgetArea, m_plotDock);
    tabifyDockWidget(m_simDock, m_plotDock);

    m_lcapyDock = new ToolDockWidget(tr("Lcapy & Symbolic"), this);
    m_lcapyDock->setObjectName(QStringLiteral("LcapySymbolicDock"));
    m_lcapyPanel = new LcapyPanelWidget(m_pythonBridge, m_lcapyDock);
    m_lcapyDock->setPanelWidget(m_lcapyPanel);
    addDockWidget(Qt::BottomDockWidgetArea, m_lcapyDock);
    tabifyDockWidget(m_plotDock, m_lcapyDock);
    m_simDock->raise();

    connect(m_lcapyPanel, &LcapyPanelWidget::openTextInEditorRequested, this,
            [this](const QString &text, const QString &mode) {
                m_liveSyncCheck->setChecked(false);
                m_textEditor->setText(text);
                if (!mode.isEmpty()) {
                    m_textEditor->setHighlightingMode(mode);
                }
                m_editorDock->showPanel();
                statusBar()->showMessage(
                    tr("Loaded generated %1 code into editor (Live Netlist Sync paused).").arg(mode),
                    4000);
            });
    connect(m_lcapyPanel, &LcapyPanelWidget::embedSymbolicCardRequested, this,
            [this](const core::SymbolicCardInstance &card) {
                m_canvas->addSymbolicCardAtSuggestedPos(card);
                statusBar()->showMessage(tr("Embedded Lcapy symbolic result on schematic."), 3500);
            });
    connect(m_lcapyPanel, &LcapyPanelWidget::updateSymbolicCardRequested, this,
            [this](const core::SymbolicCardInstance &card) {
                m_canvas->updateSymbolicCardInstance(card);
                statusBar()->showMessage(tr("Updated Lcapy symbolic card on schematic."), 3500);
            });
    connect(m_lcapyPanel, &LcapyPanelWidget::symbolicCardSvgRendered, this,
            [this](const QString &cardId, const QString &svg) {
                m_canvas->setSymbolicCardCachedSvg(cardId, svg);
            });
    connect(m_lcapyPanel, &LcapyPanelWidget::configurePythonRequested, this,
            &MainWindow::openPreferences);
    connect(m_lcapyPanel, &LcapyPanelWidget::statusMessageRequested, this,
            [this](const QString &msg) { statusBar()->showMessage(msg, 3500); });
    connect(m_lcapyDock, &QDockWidget::visibilityChanged, this, [this](bool visible) {
        if (visible && m_lcapyPanel) {
            m_lcapyPanel->refreshExports();
        }
    });

    // Ensure status bar stays visible and properly laid out whenever bottom docks toggle/close
    for (ToolDockWidget *dock : {m_simDock, m_plotDock, m_lcapyDock}) {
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
    resizeDocks({m_simDock, m_plotDock, m_lcapyDock}, {240, 240, 240}, Qt::Vertical);
}

void MainWindow::setupMenusAndToolbars() {
    auto *fileMenu = menuBar()->addMenu(tr("&File"));

    auto *newSchAct = fileMenu->addAction(QIcon::fromTheme(QStringLiteral("document-new")),
                                          tr("&New Schematic"), this, &MainWindow::newSchematic);
    newSchAct->setShortcut(QKeySequence::New);

    auto *openSchAct = fileMenu->addAction(QIcon::fromTheme(QStringLiteral("document-open")),
                                           tr("&Open Schematic (.qse.json)..."), this,
                                           &MainWindow::openSchematicFile);
    openSchAct->setShortcut(QKeySequence::Open);

    auto *saveSchAct = fileMenu->addAction(QIcon::fromTheme(QStringLiteral("document-save")),
                                           tr("&Save Schematic"), this,
                                           &MainWindow::saveSchematicFile);
    saveSchAct->setShortcut(QKeySequence::Save);

    auto *saveSchAsAct = fileMenu->addAction(QIcon::fromTheme(QStringLiteral("document-save-as")),
                                             tr("Save Schematic &As..."), this,
                                             &MainWindow::saveSchematicFileAs);
    saveSchAsAct->setShortcut(QKeySequence::SaveAs);

    fileMenu->addSeparator();
    auto *openFolderAct = fileMenu->addAction(
        QIcon::fromTheme(QStringLiteral("folder-open")), tr("Open Project &Folder..."), this,
        &MainWindow::openProjectFolder);
    openFolderAct->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_O));

    fileMenu->addAction(QIcon::fromTheme(QStringLiteral("document-edit")),
                        tr("Open Text File in &Editor..."), this, &MainWindow::openEditorFile);
    fileMenu->addAction(QIcon::fromTheme(QStringLiteral("document-save")),
                        tr("Save Editor Netlist/File"), this, &MainWindow::saveEditorFile);
    fileMenu->addAction(QIcon::fromTheme(QStringLiteral("document-save-as")),
                        tr("Save Editor Netlist/File As..."), this, &MainWindow::saveEditorFileAs);

    fileMenu->addSeparator();
    fileMenu->addAction(QIcon::fromTheme(QStringLiteral("system-file-manager")),
                        tr("Reveal Project in File Manager"), this,
                        &MainWindow::revealProjectInFileManager);

    fileMenu->addSeparator();
    auto *quitAct = fileMenu->addAction(QIcon::fromTheme(QStringLiteral("application-exit")),
                                        tr("&Quit"), this, &QWidget::close);
    quitAct->setShortcut(QKeySequence::Quit);

    // Edit menu
    auto *editMenu = menuBar()->addMenu(tr("&Edit"));
    QAction *undoAct = m_canvas->undoStack()->createUndoAction(this, tr("&Undo"));
    undoAct->setIcon(QIcon::fromTheme(QStringLiteral("edit-undo")));
    undoAct->setShortcut(QKeySequence::Undo);
    editMenu->addAction(undoAct);

    QAction *redoAct = m_canvas->undoStack()->createRedoAction(this, tr("&Redo"));
    redoAct->setIcon(QIcon::fromTheme(QStringLiteral("edit-redo")));
    redoAct->setShortcut(QKeySequence::Redo);
    editMenu->addAction(redoAct);

    editMenu->addSeparator();
    auto *moveTextAct = editMenu->addAction(QIcon::fromTheme(QStringLiteral("transform-move")),
                                            tr("Move Component &Label (K)"), m_canvas,
                                            &schematic::SchematicCanvas::startMoveTextMode);

    auto *rotateAct = editMenu->addAction(QIcon::fromTheme(QStringLiteral("object-rotate-right")),
                                          tr("&Rotate (R)"), m_canvas,
                                          &schematic::SchematicCanvas::rotateSelected);
    auto *mirrorAct = editMenu->addAction(QIcon::fromTheme(QStringLiteral("object-flip-horizontal")),
                                          tr("&Mirror X (M)"), m_canvas,
                                          &schematic::SchematicCanvas::mirrorSelected);
    auto *deleteAct = editMenu->addAction(QIcon::fromTheme(QStringLiteral("edit-delete")),
                                          tr("&Delete (Del)"), m_canvas,
                                          &schematic::SchematicCanvas::deleteSelected);

    editMenu->addSeparator();
    auto *prefsAct = editMenu->addAction(QIcon::fromTheme(QStringLiteral("configure")),
                                         tr("&Preferences..."), this,
                                         &MainWindow::openPreferences);
    prefsAct->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Comma));

    // Schematic menu
    auto *schMenu = menuBar()->addMenu(tr("S&chematic"));
    auto *selectAct = schMenu->addAction(QIcon::fromTheme(QStringLiteral("edit-select")),
                                         tr("&Select / Move (Esc)"), m_canvas,
                                         &schematic::SchematicCanvas::setSelectMode);
    auto *wireAct = schMenu->addAction(QIcon::fromTheme(QStringLiteral("draw-line")),
                                       tr("Draw &Wire (W)"), m_canvas,
                                       &schematic::SchematicCanvas::startDrawWire);
    auto *labelAct = schMenu->addAction(QIcon::fromTheme(QStringLiteral("tag")),
                                        tr("Place Net &Label (L)"), m_canvas,
                                        &schematic::SchematicCanvas::startPlaceLabel);
    auto *codeBlockAct = schMenu->addAction(QIcon::fromTheme(QStringLiteral("code-context")),
                                            tr("Place SPICE &Code Block"), this,
                                            [this]() { m_canvas->startPlaceCodeBlock(); });
    schMenu->addAction(QIcon::fromTheme(QStringLiteral("accessories-calculator")),
                       tr("Place &Equations Block (fx)"), m_canvas,
                       &schematic::SchematicCanvas::startPlaceEquationsBlock);
    schMenu->addAction(QIcon::fromTheme(QStringLiteral("view-form-table")),
                       tr("Place Results &Table (Σ)"), m_canvas,
                       &schematic::SchematicCanvas::startPlaceResultTable);
    auto *probeAct = schMenu->addAction(QIcon::fromTheme(QStringLiteral("crosshairs")),
                                        tr("&Probe Net / Current (P)"), m_canvas,
                                        &schematic::SchematicCanvas::startProbeMode);
    schMenu->addSeparator();
    schMenu->addAction(tr("Load Starter RC Low-Pass Filter"), this,
                       &MainWindow::loadStarterRcFilter);

    // View menu
    auto *viewMenu = menuBar()->addMenu(tr("&View"));
    auto *zoomInAct = viewMenu->addAction(QIcon::fromTheme(QStringLiteral("zoom-in")),
                                          tr("Zoom &In"), m_canvas,
                                          &schematic::SchematicCanvas::zoomIn);
    zoomInAct->setShortcut(QKeySequence::ZoomIn);

    auto *zoomOutAct = viewMenu->addAction(QIcon::fromTheme(QStringLiteral("zoom-out")),
                                           tr("Zoom &Out"), m_canvas,
                                           &schematic::SchematicCanvas::zoomOut);
    zoomOutAct->setShortcut(QKeySequence::ZoomOut);

    auto *resetViewAct = viewMenu->addAction(QIcon::fromTheme(QStringLiteral("zoom-original")),
                                             tr("&Reset View"), m_canvas,
                                             &schematic::SchematicCanvas::resetView);
    resetViewAct->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_0));

    viewMenu->addSeparator();
    viewMenu->addAction(m_paletteDock->toggleViewAction());
    viewMenu->addAction(m_filesDock->toggleViewAction());
    viewMenu->addAction(m_editorDock->toggleViewAction());
    viewMenu->addAction(m_inspectorDock->toggleViewAction());
    viewMenu->addAction(m_simDock->toggleViewAction());
    viewMenu->addAction(m_plotDock->toggleViewAction());
    viewMenu->addAction(m_lcapyDock->toggleViewAction());

    // Simulation menu
    auto *simMenu = menuBar()->addMenu(tr("&Simulation"));
    m_runSimAction = simMenu->addAction(QIcon::fromTheme(QStringLiteral("media-playback-start")),
                                        tr("&Run NGSpice"), this,
                                        &MainWindow::runNgspiceSimulation);
    m_runSimAction->setShortcut(QKeySequence(Qt::Key_F5));

    m_stopSimAction = simMenu->addAction(QIcon::fromTheme(QStringLiteral("media-playback-stop")),
                                         tr("&Stop Simulation"), this,
                                         &MainWindow::stopNgspiceSimulation);
    m_stopSimAction->setShortcut(QKeySequence(Qt::SHIFT | Qt::Key_F5));
    m_stopSimAction->setEnabled(false);

    simMenu->addSeparator();
    simMenu->addAction(QIcon::fromTheme(QStringLiteral("view-refresh")),
                       tr("Re&generate SPICE Netlist"), this,
                       [this]() { syncNetlistToEditor(true); });
    simMenu->addAction(QIcon::fromTheme(QStringLiteral("system-run")),
                       tr("Check &Simulators (NGSpice)"), this, &MainWindow::checkSimulators);

    // Tools menu (Symbol authoring & libraries)
    auto *toolsMenu = menuBar()->addMenu(tr("&Tools"));
    toolsMenu->addAction(QIcon::fromTheme(QStringLiteral("draw-freehand")),
                         tr("&Symbol Editor..."), this,
                         [this]() { openSymbolEditor(QString()); });
    toolsMenu->addAction(QIcon::fromTheme(QStringLiteral("document-import")),
                         tr("Import SPICE &.subckt Symbol Wizard..."), this,
                         &MainWindow::openSubcktWizard);
    toolsMenu->addSeparator();
    toolsMenu->addAction(QIcon::fromTheme(QStringLiteral("accessories-calculator")),
                         tr("&Lcapy && Symbolic Analysis"), this, [this]() {
                             syncLcapyContext();
                             m_lcapyDock->showPanel();
                             m_lcapyPanel->refreshExports();
                         });
    toolsMenu->addAction(QIcon::fromTheme(QStringLiteral("document-export")),
                         tr("Export LaTeX / &CircuiTikZ..."), this, [this]() {
                             syncLcapyContext();
                             m_lcapyDock->showPanel();
                             m_lcapyPanel->showCircuiTikzTab();
                         });
    toolsMenu->addSeparator();
    toolsMenu->addAction(QIcon::fromTheme(QStringLiteral("view-refresh")),
                         tr("&Reload Symbol Libraries"), this,
                         &MainWindow::reloadSymbolLibraries);

    // Help menu
    auto *helpMenu = menuBar()->addMenu(tr("&Help"));
    helpMenu->addAction(QIcon::fromTheme(QStringLiteral("help-about")), tr("&About Qucs-SE"), this,
                        &MainWindow::showAboutDialog);

    // Main Toolbar
    auto *mainToolbar = addToolBar(tr("Main"));
    mainToolbar->setObjectName(QStringLiteral("MainToolBar"));
    mainToolbar->addAction(newSchAct);
    mainToolbar->addAction(openSchAct);
    mainToolbar->addAction(saveSchAct);
    mainToolbar->addSeparator();
    mainToolbar->addAction(undoAct);
    mainToolbar->addAction(redoAct);
    mainToolbar->addSeparator();
    mainToolbar->addAction(selectAct);
    mainToolbar->addAction(wireAct);
    mainToolbar->addAction(labelAct);
    mainToolbar->addAction(codeBlockAct);
    mainToolbar->addAction(probeAct);
    mainToolbar->addAction(moveTextAct);
    mainToolbar->addAction(rotateAct);
    mainToolbar->addAction(mirrorAct);
    mainToolbar->addAction(deleteAct);
    mainToolbar->addSeparator();
    mainToolbar->addAction(zoomInAct);
    mainToolbar->addAction(zoomOutAct);
    mainToolbar->addAction(resetViewAct);
    mainToolbar->addSeparator();
    mainToolbar->addAction(m_runSimAction);
    mainToolbar->addAction(m_stopSimAction);
}

void MainWindow::setupStatusBar() {
    auto *sb = statusBar();
    sb->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    sb->setMinimumHeight(24);

    m_modeLabel = new QLabel(tr("Mode: Select"), sb);
    sb->addWidget(m_modeLabel);

    const simulation::SimulatorInfo ngspice = m_ngspiceRunner->detectBackend();
    const QString ngText = ngspice.available
                               ? (ngspice.version.isEmpty() ? ngspice.displayName : ngspice.version)
                               : tr("NGSpice: not found");
    m_ngspiceVersionLabel = new QLabel(ngText, sb);
    m_coordsLabel = new QLabel(tr("X: 0  Y: 0"), sb);
    m_zoomLabel = new QLabel(tr("100%"), sb);

    m_ngspiceVersionLabel->setContentsMargins(8, 0, 8, 0);
    m_coordsLabel->setContentsMargins(8, 0, 8, 0);
    m_zoomLabel->setContentsMargins(8, 0, 4, 0);

    sb->addPermanentWidget(m_ngspiceVersionLabel);
    sb->addPermanentWidget(m_coordsLabel);
    sb->addPermanentWidget(m_zoomLabel);
}

void MainWindow::updateWindowTitle() {
    const QString path = m_canvas->document().filePath();
    const QString name =
        path.isEmpty() ? m_canvas->document().title() : QFileInfo(path).fileName();
    setWindowTitle(QStringLiteral("%1 — %2").arg(core::applicationName(), name));
}

void MainWindow::newSchematic() {
    m_liveSyncCheck->setChecked(true);
    m_canvas->setDocument(core::SchematicDocument(tr("Untitled Circuit")));
    statusBar()->showMessage(tr("Created new empty schematic."), 3000);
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
    QString err;
    auto doc = core::SchematicSerializer::loadFromFile(filePath, &err);
    if (!doc.has_value()) {
        QMessageBox::warning(this, tr("Open Schematic Failed"), err);
        return;
    }
    m_liveSyncCheck->setChecked(true);
    const QList<QJsonObject> savedPlots = doc->workspacePlots();
    m_canvas->setDocument(std::move(*doc));
    reloadSymbolLibraries();
    if (!savedPlots.isEmpty()) {
        m_plotWorkspace->restoreWorkspaceFigures(savedPlots);
    }
    if (m_lcapyPanel && !m_canvas->document().symbolicCards().isEmpty()) {
        m_lcapyPanel->rehydrateCardSvgs(m_canvas->document().symbolicCards());
    }
    statusBar()->showMessage(tr("Loaded schematic %1").arg(filePath), 3000);
}

void MainWindow::saveSchematicFile() {
    const QString path = m_canvas->document().filePath();
    if (path.isEmpty()) {
        saveSchematicFileAs();
        return;
    }
    m_canvas->mutableDocument().setWorkspacePlots(m_plotWorkspace->exportWorkspaceFigures());
    QString err;
    if (core::SchematicSerializer::saveToFile(m_canvas->document(), path, &err)) {
        statusBar()->showMessage(tr("Saved schematic to %1").arg(path), 3000);
    } else {
        QMessageBox::warning(this, tr("Save Schematic Failed"), err);
    }
}

void MainWindow::saveSchematicFileAs() {
    const QString suggested =
        QDir(m_fileBrowser->rootDirectory()).filePath(QStringLiteral("circuit.qse.json"));
    QString filePath = QFileDialog::getSaveFileName(
        this, tr("Save Schematic As"), suggested,
        tr("Qucs-SE Schematic (*.qse.json);;All Files (*)"));
    if (filePath.isEmpty()) {
        return;
    }
    if (!filePath.endsWith(QStringLiteral(".qse.json"), Qt::CaseInsensitive)) {
        filePath += QStringLiteral(".qse.json");
    }
    m_canvas->mutableDocument().setWorkspacePlots(m_plotWorkspace->exportWorkspaceFigures());
    QString err;
    if (core::SchematicSerializer::saveToFile(m_canvas->document(), filePath, &err)) {
        m_canvas->mutableDocument().setFilePath(filePath);
        updateWindowTitle();
        statusBar()->showMessage(tr("Saved schematic to %1").arg(filePath), 3000);
    } else {
        QMessageBox::warning(this, tr("Save Schematic Failed"), err);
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

    for (const QString &path : candidatePaths) {
        if (QFileInfo::exists(path)) {
            auto loaded = core::SchematicSerializer::loadFromFile(path);
            if (loaded.has_value()) {
                loaded->setFilePath(QString());
                m_canvas->setDocument(std::move(*loaded));
                return;
            }
        }
    }

    m_canvas->setDocument(core::SchematicDocument::createStarterRcFilter());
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

void MainWindow::syncNetlistToEditor(bool force) {
    if (!force && (!m_liveSyncCheck || !m_liveSyncCheck->isChecked())) {
        return;
    }
    const core::NetlistResult net =
        core::NetlistGenerator::generate(m_canvas->document(), m_symbolLibrary);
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

void MainWindow::runNgspiceSimulation() {
    if (m_liveSyncCheck->isChecked()) {
        syncNetlistToEditor(true);
    }
    const QString netlistText = m_textEditor->text();
    if (netlistText.trimmed().isEmpty()) {
        QMessageBox::information(this, tr("Empty Netlist"),
                                 tr("The SPICE netlist editor is empty."));
        return;
    }

    QString workDir;
    const QString schPath = m_canvas->document().filePath();
    if (!schPath.isEmpty()) {
        workDir = QFileInfo(schPath).absolutePath();
    }

    m_ngspiceRunner->runNetlist(netlistText, workDir);
}

void MainWindow::stopNgspiceSimulation() {
    m_ngspiceRunner->stop();
}

void MainWindow::checkSimulators() {
    const simulation::SimulatorInfo ngspice = m_ngspiceRunner->detectBackend();
    const QString status = ngspice.available
                               ? tr("Detected at:\n%1").arg(ngspice.executablePath)
                               : tr("Not found in PATH. Install ngspice to run simulations.");
    QMessageBox::information(this, tr("Simulator Status"),
                             tr("%1 (%2)\n%3").arg(ngspice.displayName, ngspice.id, status));
}

void MainWindow::openPreferences() {
    AppPreferences current;
    current.wheelBehavior = m_canvas->wheelBehavior();
    current.showScrollBars = m_canvas->scrollBarsVisible();
    current.gridStep = m_canvas->gridStep();
    current.kateViMode = m_textEditor->viModeEnabled();
    current.showPaletteOnStart = m_showPaletteOnStart;
    current.showFilesOnStart = m_showFilesOnStart;
    current.showEditorOnStart = m_showEditorOnStart;
    current.showInspectorOnStart = m_showInspectorOnStart;
    current.showSimOutputOnStart = m_showSimOutputOnStart;
    current.showPlotOnStart = m_showPlotOnStart;
    current.showLcapyOnStart = m_showLcapyOnStart;
    current.autoShowSimOutputOnRun = m_autoShowSimOutputOnRun;
    current.statusShowZoom = m_statusShowZoom;
    current.statusShowCoords = m_statusShowCoords;
    current.statusShowNgspiceVersion = m_statusShowNgspiceVersion;
    current.userSymbolPaths = m_userSymbolPaths;
    current.pythonExecutable = m_pythonExecutable;

    PreferencesDialog dialog(current, m_textEditor,
                             m_fileBrowser ? m_fileBrowser->rootDirectory() : QString(), this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    const AppPreferences updated = dialog.preferences();
    m_canvas->setWheelBehavior(updated.wheelBehavior);
    m_canvas->setScrollBarsVisible(updated.showScrollBars);
    m_plotWorkspace->setScrollBarsVisible(updated.showScrollBars);
    m_paletteWidget->setScrollBarsVisible(updated.showScrollBars);
    m_inspectorWidget->setScrollBarsVisible(updated.showScrollBars);
    if (m_lcapyPanel) {
        m_lcapyPanel->setScrollBarsVisible(updated.showScrollBars);
    }
    m_canvas->setGridStep(updated.gridStep);
    m_textEditor->setViModeEnabled(updated.kateViMode);
    m_inspectorWidget->setKateViMode(updated.kateViMode);

    m_showPaletteOnStart = updated.showPaletteOnStart;
    m_showFilesOnStart = updated.showFilesOnStart;
    m_showEditorOnStart = updated.showEditorOnStart;
    m_showInspectorOnStart = updated.showInspectorOnStart;
    m_showSimOutputOnStart = updated.showSimOutputOnStart;
    m_showPlotOnStart = updated.showPlotOnStart;
    m_showLcapyOnStart = updated.showLcapyOnStart;
    m_autoShowSimOutputOnRun = updated.autoShowSimOutputOnRun;
    m_statusShowZoom = updated.statusShowZoom;
    m_statusShowCoords = updated.statusShowCoords;
    m_statusShowNgspiceVersion = updated.statusShowNgspiceVersion;
    const bool pathsChanged = (m_userSymbolPaths != updated.userSymbolPaths);
    m_userSymbolPaths = updated.userSymbolPaths;
    const bool pythonChanged = (m_pythonExecutable != updated.pythonExecutable);
    m_pythonExecutable = updated.pythonExecutable;

    savePreferences();
    if (pathsChanged) {
        reloadSymbolLibraries();
    }
    if (pythonChanged && m_pythonBridge) {
        m_pythonBridge->setPythonExecutable(m_pythonExecutable);
    }
    applyStartupDocks();
    applyStatusBarVisibility();

    statusBar()->showMessage(tr("Preferences updated."), 3000);
}

void MainWindow::openSymbolEditor(const QString &symbolIdToLoad) {
    SymbolEditorDialog dialog(&m_symbolLibrary, core::SymbolLibrary::defaultUserSymbolsDir(),
                              m_canvas->scrollBarsVisible(), this);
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
                                  m_canvas->scrollBarsVisible(), this);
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

void MainWindow::syncLcapyContext() {
    if (!m_lcapyPanel || !m_canvas) {
        return;
    }
    m_lcapyPanel->setSchematicContext(m_canvas->document(), m_symbolLibrary,
                                      activeSymbolSearchPaths());
}

void MainWindow::reloadSymbolLibraries() {
    const QStringList extraPaths = activeSymbolSearchPaths();

    QStringList errors;
    m_symbolLibrary.loadAllSearchPaths(extraPaths, &errors);
    if (m_paletteWidget) {
        m_paletteWidget->setSymbolLibrary(&m_symbolLibrary);
    }
    if (m_canvas) {
        m_canvas->setSymbolLibrary(&m_symbolLibrary);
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
    const auto *comp = m_canvas->document().findComponent(compId);
    if (!comp) {
        return;
    }
    const auto *sym = m_symbolLibrary.find(comp->symbolId);
    ComponentPropertiesDialog dialog(*comp, sym, m_canvas->scrollBarsVisible(), this);
    if (dialog.exec() == QDialog::Accepted) {
        m_canvas->updateComponentInstance(dialog.resultInstance());
    }
}

void MainWindow::openCodeBlockPropertiesDialog(const QString &codeBlockId) {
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
    const auto *rt = m_canvas->document().findResultTable(tableId);
    if (!rt) {
        return;
    }
    ResultTablePropertiesDialog dialog(*rt, this);
    if (dialog.exec() == QDialog::Accepted) {
        m_canvas->updateResultTableInstance(dialog.resultInstance());
    }
}

void MainWindow::openLabelRenameDialog(const QString &labelId) {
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
    m_canvas->setWheelBehavior(static_cast<schematic::WheelBehavior>(wheelMode));

    const bool showScrollBars =
        settings.value(QStringLiteral("schematic/showScrollBars"), true).toBool();
    m_canvas->setScrollBarsVisible(showScrollBars);
    m_plotWorkspace->setScrollBarsVisible(showScrollBars);
    m_paletteWidget->setScrollBarsVisible(showScrollBars);
    m_inspectorWidget->setScrollBarsVisible(showScrollBars);
    if (m_lcapyPanel) {
        m_lcapyPanel->setScrollBarsVisible(showScrollBars);
    }

    const int gridStep = settings.value(QStringLiteral("schematic/gridStep"), 20).toInt();
    m_canvas->setGridStep(gridStep);

    const bool viMode = settings.value(QStringLiteral("editor/kateViMode"), false).toBool();
    m_textEditor->setViModeEnabled(viMode);
    m_inspectorWidget->setKateViMode(viMode);

    m_showPaletteOnStart = settings.value(QStringLiteral("startup/showPalette"), true).toBool();
    m_showFilesOnStart = settings.value(QStringLiteral("startup/showFiles"), true).toBool();
    m_showEditorOnStart = settings.value(QStringLiteral("startup/showEditor"), true).toBool();
    m_showInspectorOnStart = settings.value(QStringLiteral("startup/showInspector"), true).toBool();
    m_showSimOutputOnStart = settings.value(QStringLiteral("startup/showSimOutput"), true).toBool();
    m_showPlotOnStart = settings.value(QStringLiteral("startup/showPlot"), false).toBool();
    m_showLcapyOnStart = settings.value(QStringLiteral("startup/showLcapy"), false).toBool();
    m_autoShowSimOutputOnRun =
        settings.value(QStringLiteral("simulation/autoShowOutput"), true).toBool();

    m_statusShowZoom = settings.value(QStringLiteral("statusbar/showZoom"), true).toBool();
    m_statusShowCoords = settings.value(QStringLiteral("statusbar/showCoords"), true).toBool();
    m_statusShowNgspiceVersion =
        settings.value(QStringLiteral("statusbar/showNgspiceVersion"), true).toBool();

    m_userSymbolPaths = settings.value(QStringLiteral("symbols/userPaths")).toStringList();
    m_pythonExecutable = settings.value(QStringLiteral("python/executable")).toString();
}

void MainWindow::savePreferences() {
    QSettings settings;
    settings.setValue(QStringLiteral("schematic/wheelBehavior"),
                      static_cast<int>(m_canvas->wheelBehavior()));
    settings.setValue(QStringLiteral("schematic/showScrollBars"), m_canvas->scrollBarsVisible());
    settings.setValue(QStringLiteral("schematic/gridStep"), m_canvas->gridStep());
    settings.setValue(QStringLiteral("editor/kateViMode"), m_textEditor->viModeEnabled());

    settings.setValue(QStringLiteral("startup/showPalette"), m_showPaletteOnStart);
    settings.setValue(QStringLiteral("startup/showFiles"), m_showFilesOnStart);
    settings.setValue(QStringLiteral("startup/showEditor"), m_showEditorOnStart);
    settings.setValue(QStringLiteral("startup/showInspector"), m_showInspectorOnStart);
    settings.setValue(QStringLiteral("startup/showSimOutput"), m_showSimOutputOnStart);
    settings.setValue(QStringLiteral("startup/showPlot"), m_showPlotOnStart);
    settings.setValue(QStringLiteral("startup/showLcapy"), m_showLcapyOnStart);
    settings.setValue(QStringLiteral("simulation/autoShowOutput"), m_autoShowSimOutputOnRun);

    settings.setValue(QStringLiteral("statusbar/showZoom"), m_statusShowZoom);
    settings.setValue(QStringLiteral("statusbar/showCoords"), m_statusShowCoords);
    settings.setValue(QStringLiteral("statusbar/showNgspiceVersion"), m_statusShowNgspiceVersion);
    settings.setValue(QStringLiteral("symbols/userPaths"), m_userSymbolPaths);
    settings.setValue(QStringLiteral("python/executable"), m_pythonExecutable);
}

void MainWindow::applyStatusBarVisibility() {
    m_ngspiceVersionLabel->setVisible(m_statusShowNgspiceVersion);
    m_coordsLabel->setVisible(m_statusShowCoords);
    m_zoomLabel->setVisible(m_statusShowZoom);
}

void MainWindow::applyStartupDocks() {
    QSettings settings;
    const bool showScrollBars =
        settings.value(QStringLiteral("schematic/showScrollBars"), true).toBool();
    m_canvas->setScrollBarsVisible(showScrollBars);
    m_plotWorkspace->setScrollBarsVisible(showScrollBars);
    m_paletteWidget->setScrollBarsVisible(showScrollBars);
    m_inspectorWidget->setScrollBarsVisible(showScrollBars);
    if (m_lcapyPanel) {
        m_lcapyPanel->setScrollBarsVisible(showScrollBars);
    }

    const int gridStep = settings.value(QStringLiteral("schematic/gridStep"), 20).toInt();
    m_canvas->setGridStep(gridStep);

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
    applyDock(m_simDock, m_showSimOutputOnStart);
    applyDock(m_plotDock, m_showPlotOnStart);
    applyDock(m_lcapyDock, m_showLcapyOnStart);

    if (m_showPaletteOnStart && !m_paletteDock->isPoppedOut()) {
        m_paletteDock->raise();
    }
    if (m_showSimOutputOnStart && !m_simDock->isPoppedOut()) {
        m_simDock->raise();
    }
}

void MainWindow::showAboutDialog() {
    const simulation::SimulatorInfo ngspice = m_ngspiceRunner->detectBackend();
    const integrations::PythonEnvironmentInfo pyInfo =
        m_pythonBridge ? m_pythonBridge->environmentInfo() : integrations::PythonEnvironmentInfo{};
    QMessageBox::about(
        this, tr("About %1").arg(core::applicationName()),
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
}

void MainWindow::refreshInspector() {
    if (m_inspectorWidget->isSelfUpdating()) {
        return;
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
