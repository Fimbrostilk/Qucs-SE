#include "main_window.h"

#include "notebook_widget.h"
#include "tool_dock_widget.h"

#include "qucsse/core/schematic_serializer.h"
#include "qucsse/integrations/file_browser_host.h"
#include "qucsse/integrations/text_editor_host.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QMessageBox>
#include <QStatusBar>
#include <QTabWidget>
#include <QUndoCommand>

namespace qucsse::app {

namespace {

class SetNotebookPathCommand final : public QUndoCommand {
public:
    SetNotebookPathCommand(schematic::SchematicCanvas *canvas,
                           QString oldPath,
                           QString newPath)
        : QUndoCommand(QObject::tr("Link Companion Notebook")),
          m_canvas(canvas),
          m_oldPath(std::move(oldPath)),
          m_newPath(std::move(newPath)) {}

    void undo() override { apply(m_oldPath); }
    void redo() override { apply(m_newPath); }

private:
    void apply(const QString &path) {
        if (!m_canvas) {
            return;
        }
        m_canvas->mutableDocument().setNotebookPath(path);
        m_canvas->notifyDocumentMutated();
    }

    QPointer<schematic::SchematicCanvas> m_canvas;
    QString m_oldPath;
    QString m_newPath;
};

QString stripSchematicExtension(const QString &schPath) {
    QString stem = schPath;
    if (stem.endsWith(QStringLiteral(".qse.json"), Qt::CaseInsensitive)) {
        stem.chop(9);
        return stem;
    }
    if (stem.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive)) {
        stem.chop(5);
        return stem;
    }
    const QFileInfo fi(schPath);
    return fi.dir().filePath(fi.completeBaseName());
}

} // namespace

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
    if (!nb) {
        return;
    }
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
    connect(nb, &NotebookWidget::kernelChanged, this, [this, nb](const QString &kernelId) {
        for (auto *other : allNotebooks()) {
            if (other != nb) {
                other->syncExternalKernelId(kernelId);
            }
        }
    });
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

    auto refreshTitles = [this, nb]() {
        updateNotebookTabTitle(nb);
        if (m_canvasTabs && m_canvasTabs->currentWidget() == nb) {
            updateWindowTitle();
        }
    };
    connect(nb, &NotebookWidget::titleChanged, this, [refreshTitles](const QString &) {
        refreshTitles();
    });
    connect(nb, &NotebookWidget::modifiedChanged, this, [refreshTitles](bool) {
        refreshTitles();
    });

    const int idx = m_canvasTabs->addTab(nb, nb->displayTitle());
    updateNotebookTabTitle(nb);
    if (makeCurrent) {
        m_canvasTabs->setCurrentIndex(idx);
    }
    return nb;
}

void MainWindow::updateNotebookTabTitle(NotebookWidget *nb) {
    if (!nb || !m_canvasTabs) {
        return;
    }
    const int idx = m_canvasTabs->indexOf(nb);
    if (idx < 0) {
        return;
    }
    QString label = nb->displayTitle();
    if (nb->isModified()) {
        label += QStringLiteral(" *");
    }
    m_canvasTabs->setTabText(idx, label);
    m_canvasTabs->setTabToolTip(idx, nb->filePath().isEmpty() ? nb->displayTitle() : nb->filePath());
}

