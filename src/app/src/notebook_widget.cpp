#include "notebook_widget.h"

#include "app_theme.h"
#include "notebook_cell_card.h"
#include "scroll_fade_overlay.h"

#include "qucsse/core/notebook_serializer.h"
#include "qucsse/integrations/code_cell_editor.h"
#include "qucsse/integrations/python_bridge.h"
#include "qucsse/integrations/text_editor_host.h"

#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QJsonArray>
#include <QKeyEvent>
#include <QLabel>
#include <QMessageBox>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace qucsse::app {

NotebookWidget::NotebookWidget(integrations::PythonBridge *pythonBridge, QWidget *parent)
    : QWidget(parent), m_pythonBridge(pythonBridge) {
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Top Notebook Toolbar
    m_toolbar = new QToolBar(this);
    m_toolbar->setIconSize(QSize(16, 16));
    m_toolbar->setMinimumWidth(0);
    m_toolbar->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);

    m_toolbar->addAction(AppTheme::icon(QStringLiteral("document-new")), tr("New"), this, [this]() {
        if (!confirmDiscardIfModified()) {
            return;
        }
        newNotebook(m_linkedCircuitTitle);
    });
    m_toolbar->addAction(AppTheme::icon(QStringLiteral("document-open")), tr("Open"), this,
                         [this]() {
                             if (!confirmDiscardIfModified()) {
                                 return;
                             }
                             const QString path = QFileDialog::getOpenFileName(
                                 this, tr("Open Jupyter Notebook"), QString(),
                                 tr("Jupyter Notebooks (*.ipynb);;All Files (*)"));
                             if (!path.isEmpty()) {
                                 QString err;
                                 if (!loadFromFile(path, &err)) {
                                     QMessageBox::warning(this, tr("Open Notebook Failed"), err);
                                 }
                             }
                         });
    m_toolbar->addAction(AppTheme::icon(QStringLiteral("document-save")), tr("Save"), this,
                         [this]() {
                             if (m_filePath.isEmpty()) {
                                 saveAsInteractive();
                             } else {
                                 QString err;
                                 if (!saveToFile(m_filePath, &err)) {
                                     QMessageBox::warning(this, tr("Save Notebook Failed"), err);
                                 }
                             }
                         });
    m_toolbar->addSeparator();

    m_toolbar->addAction(AppTheme::icon(QStringLiteral("code-context")), tr("+ Code"), this,
                         [this]() {
                             const int idx = (m_selectedIndex >= 0)
                                                 ? (m_selectedIndex + 1)
                                                 : static_cast<int>(m_cards.size());
                             insertCellAt(idx, core::NotebookCellType::Code);
                         });
    m_toolbar->addAction(AppTheme::icon(QStringLiteral("document-edit")), tr("+ Markdown"), this,
                         [this]() {
                             const int idx = (m_selectedIndex >= 0)
                                                 ? (m_selectedIndex + 1)
                                                 : static_cast<int>(m_cards.size());
                             insertCellAt(idx, core::NotebookCellType::Markdown);
                         });
    m_toolbar->addSeparator();

    m_toolbar->addAction(AppTheme::icon(QStringLiteral("media-playback-start")), tr("Run"), this,
                         [this]() { runSelectedCell(true, false); });
    m_toolbar->addAction(AppTheme::icon(QStringLiteral("system-run")), tr("Run All"), this,
                         &NotebookWidget::runAllCells);
    m_toolbar->addAction(AppTheme::icon(QStringLiteral("media-playback-stop")), tr("Interrupt"),
                         this, &NotebookWidget::interruptExecution);
    m_toolbar->addAction(AppTheme::icon(QStringLiteral("view-refresh")), tr("Restart"), this,
                         &NotebookWidget::restartKernel);
    m_toolbar->addSeparator();

    m_toolbar->addAction(AppTheme::icon(QStringLiteral("edit-delete")), tr("Clear"), this,
                         &NotebookWidget::clearAllOutputs);
    m_toolbar->addAction(AppTheme::icon(QStringLiteral("document-export")), tr("Export .py"), this,
                         &NotebookWidget::exportToPythonScript);

    m_stripToggleBtn = new QToolButton(m_toolbar);
    m_stripToggleBtn->setText(tr("Git-clean"));
    m_stripToggleBtn->setCheckable(true);
    m_stripToggleBtn->setToolTip(
        tr("Strip cell outputs when saving .ipynb for clean Git diffs"));
    connect(m_stripToggleBtn, &QToolButton::toggled, this,
            &NotebookWidget::setStripOutputsOnSave);
    m_toolbar->addWidget(m_stripToggleBtn);

    auto *spacer = new QWidget(m_toolbar);
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_toolbar->addWidget(spacer);

    m_linkedCircuitLabel = new QLabel(m_toolbar);
    m_linkedCircuitLabel->setContentsMargins(6, 0, 8, 0);
    m_toolbar->addWidget(m_linkedCircuitLabel);

    m_kernelCombo = new QComboBox(m_toolbar);
    m_kernelCombo->setToolTip(
        tr("Select execution kernel (built-in qucsse_py or installed Jupyter ipykernel)"));
    m_kernelCombo->addItem(tr("qucsse_py (Built-in)"), QStringLiteral("builtin"));
    m_kernelCombo->setMinimumWidth(175);
    m_kernelCombo->setMaximumWidth(270);
    connect(m_kernelCombo, qOverload<int>(&QComboBox::currentIndexChanged), this,
            &NotebookWidget::onKernelSelectionChanged);
    m_toolbar->addWidget(m_kernelCombo);

    m_kernelStatusLabel = new QLabel(m_toolbar);
    m_kernelStatusLabel->setContentsMargins(6, 0, 8, 0);
    m_toolbar->addWidget(m_kernelStatusLabel);

    root->addWidget(m_toolbar);

    // Scrollable vertical stack of cells
    m_scrollArea = new QScrollArea(this);
    m_scrollArea->setWidgetResizable(true);
    m_scrollArea->setFrameShape(QFrame::NoFrame);
    ScrollFadeOverlay::attach(m_scrollArea);

    m_cellsContainer = new QWidget(m_scrollArea);
    m_cellsLayout = new QVBoxLayout(m_cellsContainer);
    m_cellsLayout->setContentsMargins(10, 10, 10, 24);
    m_cellsLayout->setSpacing(8);
    m_cellsLayout->addStretch(1);
    m_scrollArea->setWidget(m_cellsContainer);
    root->addWidget(m_scrollArea, 1);

    if (m_pythonBridge) {
        connect(m_pythonBridge, &integrations::PythonBridge::environmentReady, this,
                [this](const integrations::PythonEnvironmentInfo &info) {
                    if (info.available) {
                        refreshAvailableKernels();
                    }
                });
        connect(m_pythonBridge, &integrations::PythonBridge::streamEventReceived, this,
                &NotebookWidget::onStreamEvent);
        connect(m_pythonBridge, &integrations::PythonBridge::responseReceived, this,
                &NotebookWidget::onBridgeResponse);
        if (m_pythonBridge->environmentInfo().available) {
            refreshAvailableKernels();
        }
    }

    updateKernelBadge();
    updateLinkedBadge();
    newNotebook();
}

