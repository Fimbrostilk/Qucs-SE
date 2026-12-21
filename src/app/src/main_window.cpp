#include "main_window.h"

#include "qucsse/core/version.h"
#include "qucsse/integrations/file_browser_host.h"
#include "qucsse/integrations/text_editor_host.h"
#include "qucsse/plotting/plot_workspace.h"
#include "qucsse/schematic/schematic_canvas.h"

#include <QAction>
#include <QDir>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QIcon>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QStatusBar>
#include <QToolBar>

namespace qucsse::app {

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent), m_document(core::SchematicDocument::createStarterRcFilter()) {
    resize(1360, 840);
    setDockNestingEnabled(true);

    m_canvas = new schematic::SchematicCanvas(this);
    setCentralWidget(m_canvas);

    setupDocks();
    setupMenusAndToolbars();
    setupStatusBar();

    connect(m_canvas, &schematic::SchematicCanvas::cursorPositionChanged, this,
            [this](const QPointF &pos) {
                m_coordsLabel->setText(
                    tr("X: %1  Y: %2").arg(pos.x(), 0, 'f', 1).arg(pos.y(), 0, 'f', 1));
            });

    connect(m_canvas, &schematic::SchematicCanvas::zoomChanged, this, [this](double factor) {
        m_zoomLabel->setText(tr("Zoom: %1%").arg(qRound(factor * 100.0)));
    });

    connect(m_fileBrowser, &integrations::IFileBrowserHost::fileActivated, this,
            [this](const QString &filePath) {
                if (m_textEditor->openFile(filePath)) {
                    m_editorDock->show();
                    m_editorDock->raise();
                    statusBar()->showMessage(tr("Opened %1").arg(filePath), 3000);
                } else {
                    statusBar()->showMessage(tr("Failed to open %1").arg(filePath), 4000);
                }
            });

    connect(m_textEditor, &integrations::ITextEditorHost::filePathChanged, this,
            [this](const QString &) { updateWindowTitle(); });

    loadStarterNetlist();
    updateWindowTitle();
}

void MainWindow::setupDocks() {
    m_filesDock = new QDockWidget(tr("Project Files"), this);
    m_filesDock->setObjectName(QStringLiteral("ProjectFilesDock"));
    m_fileBrowser = integrations::createFileBrowserHost(m_filesDock, this);
    m_filesDock->setWidget(m_fileBrowser->widget());
    m_filesDock->setMinimumWidth(240);
    addDockWidget(Qt::LeftDockWidgetArea, m_filesDock);

    m_editorDock = new QDockWidget(tr("Netlist & Text Editor"), this);
    m_editorDock->setObjectName(QStringLiteral("TextEditorDock"));
    m_textEditor = integrations::createTextEditorHost(m_editorDock, this);
    m_editorDock->setWidget(m_textEditor->widget());
    m_editorDock->setMinimumWidth(340);
    addDockWidget(Qt::RightDockWidgetArea, m_editorDock);

    m_plotDock = new QDockWidget(tr("Plot Workspace"), this);
    m_plotDock->setObjectName(QStringLiteral("PlotWorkspaceDock"));
    m_plotWorkspace = new plotting::PlotWorkspace(m_plotDock);
    m_plotDock->setWidget(m_plotWorkspace);
    m_plotDock->setMinimumHeight(140);
    addDockWidget(Qt::BottomDockWidgetArea, m_plotDock);
    m_plotDock->hide();
}

void MainWindow::setupMenusAndToolbars() {
    auto *fileMenu = menuBar()->addMenu(tr("&File"));

    auto *openFolderAct = fileMenu->addAction(
        QIcon::fromTheme(QStringLiteral("folder-open")), tr("Open Project &Folder..."), this,
        &MainWindow::openProjectFolder);
    openFolderAct->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_O));

    auto *openFileAct = fileMenu->addAction(
        QIcon::fromTheme(QStringLiteral("document-open")), tr("&Open File in Editor..."), this,
        &MainWindow::openEditorFile);
    openFileAct->setShortcut(QKeySequence::Open);

    auto *saveFileAct = fileMenu->addAction(
        QIcon::fromTheme(QStringLiteral("document-save")), tr("&Save Editor File"), this,
        &MainWindow::saveEditorFile);
    saveFileAct->setShortcut(QKeySequence::Save);

    fileMenu->addAction(QIcon::fromTheme(QStringLiteral("document-save-as")),
                        tr("Save Editor File &As..."), this, &MainWindow::saveEditorFileAs);

    fileMenu->addSeparator();
    fileMenu->addAction(QIcon::fromTheme(QStringLiteral("system-file-manager")),
                        tr("Reveal Project in File Manager / Dolphin"), this,
                        &MainWindow::revealProjectInFileManager);

    fileMenu->addSeparator();
    auto *quitAct = fileMenu->addAction(QIcon::fromTheme(QStringLiteral("application-exit")),
                                        tr("&Quit"), this, &QWidget::close);
    quitAct->setShortcut(QKeySequence::Quit);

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
    viewMenu->addAction(m_filesDock->toggleViewAction());
    viewMenu->addAction(m_editorDock->toggleViewAction());
    viewMenu->addAction(m_plotDock->toggleViewAction());

    auto *simMenu = menuBar()->addMenu(tr("&Simulation"));
    auto *genNetlistAct = simMenu->addAction(QIcon::fromTheme(QStringLiteral("document-edit")),
                                             tr("Generate Starter SPICE &Netlist"), this,
                                             &MainWindow::loadStarterNetlist);
    simMenu->addAction(QIcon::fromTheme(QStringLiteral("system-run")),
                       tr("Check &Simulators (NGSpice)"), this, &MainWindow::checkSimulators);

    auto *helpMenu = menuBar()->addMenu(tr("&Help"));
    helpMenu->addAction(QIcon::fromTheme(QStringLiteral("help-about")), tr("&About Qucs-SE"), this,
                        &MainWindow::showAboutDialog);

    auto *mainToolbar = addToolBar(tr("Main"));
    mainToolbar->setObjectName(QStringLiteral("MainToolBar"));
    mainToolbar->addAction(openFolderAct);
    mainToolbar->addAction(openFileAct);
    mainToolbar->addAction(saveFileAct);
    mainToolbar->addSeparator();
    mainToolbar->addAction(zoomInAct);
    mainToolbar->addAction(zoomOutAct);
    mainToolbar->addAction(resetViewAct);
    mainToolbar->addSeparator();
    mainToolbar->addAction(genNetlistAct);
}

