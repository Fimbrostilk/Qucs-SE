#pragma once

#include "qucsse/core/schematic_document.h"
#include "qucsse/simulation/ngspice_backend.h"

#include <QMainWindow>

class QDockWidget;
class QLabel;

namespace qucsse::integrations {
class IFileBrowserHost;
class ITextEditorHost;
} // namespace qucsse::integrations

namespace qucsse::plotting {
class PlotWorkspace;
} // namespace qucsse::plotting

namespace qucsse::schematic {
class SchematicCanvas;
} // namespace qucsse::schematic

namespace qucsse::app {

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);

private slots:
    void openProjectFolder();
    void openEditorFile();
    void saveEditorFile();
    void saveEditorFileAs();
    void revealProjectInFileManager();
    void loadStarterNetlist();
    void checkSimulators();
    void showAboutDialog();

private:
    void setupDocks();
    void setupMenusAndToolbars();
    void setupStatusBar();
    void updateWindowTitle();

    core::SchematicDocument m_document;
    simulation::NgspiceBackend m_ngspiceBackend;

    schematic::SchematicCanvas *m_canvas = nullptr;
    plotting::PlotWorkspace *m_plotWorkspace = nullptr;
    integrations::IFileBrowserHost *m_fileBrowser = nullptr;
    integrations::ITextEditorHost *m_textEditor = nullptr;

    QDockWidget *m_filesDock = nullptr;
    QDockWidget *m_editorDock = nullptr;
    QDockWidget *m_plotDock = nullptr;

    QLabel *m_coordsLabel = nullptr;
    QLabel *m_zoomLabel = nullptr;
    QLabel *m_backendLabel = nullptr;
};

} // namespace qucsse::app