void NotebookWidget::setContextProvider(ContextProvider provider) {
    m_contextProvider = std::move(provider);
}

void NotebookWidget::setLinkedCircuitTitle(const QString &title) {
    m_linkedCircuitTitle = title;
    updateLinkedBadge();
}

void NotebookWidget::setViModeEnabled(bool enabled) {
    m_viMode = enabled;
    for (auto *card : m_cards) {
        card->setViModeEnabled(enabled);
    }
}

void NotebookWidget::setScrollBarsVisible(bool visible) {
    m_showScrollBars = visible;
    const Qt::ScrollBarPolicy pol =
        visible ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff;
    m_scrollArea->setVerticalScrollBarPolicy(pol);
    m_scrollArea->setHorizontalScrollBarPolicy(pol);
}

void NotebookWidget::syncExternalKernelId(const QString &kernelId) {
    if (kernelId.isEmpty() || kernelId == m_activeKernelId) {
        return;
    }
    m_activeKernelId = kernelId;
    if (m_kernelCombo) {
        QSignalBlocker block(m_kernelCombo);
        const int idx = m_kernelCombo->findData(kernelId);
        if (idx >= 0) {
            m_kernelCombo->setCurrentIndex(idx);
        }
    }
    updateKernelBadge();
}

void NotebookWidget::setStripOutputsOnSave(bool strip) {
    m_stripOutputsOnSave = strip;
    if (m_stripToggleBtn && m_stripToggleBtn->isChecked() != strip) {
        m_stripToggleBtn->setChecked(strip);
    }
}