bool MainWindow::saveNotebookWidget(NotebookWidget *nb) {
    if (!nb) {
        return false;
    }
    if (nb->filePath().isEmpty()) {
        return nb->saveAsInteractive();
    }
    QString err;
    if (!nb->saveToFile(nb->filePath(), &err)) {
        if (!err.isEmpty()) {
            QMessageBox::warning(this, tr("Save Notebook Failed"), err);
        }
        return false;
    }
    return true;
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
        if (!m_dockNotebook->confirmDiscardIfModified()) {
            return;
        }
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

void MainWindow::openExampleNotebook(const QString &filePath) {
    // Open example notebook as an untitled copy so Ctrl+S prompts Save As into the user's folder
    // instead of attempting to overwrite installed example files.
    auto *nb = createNotebookTab(filePath, true);
    if (!nb) {
        return;
    }
    const QString name = QFileInfo(filePath).fileName();
    nb->clearFilePath();
    updateNotebookTabTitle(nb);
    updateWindowTitle();
    statusBar()->showMessage(
        tr("Opened example notebook '%1' — Ctrl+S saves your own copy.").arg(name), 4000);
}

void MainWindow::openOrCreateCircuitNotebook() {
    if (!m_canvas) {
        m_notebookDock->showPanel();
        return;
    }
    const QString schPath = m_canvas->document().filePath();
    const QString linkedPath = m_canvas->document().notebookPath().trimmed();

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
        const QString autoPath = stripSchematicExtension(schPath) + QStringLiteral(".ipynb");
        if (QFileInfo::exists(autoPath)) {
            resolved = autoPath;
        }
    }

    if (!resolved.isEmpty() && QFileInfo::exists(resolved)) {
        openNotebookPath(resolved, true);
        statusBar()->showMessage(tr("Opened companion notebook: %1").arg(resolved), 3500);
        return;
    }

    if (!m_dockNotebook->confirmDiscardIfModified()) {
        return;
    }

    // Create a fresh companion notebook side-by-side in the dock
    m_dockNotebook->newNotebook(m_canvas->document().title());
    if (!schPath.isEmpty()) {
        const QString suggested = stripSchematicExtension(schPath) + QStringLiteral(".ipynb");
        QString err;
        if (m_dockNotebook->saveToFile(suggested, &err)) {
            const QString rel = QFileInfo(schPath).dir().relativeFilePath(suggested);
            if (m_canvas->document().notebookPath() != rel) {
                m_canvas->undoStack()->push(new SetNotebookPathCommand(
                    m_canvas, m_canvas->document().notebookPath(), rel));
            }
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
        if (!v.isObject()) {
            continue;
        }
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
            const QString param =
                edit.value(QStringLiteral("param")).toString(QStringLiteral("value")).trimmed();
            const QString value = edit.value(QStringLiteral("value")).toString();
            for (const auto &comp : m_canvas->document().components()) {
                if (comp.designator.compare(desig, Qt::CaseInsensitive) == 0) {
                    core::ComponentInstance updated = comp;
                    updated.parameters.insert(param.isEmpty() ? QStringLiteral("value") : param,
                                              value);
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
            const QString title =
                op.value(QStringLiteral("title")).toString(QStringLiteral("Notebook Result"));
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
            const QString title =
                op.value(QStringLiteral("title")).toString(QStringLiteral("Notebook Table"));
            QStringList lines;
            for (const QJsonValue &rv : op.value(QStringLiteral("rows")).toArray()) {
                const QJsonObject ro = rv.toObject();
                const QString lbl = ro.value(QStringLiteral("label")).toString().trimmed();
                const QString expr = ro.value(QStringLiteral("expression")).toString().trimmed();
                const QString unit = ro.value(QStringLiteral("unit")).toString().trimmed();
                if (expr.isEmpty()) {
                    continue;
                }
                const QString valWithUnit =
                    unit.isEmpty() ? expr : QStringLiteral("%1 %2").arg(expr, unit);
                if (!lbl.isEmpty() && lbl != expr) {
                    lines << QStringLiteral("%1 = %2").arg(lbl, valWithUnit);
                } else {
                    lines << valWithUnit;
                }
            }
            if (!lines.isEmpty()) {
                const QString summary = lines.join(QLatin1Char('\n'));
                bool updatedExisting = false;
                for (const auto &sc : m_canvas->document().symbolicCards()) {
                    if (sc.title == title) {
                        m_canvas->setSymbolicCardLiveOutput(sc.id, summary, QString(), QString());
                        updatedExisting = true;
                        break;
                    }
                }
                if (!updatedExisting) {
                    core::SymbolicCardInstance card;
                    card.id = core::SchematicDocument::generateId(QStringLiteral("nbtbl"));
                    card.title = title;
                    card.analysisType = QStringLiteral("script");
                    card.summaryText = summary;
                    m_canvas->addSymbolicCardAtSuggestedPos(std::move(card));
                }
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

    statusBar()->showMessage(tr("Applied %1 notebook action(s) to schematic.").arg(actions.size()),
                             3000);
}

} // namespace qucsse::app