void MainWindow::setupStatusBar() {
    m_coordsLabel = new QLabel(tr("X: 0.0  Y: 0.0"), this);
    m_zoomLabel = new QLabel(tr("Zoom: 100%"), this);
    m_backendLabel = new QLabel(
        tr("Editor: %1 | Files: %2")
            .arg(m_textEditor->backendName(), m_fileBrowser->backendName()),
        this);

    statusBar()->addPermanentWidget(m_backendLabel);
    statusBar()->addPermanentWidget(m_coordsLabel);
    statusBar()->addPermanentWidget(m_zoomLabel);
}

void MainWindow::updateWindowTitle() {
    const QString editorFile = m_textEditor->currentFilePath();
    const QString suffix = editorFile.isEmpty() ? m_document.title() : QFileInfo(editorFile).fileName();
    setWindowTitle(QStringLiteral("%1 — %2").arg(core::applicationName(), suffix));
}

void MainWindow::openProjectFolder() {
    const QString dir = QFileDialog::getExistingDirectory(
        this, tr("Open Project Folder"), m_fileBrowser->rootDirectory());
    if (!dir.isEmpty()) {
        m_fileBrowser->setRootDirectory(dir);
        statusBar()->showMessage(tr("Project folder: %1").arg(dir), 3000);
    }
}

void MainWindow::openEditorFile() {
    const QString filePath = QFileDialog::getOpenFileName(
        this, tr("Open File in Editor"), m_fileBrowser->rootDirectory(),
        tr("Circuit & Text Files (*.cir *.sp *.spice *.net *.tex *.py *.json *.txt);;All Files (*)"));
    if (!filePath.isEmpty()) {
        if (m_textEditor->openFile(filePath)) {
            m_editorDock->show();
            m_editorDock->raise();
        }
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

void MainWindow::loadStarterNetlist() {
    m_textEditor->setText(m_document.generateSpiceNetlist());
    m_textEditor->setHighlightingMode(QStringLiteral("SPICE"));
    m_editorDock->show();
    statusBar()->showMessage(tr("Loaded preview SPICE netlist for %1").arg(m_document.title()),
                             3000);
}

void MainWindow::checkSimulators() {
    const simulation::SimulatorInfo ngspice = m_ngspiceBackend.detect();
    const QString status = ngspice.available
                               ? tr("Detected at:\n%1").arg(ngspice.executablePath)
                               : tr("Not found in PATH. Install ngspice to run simulations.");
    QMessageBox::information(this, tr("Simulator Status"),
                             tr("%1 (%2)\n%3").arg(ngspice.displayName, ngspice.id, status));
}

void MainWindow::showAboutDialog() {
    const simulation::SimulatorInfo ngspice = m_ngspiceBackend.detect();
    QMessageBox::about(
        this, tr("About %1").arg(core::applicationName()),
        tr("<h3>%1 %2</h3>"
           "<p>Modern, clean-room electronic schematic, SPICE simulation, and symbolic analysis studio.</p>"
           "<p><b>License:</b> MIT</p>"
           "<p><b>Active Backends:</b><br>"
           "• Text Editor: %3<br>"
           "• File Browser: %4<br>"
           "• NGSpice: %5</p>")
            .arg(core::applicationName(), core::applicationVersion(), m_textEditor->backendName(),
                 m_fileBrowser->backendName(),
                 ngspice.available ? ngspice.executablePath : tr("Not detected")));
}

} // namespace qucsse::app