bool NotebookWidget::confirmDiscardIfModified() {
    if (!m_modified) {
        return true;
    }
    const auto ans = QMessageBox::question(
        this, tr("Unsaved Notebook Changes"),
        tr("Save changes to \"%1\" before continuing?").arg(displayTitle()),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (ans == QMessageBox::Cancel) {
        return false;
    }
    if (ans == QMessageBox::Save) {
        if (m_filePath.isEmpty()) {
            return saveAsInteractive();
        }
        QString err;
        if (!saveToFile(m_filePath, &err)) {
            QMessageBox::warning(this, tr("Save Notebook Failed"), err);
            return false;
        }
    }
    return true;
}

void NotebookWidget::clearFilePath() {
    if (m_filePath.isEmpty()) {
        return;
    }
    m_filePath.clear();
    emit filePathChanged(m_filePath);
    emit titleChanged(displayTitle());
}

void NotebookWidget::newNotebook(const QString &circuitTitle) {
    m_filePath.clear();
    loadDocument(core::NotebookDocument::createDefault(circuitTitle));
    markModified(false);
    emit filePathChanged(m_filePath);
    emit titleChanged(displayTitle());
}

bool NotebookWidget::loadFromFile(const QString &filePath, QString *errorMessage) {
    auto loaded = core::NotebookSerializer::loadFromFile(filePath, errorMessage);
    if (!loaded.has_value()) {
        return false;
    }
    m_filePath = QFileInfo(filePath).absoluteFilePath();
    loadDocument(*loaded);
    markModified(false);
    emit filePathChanged(m_filePath);
    emit titleChanged(displayTitle());
    emit statusMessageRequested(tr("Opened notebook: %1").arg(QFileInfo(m_filePath).fileName()));
    return true;
}

bool NotebookWidget::saveToFile(const QString &filePath, QString *errorMessage) {
    const QString target = filePath.isEmpty() ? m_filePath : filePath;
    if (target.isEmpty()) {
        return saveAsInteractive();
    }
    const core::NotebookDocument doc = collectDocument();
    if (!core::NotebookSerializer::saveToFile(target, doc, m_stripOutputsOnSave, errorMessage)) {
        return false;
    }
    m_filePath = QFileInfo(target).absoluteFilePath();
    markModified(false);
    emit filePathChanged(m_filePath);
    emit titleChanged(displayTitle());
    emit statusMessageRequested(
        m_stripOutputsOnSave
            ? tr("Saved notebook (outputs stripped for Git): %1")
                  .arg(QFileInfo(m_filePath).fileName())
            : tr("Saved notebook: %1").arg(QFileInfo(m_filePath).fileName()));
    return true;
}

bool NotebookWidget::saveAsInteractive() {
    const QString suggested =
        m_filePath.isEmpty() ? QStringLiteral("analysis.ipynb") : m_filePath;
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Save Jupyter Notebook As"), suggested,
        tr("Jupyter Notebooks (*.ipynb);;All Files (*)"));
    if (path.isEmpty()) {
        return false;
    }
    QString finalPath = path;
    if (!finalPath.endsWith(QStringLiteral(".ipynb"), Qt::CaseInsensitive)) {
        finalPath += QStringLiteral(".ipynb");
    }
    QString err;
    if (!saveToFile(finalPath, &err)) {
        QMessageBox::warning(this, tr("Save Notebook Failed"), err);
        return false;
    }
    return true;
}

QString NotebookWidget::displayTitle() const {
    if (!m_filePath.isEmpty()) {
        return QFileInfo(m_filePath).fileName();
    }
    return tr("Untitled.ipynb");
}

core::NotebookDocument NotebookWidget::collectDocument() const {
    core::NotebookDocument doc = m_document;
    doc.cells.clear();
    doc.cells.reserve(m_cards.size());
    for (const auto *card : m_cards) {
        doc.cells.push_back(card->toModel());
    }
    return doc;
}

void NotebookWidget::loadDocument(const core::NotebookDocument &doc) {
    m_execQueue.clear();
    m_activeExecReqId = 0;
    m_activeExecCellId.clear();
    m_pendingMdSvgReqs.clear();
    m_lastDPressMs = 0;
    m_lastDPressCellId.clear();

    m_document = doc;
    if (m_document.cells.isEmpty()) {
        core::NotebookCell blank;
        blank.id = core::NotebookCell::generateId();
        blank.cellType = core::NotebookCellType::Code;
        m_document.cells.push_back(std::move(blank));
    }
    rebuildCellCards();
    selectCellIndex(0, false);
    updateKernelBadge();
}

void NotebookWidget::rebuildCellCards() {
    for (auto *card : m_cards) {
        m_cellsLayout->removeWidget(card);
        card->deleteLater();
    }
    m_cards.clear();

    for (const auto &cell : m_document.cells) {
        NotebookCellCard *card = createCellCard(cell);
        m_cellsLayout->insertWidget(static_cast<int>(m_cards.size()), card);
        m_cards.push_back(card);
        if (cell.cellType == core::NotebookCellType::Markdown && !cell.source.trimmed().isEmpty()) {
            renderMarkdownLatexAsync(card);
        }
    }
}

NotebookCellCard *NotebookWidget::createCellCard(const core::NotebookCell &cell) {
    auto *card = new NotebookCellCard(cell, m_viMode, m_cellsContainer);
    card->installEventFilter(this);

    card->onSelected = [this, card]() { selectCellIndex(indexOfCard(card), false); };
    card->onContentChanged = [this]() { markModified(true); };
    card->onRunRequested = [this, card](bool adv, bool ins) {
        runCellIndex(indexOfCard(card), adv, ins);
    };
    card->onMoveRequested = [this, card](int delta) {
        const int idx = indexOfCard(card);
        moveCell(idx, idx + delta);
    };
    card->onDeleteRequested = [this, card]() { deleteCell(indexOfCard(card)); };
    card->onToggleTypeRequested = [this, card]() { toggleCellType(indexOfCard(card)); };
    card->onFullEditorRequested = [this, card]() { openCellInFullEditor(indexOfCard(card)); };
    return card;
}

void NotebookWidget::selectCellIndex(int index, bool focusEditor) {
    if (m_cards.isEmpty()) {
        m_selectedIndex = -1;
        return;
    }
    m_selectedIndex = std::clamp(index, 0, static_cast<int>(m_cards.size()) - 1);
    for (int i = 0; i < m_cards.size(); ++i) {
        m_cards.at(i)->setSelected(i == m_selectedIndex);
    }
    NotebookCellCard *active = m_cards.at(m_selectedIndex);
    m_scrollArea->ensureWidgetVisible(active, 12, 24);
    if (focusEditor) {
        if (active->isMarkdownRendered()) {
            active->setMarkdownRendered(false);
        }
        active->editor()->setFocus();
    }
}

int NotebookWidget::indexOfCard(const NotebookCellCard *card) const {
    return static_cast<int>(m_cards.indexOf(const_cast<NotebookCellCard *>(card)));
}

void NotebookWidget::insertCellAt(int index,
                                  core::NotebookCellType type,
                                  const QString &source,
                                  bool focusEditor) {
    const int pos = std::clamp(index, 0, static_cast<int>(m_cards.size()));
    core::NotebookCell cell;
    cell.id = core::NotebookCell::generateId();
    cell.cellType = type;
    cell.source = source;

    NotebookCellCard *card = createCellCard(cell);
    m_cellsLayout->insertWidget(pos, card);
    m_cards.insert(pos, card);
    markModified(true);
    selectCellIndex(pos, focusEditor);
}

void NotebookWidget::moveCell(int fromIndex, int toIndex) {
    if (fromIndex < 0 || fromIndex >= m_cards.size() || toIndex < 0 || toIndex >= m_cards.size() ||
        fromIndex == toIndex) {
        return;
    }
    NotebookCellCard *card = m_cards.takeAt(fromIndex);
    m_cellsLayout->removeWidget(card);
    m_cards.insert(toIndex, card);
    m_cellsLayout->insertWidget(toIndex, card);
    markModified(true);
    selectCellIndex(toIndex, false);
}

void NotebookWidget::deleteCell(int index) {
    if (index < 0 || index >= m_cards.size()) {
        return;
    }
    if (m_cards.size() == 1) {
        m_cards.first()->setSource(QString());
        m_cards.first()->clearOutputs();
        markModified(true);
        return;
    }
    NotebookCellCard *card = m_cards.takeAt(index);
    m_cellsLayout->removeWidget(card);
    card->deleteLater();
    markModified(true);
    selectCellIndex(std::min(index, static_cast<int>(m_cards.size()) - 1), false);
}

void NotebookWidget::toggleCellType(int index) {
    if (index < 0 || index >= m_cards.size()) {
        return;
    }
    NotebookCellCard *card = m_cards.at(index);
    const auto nextType = (card->cellType() == core::NotebookCellType::Code)
                              ? core::NotebookCellType::Markdown
                              : core::NotebookCellType::Code;
    card->setCellType(nextType);
    markModified(true);
}

void NotebookWidget::openCellInFullEditor(int index) {
    if (index < 0 || index >= m_cards.size()) {
        return;
    }
    NotebookCellCard *card = m_cards.at(index);

    QDialog dlg(this);
    dlg.setWindowTitle(tr("Edit Notebook Cell (Full Editor)"));
    dlg.resize(780, 520);
    auto *lay = new QVBoxLayout(&dlg);

    integrations::ITextEditorHost *fullEditor = integrations::createTextEditorHost(&dlg, &dlg);
    fullEditor->setHighlightingMode(
        card->cellType() == core::NotebookCellType::Markdown ? QStringLiteral("Markdown")
                                                             : QStringLiteral("Python"));
    fullEditor->setViModeEnabled(m_viMode);
    fullEditor->setText(card->source());
    lay->addWidget(fullEditor->widget(), 1);

    auto *btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(btns);

    if (dlg.exec() == QDialog::Accepted) {
        const QString updated = fullEditor->text();
        if (updated != card->source()) {
            card->setSource(updated);
            markModified(true);
            if (card->cellType() == core::NotebookCellType::Markdown &&
                card->isMarkdownRendered()) {
                card->setMarkdownRendered(true);
                renderMarkdownLatexAsync(card);
            }
        }
    }
}

void NotebookWidget::runSelectedCell(bool advanceToNext, bool insertBelow) {
    if (m_selectedIndex < 0 && !m_cards.isEmpty()) {
        selectCellIndex(0, false);
    }
    runCellIndex(m_selectedIndex, advanceToNext, insertBelow);
}

void NotebookWidget::runCellIndex(int index, bool advanceToNext, bool insertBelow) {
    if (index < 0 || index >= m_cards.size()) {
        return;
    }
    NotebookCellCard *card = m_cards.at(index);
    if (card->cellType() == core::NotebookCellType::Markdown) {
        card->setMarkdownRendered(true);
        renderMarkdownLatexAsync(card);
    } else {
        enqueueCellExecution(index);
    }

    if (insertBelow) {
        insertCellAt(index + 1, core::NotebookCellType::Code, QString(), true);
    } else if (advanceToNext) {
        if (index + 1 < m_cards.size()) {
            selectCellIndex(index + 1, true);
        } else {
            insertCellAt(index + 1, core::NotebookCellType::Code, QString(), true);
        }
    }
}

void NotebookWidget::runAllCells() {
    for (int i = 0; i < m_cards.size(); ++i) {
        NotebookCellCard *card = m_cards.at(i);
        if (card->cellType() == core::NotebookCellType::Markdown) {
            card->setMarkdownRendered(true);
            renderMarkdownLatexAsync(card);
        } else {
            enqueueCellExecution(i);
        }
    }
}

void NotebookWidget::enqueueCellExecution(int index) {
    if (index < 0 || index >= m_cards.size()) {
        return;
    }
    const QString cid = m_cards.at(index)->cellId();
    if (!m_execQueue.contains(cid) && m_activeExecCellId != cid) {
        m_execQueue.enqueue(cid);
    }
    startNextQueuedCell();
}

void NotebookWidget::startNextQueuedCell() {
    if (m_activeExecReqId != 0 || m_execQueue.isEmpty()) {
        updateKernelBadge();
        return;
    }
    if (!m_pythonBridge) {
        m_execQueue.clear();
        return;
    }

    const QString cid = m_execQueue.dequeue();
    NotebookCellCard *target = nullptr;
    for (auto *c : m_cards) {
        if (c->cellId() == cid) {
            target = c;
            break;
        }
    }
    if (!target) {
        startNextQueuedCell();
        return;
    }

    target->beginStreamingExecution();
    m_activeExecCellId = cid;

    QJsonObject params;
    params.insert(QStringLiteral("code"), target->source());
    params.insert(QStringLiteral("fg_hex"), palette().color(QPalette::Text).name(QColor::HexRgb));

    if (m_contextProvider) {
        const NotebookCircuitContext ctx = m_contextProvider();
        if (!ctx.circuitTitle.isEmpty()) {
            setLinkedCircuitTitle(ctx.circuitTitle);
        }
        if (!ctx.schematicJson.isEmpty()) {
            params.insert(QStringLiteral("schematic"), ctx.schematicJson);
        }
        if (!ctx.symbolPaths.isEmpty()) {
            QJsonArray sp;
            for (const QString &p : ctx.symbolPaths) {
                sp.append(p);
            }
            params.insert(QStringLiteral("symbol_paths"), sp);
        }
        if (!ctx.lastRawPath.isEmpty()) {
            params.insert(QStringLiteral("raw_path"), ctx.lastRawPath);
        }
        if (!ctx.ngspiceExecutable.isEmpty()) {
            params.insert(QStringLiteral("ngspice_path"), ctx.ngspiceExecutable);
        }
    }

    m_activeExecReqId = m_pythonBridge->sendRequest(QStringLiteral("exec_cell"), params);
    updateKernelBadge();
}

void NotebookWidget::interruptExecution() {
    m_execQueue.clear();
    if (m_pythonBridge) {
        if (m_activeKernelId.startsWith(QStringLiteral("jupyter:"))) {
            m_pythonBridge->sendRequest(QStringLiteral("interrupt_kernel"), {});
            emit statusMessageRequested(tr("Sent SIGINT interrupt to Jupyter ipykernel."));
            return;
        }
        m_pythonBridge->interrupt();
    }
    if (!m_activeExecCellId.isEmpty()) {
        for (auto *c : m_cards) {
            if (c->cellId() == m_activeExecCellId) {
                c->setRunning(false);
                break;
            }
        }
    }
    m_activeExecReqId = 0;
    m_activeExecCellId.clear();
    updateKernelBadge();
    emit statusMessageRequested(tr("Notebook execution interrupted."));
}

void NotebookWidget::exportToPythonScript() {
    const QString base = m_filePath.isEmpty()
                             ? QStringLiteral("notebook_export.py")
                             : QFileInfo(m_filePath).completeBaseName() + QStringLiteral(".py");
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Export Notebook to Python Script"), base,
        tr("Python Script (*.py);;All Files (*)"));
    if (path.isEmpty()) {
        return;
    }

    QString out;
    out += QStringLiteral("# Exported from Qucs-SE Jupyter Notebook\n\n");
    const core::NotebookDocument doc = collectDocument();
    for (const auto &cell : doc.cells) {
        if (cell.cellType == core::NotebookCellType::Markdown) {
            out += QStringLiteral("# %% [markdown]\n");
            for (const QString &line : cell.source.split(QLatin1Char('\n'))) {
                out += QStringLiteral("# %1\n").arg(line);
            }
            out += QLatin1Char('\n');
        } else {
            out += QStringLiteral("# %%\n");
            out += cell.source;
            if (!cell.source.endsWith(QLatin1Char('\n'))) {
                out += QLatin1Char('\n');
            }
            out += QLatin1Char('\n');
        }
    }

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        QMessageBox::warning(this, tr("Export Failed"),
                             tr("Could not write '%1': %2").arg(path, f.errorString()));
        return;
    }
    f.write(out.toUtf8());
    emit statusMessageRequested(tr("Exported Python script: %1").arg(QFileInfo(path).fileName()));
}

void NotebookWidget::refreshAvailableKernels() {
    if (!m_pythonBridge) {
        return;
    }
    m_pendingListKernelsReqId = m_pythonBridge->sendRequest(QStringLiteral("list_kernels"), {});
}

void NotebookWidget::onKernelSelectionChanged(int comboIndex) {
    if (!m_kernelCombo || comboIndex < 0 || !m_pythonBridge) {
        return;
    }
    const QString targetId = m_kernelCombo->itemData(comboIndex).toString();
    if (targetId.isEmpty() || targetId == m_activeKernelId) {
        return;
    }
    QJsonObject params;
    params.insert(QStringLiteral("kernel_id"), targetId);
    m_pendingSetKernelReqId = m_pythonBridge->sendRequest(QStringLiteral("set_kernel_mode"), params);
    if (m_kernelStatusLabel) {
        m_kernelStatusLabel->setText(tr("Switching kernel..."));
    }
}

void NotebookWidget::restartKernel() {
    m_execQueue.clear();
    m_activeExecReqId = 0;
    m_activeExecCellId.clear();
    for (auto *c : m_cards) {
        c->setRunning(false);
    }
    if (m_pythonBridge) {
        QJsonObject params;
        if (m_contextProvider) {
            const NotebookCircuitContext ctx = m_contextProvider();
            if (!ctx.schematicJson.isEmpty()) {
                params.insert(QStringLiteral("schematic"), ctx.schematicJson);
            }
            if (!ctx.symbolPaths.isEmpty()) {
                QJsonArray sp;
                for (const QString &p : ctx.symbolPaths) {
                    sp.append(p);
                }
                params.insert(QStringLiteral("symbol_paths"), sp);
            }
            if (!ctx.lastRawPath.isEmpty()) {
                params.insert(QStringLiteral("raw_path"), ctx.lastRawPath);
            }
            if (!ctx.ngspiceExecutable.isEmpty()) {
                params.insert(QStringLiteral("ngspice_path"), ctx.ngspiceExecutable);
            }
        }
        m_pendingResetReqId = m_pythonBridge->sendRequest(QStringLiteral("reset_kernel"), params);
    }
    updateKernelBadge();
    emit statusMessageRequested(tr("Python notebook kernel restarted."));
}

void NotebookWidget::clearAllOutputs() {
    for (auto *c : m_cards) {
        c->clearOutputs();
    }
    markModified(true);
    emit statusMessageRequested(tr("Cleared all notebook outputs."));
}

void NotebookWidget::onStreamEvent(quint64 requestId,
                                   const QString &eventType,
                                   const QJsonObject &payload) {
    if (requestId == 0 || requestId != m_activeExecReqId || eventType != QStringLiteral("stream")) {
        return;
    }
    for (auto *c : m_cards) {
        if (c->cellId() == m_activeExecCellId) {
            c->appendLiveStream(payload.value(QStringLiteral("name")).toString(),
                                payload.value(QStringLiteral("text")).toString());
            break;
        }
    }
}

void NotebookWidget::onBridgeResponse(quint64 requestId,
                                      const QJsonObject &result,
                                      const QString &error) {
    if (m_pendingMdSvgReqs.contains(requestId)) {
        const auto targetInfo = m_pendingMdSvgReqs.take(requestId);
        if (error.isEmpty() && result.value(QStringLiteral("ok")).toBool()) {
            const QString svg = result.value(QStringLiteral("svg")).toString();
            for (auto *c : m_cards) {
                if (c->cellId() == targetInfo.first) {
                    c->setMarkdownMathSvg(targetInfo.second, svg);
                    break;
                }
            }
        }
        return;
    }

    if (requestId == m_pendingListKernelsReqId && requestId != 0) {
        m_pendingListKernelsReqId = 0;
        if (error.isEmpty() && m_kernelCombo) {
            const QString active =
                result.value(QStringLiteral("active")).toString(QStringLiteral("builtin"));
            const bool prev = m_kernelCombo->blockSignals(true);
            m_kernelCombo->clear();
            for (const QJsonValue &kv : result.value(QStringLiteral("kernels")).toArray()) {
                const QJsonObject ko = kv.toObject();
                const QString kid = ko.value(QStringLiteral("id")).toString();
                const QString dname = ko.value(QStringLiteral("display_name")).toString(kid);
                if (!kid.isEmpty()) {
                    m_kernelCombo->addItem(dname, kid);
                }
            }
            if (m_kernelCombo->count() == 0) {
                m_kernelCombo->addItem(tr("qucsse_py (Built-in)"), QStringLiteral("builtin"));
            }
            const int idx = m_kernelCombo->findData(active);
            m_kernelCombo->setCurrentIndex(idx >= 0 ? idx : 0);
            m_activeKernelId = m_kernelCombo->currentData().toString();
            m_kernelCombo->blockSignals(prev);
            updateKernelBadge();
        }
        return;
    }

    if (requestId == m_pendingSetKernelReqId && requestId != 0) {
        m_pendingSetKernelReqId = 0;
        if (!error.isEmpty()) {
            QMessageBox::warning(this, tr("Kernel Switch Failed"), error);
            if (m_kernelCombo) {
                const bool prev = m_kernelCombo->blockSignals(true);
                const int idx = m_kernelCombo->findData(m_activeKernelId);
                m_kernelCombo->setCurrentIndex(idx >= 0 ? idx : 0);
                m_kernelCombo->blockSignals(prev);
            }
        } else {
            m_activeKernelId =
                result.value(QStringLiteral("active")).toString(QStringLiteral("builtin"));
            emit kernelChanged(m_activeKernelId);
            emit statusMessageRequested(tr("Active notebook kernel: %1").arg(m_activeKernelId));
        }
        updateKernelBadge();
        return;
    }

    if (requestId == m_pendingResetReqId && requestId != 0) {
        m_pendingResetReqId = 0;
        updateKernelBadge();
        return;
    }

    if (requestId == 0 || requestId != m_activeExecReqId) {
        return;
    }

    const QString finishedCid = m_activeExecCellId;
    m_activeExecReqId = 0;
    m_activeExecCellId.clear();

    NotebookCellCard *target = nullptr;
    for (auto *c : m_cards) {
        if (c->cellId() == finishedCid) {
            target = c;
            break;
        }
    }

    if (target) {
        QList<core::NotebookOutput> outputs;
        if (!error.isEmpty()) {
            core::NotebookOutput errOut;
            errOut.outputType = QStringLiteral("error");
            errOut.errorName = QStringLiteral("KernelError");
            errOut.errorValue = error;
            errOut.traceback = {error};
            outputs.push_back(std::move(errOut));
            target->setExecutionResult(-1, outputs);
        } else {
            const int execCount = result.value(QStringLiteral("execution_count")).toInt(-1);
            for (const QJsonValue &ov : result.value(QStringLiteral("outputs")).toArray()) {
                if (!ov.isObject()) {
                    continue;
                }
                const QJsonObject oo = ov.toObject();
                core::NotebookOutput o;
                o.outputType =
                    oo.value(QStringLiteral("output_type")).toString(QStringLiteral("stream"));
                if (o.outputType == QStringLiteral("stream")) {
                    o.streamName =
                        oo.value(QStringLiteral("name")).toString(QStringLiteral("stdout"));
                    o.text = oo.value(QStringLiteral("text")).toString();
                } else if (o.outputType == QStringLiteral("error")) {
                    o.errorName = oo.value(QStringLiteral("ename")).toString();
                    o.errorValue = oo.value(QStringLiteral("evalue")).toString();
                    for (const QJsonValue &tv : oo.value(QStringLiteral("traceback")).toArray()) {
                        o.traceback.push_back(tv.toString());
                    }
                } else {
                    const QJsonObject data = oo.value(QStringLiteral("data")).toObject();
                    for (auto it = data.constBegin(); it != data.constEnd(); ++it) {
                        o.mimeData.insert(it.key(), it.value().toString());
                    }
                    o.metadata = oo.value(QStringLiteral("metadata")).toObject();
                    o.executionCount = oo.value(QStringLiteral("execution_count")).toInt(-1);
                }
                outputs.push_back(std::move(o));
            }
            target->setExecutionResult(execCount, outputs);
            markModified(true);

            const QJsonArray actions = result.value(QStringLiteral("canvas_actions")).toArray();
            if (!actions.isEmpty()) {
                emit canvasActionsRequested(actions);
            }
        }
    }

    startNextQueuedCell();
}

void NotebookWidget::renderMarkdownLatexAsync(NotebookCellCard *card) {
    if (!card || !m_pythonBridge) {
        return;
    }
    const QStringList mathBlocks = NotebookCellCard::extractDisplayLatexBlocks(card->source());
    if (mathBlocks.isEmpty()) {
        return;
    }
    const QString fgHex = palette().color(QPalette::Text).name(QColor::HexRgb);
    for (int i = 0; i < mathBlocks.size(); ++i) {
        QJsonObject params;
        params.insert(QStringLiteral("tex"), mathBlocks.at(i));
        params.insert(QStringLiteral("is_math"), true);
        params.insert(QStringLiteral("fg_hex"), fgHex);
        const quint64 reqId = m_pythonBridge->sendRequest(QStringLiteral("render_svg"), params);
        m_pendingMdSvgReqs.insert(reqId, qMakePair(card->cellId(), i));
    }
}

bool NotebookWidget::eventFilter(QObject *watched, QEvent *event) {
    auto *card = dynamic_cast<NotebookCellCard *>(watched);
    if (card && event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(event);
        const int idx = indexOfCard(card);
        if (idx < 0) {
            return false;
        }
        const int key = ke->key();
        const Qt::KeyboardModifiers mods = ke->modifiers();

        // Jupyter Command-Mode shortcuts when focus is on the cell card (not inside editor)
        if ((key == Qt::Key_Return || key == Qt::Key_Enter) && mods == Qt::ShiftModifier) {
            runCellIndex(idx, true, false);
            return true;
        }
        if ((key == Qt::Key_Return || key == Qt::Key_Enter) && mods == Qt::ControlModifier) {
            runCellIndex(idx, false, false);
            return true;
        }
        if ((key == Qt::Key_Return || key == Qt::Key_Enter) && mods == Qt::NoModifier) {
            selectCellIndex(idx, true);
            return true;
        }
        if (mods == Qt::NoModifier) {
            if (key == Qt::Key_A) {
                insertCellAt(idx, core::NotebookCellType::Code);
                return true;
            }
            if (key == Qt::Key_B) {
                insertCellAt(idx + 1, core::NotebookCellType::Code);
                return true;
            }
            if (key == Qt::Key_M) {
                if (card->cellType() != core::NotebookCellType::Markdown) {
                    card->setCellType(core::NotebookCellType::Markdown);
                    markModified(true);
                }
                return true;
            }
            if (key == Qt::Key_Y) {
                if (card->cellType() != core::NotebookCellType::Code) {
                    card->setCellType(core::NotebookCellType::Code);
                    markModified(true);
                }
                return true;
            }
            if (key == Qt::Key_J || key == Qt::Key_Down) {
                selectCellIndex(idx + 1, false);
                if (m_selectedIndex >= 0) {
                    m_cards.at(m_selectedIndex)->setFocus();
                }
                return true;
            }
            if (key == Qt::Key_K || key == Qt::Key_Up) {
                selectCellIndex(idx - 1, false);
                if (m_selectedIndex >= 0) {
                    m_cards.at(m_selectedIndex)->setFocus();
                }
                return true;
            }
            if (key == Qt::Key_D) {
                const qint64 now = QDateTime::currentMSecsSinceEpoch();
                if (m_lastDPressCellId == card->cellId() && (now - m_lastDPressMs <= 600)) {
                    m_lastDPressMs = 0;
                    m_lastDPressCellId.clear();
                    deleteCell(idx);
                    if (m_selectedIndex >= 0) {
                        m_cards.at(m_selectedIndex)->setFocus();
                    }
                } else {
                    m_lastDPressMs = now;
                    m_lastDPressCellId = card->cellId();
                }
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void NotebookWidget::markModified(bool modified) {
    if (m_modified == modified) {
        return;
    }
    m_modified = modified;
    emit modifiedChanged(m_modified);
    emit titleChanged(displayTitle());
}

void NotebookWidget::updateKernelBadge() {
    if (!m_kernelStatusLabel) {
        return;
    }
    const QString shortName = m_activeKernelId.startsWith(QStringLiteral("jupyter:"))
                                  ? m_activeKernelId
                                  : QStringLiteral("qucsse_py");
    if (m_activeExecReqId != 0) {
        m_kernelStatusLabel->setText(tr("Busy (%1)...").arg(shortName));
    } else if (m_pythonBridge && m_pythonBridge->isRunning()) {
        m_kernelStatusLabel->setText(tr("Idle (%1)").arg(shortName));
    } else {
        m_kernelStatusLabel->setText(tr("Ready (%1)").arg(shortName));
    }
}

void NotebookWidget::updateLinkedBadge() {
    if (!m_linkedCircuitLabel) {
        return;
    }
    if (m_linkedCircuitTitle.isEmpty()) {
        m_linkedCircuitLabel->setText(tr("Circuit: (none)"));
    } else {
        m_linkedCircuitLabel->setText(tr("Circuit: %1").arg(m_linkedCircuitTitle));
    }
}

} // namespace qucsse::app
