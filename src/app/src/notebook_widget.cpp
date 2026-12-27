#include "notebook_widget.h"

#include "app_theme.h"
#include "scroll_fade_overlay.h"
#include "svg_preview_canvas.h"

#include "qucsse/core/notebook_serializer.h"
#include "qucsse/integrations/code_cell_editor.h"
#include "qucsse/integrations/python_bridge.h"
#include "qucsse/integrations/text_editor_host.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QTextBrowser>
#include <QTextDocument>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace qucsse::app {

namespace {

QString stripAnsiEscapes(const QString &text) {
    if (!text.contains(QChar(0x1b))) {
        return text;
    }
    static const QRegularExpression ansiRe(
        QStringLiteral("\\x1b(?:\\[[0-9;?]*[ -/]*[@-~]|\\][^\\x07\\x1b]*(?:\\x07|\\x1b\\\\))"));
    QString cleaned = text;
    cleaned.remove(ansiRe);
    return cleaned;
}

QString extractFirstDisplayLatex(const QString &markdown) {
    static const QRegularExpression blockMathRe(
        QStringLiteral("\\$\\$([\\s\\S]+?)\\$\\$"));
    const auto m = blockMathRe.match(markdown);
    if (m.hasMatch()) {
        return m.captured(1).trimmed();
    }
    return {};
}

QString stripDisplayLatexForMarkdown(const QString &markdown) {
    static const QRegularExpression blockMathRe(
        QStringLiteral("\\$\\$[\\s\\S]+?\\$\\$"));
    QString out = markdown;
    out.replace(blockMathRe, QString());
    return out.trimmed();
}

} // namespace

// =============================================================================
// NotebookCellCard: single Code or Markdown/LaTeX cell with rich outputs
// =============================================================================
class NotebookCellCard final : public QFrame {
public:
    explicit NotebookCellCard(const core::NotebookCell &cell, bool viMode, QWidget *parent = nullptr)
        : QFrame(parent), m_cellId(cell.id.isEmpty() ? core::NotebookCell::generateId() : cell.id),
          m_cellType(cell.cellType), m_executionCount(cell.executionCount),
          m_outputs(cell.outputs), m_metadata(cell.metadata) {
        setFrameShape(QFrame::StyledPanel);
        setFocusPolicy(Qt::StrongFocus);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);

        auto *root = new QVBoxLayout(this);
        root->setContentsMargins(6, 5, 6, 5);
        root->setSpacing(4);

        // Compact header bar
        auto *hdr = new QHBoxLayout();
        hdr->setContentsMargins(0, 0, 0, 0);
        hdr->setSpacing(4);

        m_execLabel = new QLabel(this);
        QFont ef = m_execLabel->font();
        ef.setBold(true);
        m_execLabel->setFont(ef);
        m_execLabel->setMinimumWidth(68);
        hdr->addWidget(m_execLabel);

        m_viStatusLabel = new QLabel(this);
        m_viStatusLabel->setVisible(false);
        hdr->addWidget(m_viStatusLabel);

        hdr->addStretch(1);

        auto makeBtn = [&](const QString &iconName, const QString &tip,
                           std::function<void()> cb) -> QToolButton * {
            auto *btn = new QToolButton(this);
            btn->setAutoRaise(true);
            btn->setIcon(AppTheme::icon(iconName));
            btn->setIconSize(QSize(14, 14));
            btn->setToolTip(tip);
            QObject::connect(btn, &QToolButton::clicked, this, [cb = std::move(cb)]() {
                if (cb) cb();
            });
            hdr->addWidget(btn);
            return btn;
        };

        m_runBtn = makeBtn(QStringLiteral("media-playback-start"),
                           QObject::tr("Run cell (Shift+Enter)"), [this]() {
                               if (onRunRequested) onRunRequested(false, false);
                           });
        makeBtn(QStringLiteral("go-up"), QObject::tr("Move cell up"), [this]() {
            if (onMoveRequested) onMoveRequested(-1);
        });
        makeBtn(QStringLiteral("go-down"), QObject::tr("Move cell down"), [this]() {
            if (onMoveRequested) onMoveRequested(+1);
        });
        makeBtn(QStringLiteral("kate"), QObject::tr("Open cell in full editor"), [this]() {
            if (onFullEditorRequested) onFullEditorRequested();
        });
        m_typeToggleBtn = makeBtn(QStringLiteral("code-context"),
                                  QObject::tr("Toggle Code / Markdown"), [this]() {
                                      if (onToggleTypeRequested) onToggleTypeRequested();
                                  });
        makeBtn(QStringLiteral("edit-delete"), QObject::tr("Delete cell"), [this]() {
            if (onDeleteRequested) onDeleteRequested();
        });

        root->addLayout(hdr);

        // Code / Markdown editor
        m_editor = new integrations::CodeCellEditor(this);
        m_editor->setPlainText(cell.source);
        m_editor->setLanguage(cell.cellType == core::NotebookCellType::Markdown
                                  ? QStringLiteral("Markdown")
                                  : QStringLiteral("Python"));
        m_editor->setLineNumbersVisible(cell.cellType == core::NotebookCellType::Code);
        m_editor->setViModeEnabled(viMode);
        QObject::connect(m_editor, &QPlainTextEdit::textChanged, this, [this]() {
            if (onContentChanged) onContentChanged();
        });
        QObject::connect(m_editor, &integrations::CodeCellEditor::cellFocused, this, [this]() {
            if (onSelected) onSelected();
        });
        QObject::connect(m_editor, &integrations::CodeCellEditor::runCellRequested, this,
                         [this](bool adv, bool ins) {
                             if (onRunRequested) onRunRequested(adv, ins);
                         });
        QObject::connect(m_editor, &integrations::CodeCellEditor::escapeToCommandModeRequested,
                         this, [this]() {
                             setFocus(Qt::OtherFocusReason);
                             if (onSelected) onSelected();
                         });
        QObject::connect(m_editor, &integrations::CodeCellEditor::viModeStatusChanged, this,
                         [this](const QString &st) {
                             m_viStatusLabel->setVisible(!st.isEmpty());
                             m_viStatusLabel->setText(QStringLiteral("[%1]").arg(st));
                         });
        root->addWidget(m_editor);

        // Rendered Markdown view (hidden while editing or for Code cells)
        m_mdPreviewContainer = new QWidget(this);
        auto *mdLay = new QVBoxLayout(m_mdPreviewContainer);
        mdLay->setContentsMargins(6, 4, 6, 4);
        mdLay->setSpacing(4);

        m_mdBrowser = new QTextBrowser(m_mdPreviewContainer);
        m_mdBrowser->setOpenExternalLinks(true);
        m_mdBrowser->setFrameShape(QFrame::NoFrame);
        m_mdBrowser->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_mdBrowser->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_mdBrowser->viewport()->installEventFilter(this);
        mdLay->addWidget(m_mdBrowser);

        m_mdMathSvg = new SvgPreviewCanvas(m_mdPreviewContainer);
        m_mdMathSvg->setVisible(false);
        m_mdMathSvg->setMaximumHeight(160);
        mdLay->addWidget(m_mdMathSvg);

        m_mdPreviewContainer->setVisible(false);
        root->addWidget(m_mdPreviewContainer);

        // Outputs container
        m_outputContainer = new QWidget(this);
        m_outputLayout = new QVBoxLayout(m_outputContainer);
        m_outputLayout->setContentsMargins(6, 4, 4, 2);
        m_outputLayout->setSpacing(4);
        m_outputContainer->setVisible(false);
        root->addWidget(m_outputContainer);

        updateHeaderVisuals();
        rebuildOutputsUi();
        if (m_cellType == core::NotebookCellType::Markdown && !cell.source.trimmed().isEmpty()) {
            setMarkdownRendered(true);
        }
        updateBorderStyle();
    }

    std::function<void()> onSelected;
    std::function<void()> onContentChanged;
    std::function<void(bool, bool)> onRunRequested;
    std::function<void(int)> onMoveRequested;
    std::function<void()> onDeleteRequested;
    std::function<void()> onToggleTypeRequested;
    std::function<void()> onFullEditorRequested;

    const QString &cellId() const { return m_cellId; }
    core::NotebookCellType cellType() const { return m_cellType; }
    integrations::CodeCellEditor *editor() const { return m_editor; }
    QString source() const { return m_editor->toPlainText(); }
    void setSource(const QString &src) { m_editor->setPlainText(src); }

    void setSelected(bool sel) {
        if (m_selected == sel) return;
        m_selected = sel;
        updateBorderStyle();
    }

    void setRunning(bool running) {
        m_running = running;
        updateHeaderVisuals();
    }

    void setViModeEnabled(bool enabled) {
        m_editor->setViModeEnabled(enabled);
        const QString st = m_editor->viModeStatusText();
        m_viStatusLabel->setVisible(!st.isEmpty());
        m_viStatusLabel->setText(st.isEmpty() ? QString() : QStringLiteral("[%1]").arg(st));
    }

    void setCellType(core::NotebookCellType type) {
        if (m_cellType == type) return;
        m_cellType = type;
        m_editor->setLanguage(type == core::NotebookCellType::Markdown ? QStringLiteral("Markdown")
                                                                       : QStringLiteral("Python"));
        m_editor->setLineNumbersVisible(type == core::NotebookCellType::Code);
        if (type == core::NotebookCellType::Code) {
            setMarkdownRendered(false);
        } else {
            clearOutputs();
        }
        updateHeaderVisuals();
    }

    bool isMarkdownRendered() const {
        return m_cellType == core::NotebookCellType::Markdown && m_mdPreviewContainer->isVisible();
    }

    void setMarkdownRendered(bool rendered) {
        if (m_cellType != core::NotebookCellType::Markdown) {
            m_mdPreviewContainer->setVisible(false);
            m_editor->setVisible(true);
            return;
        }
        if (rendered) {
            const QString raw = m_editor->toPlainText();
            const QString mathExpr = extractFirstDisplayLatex(raw);
            const QString mdBody = mathExpr.isEmpty() ? raw : stripDisplayLatexForMarkdown(raw);
            m_mdBrowser->setMarkdown(mdBody.isEmpty() ? QStringLiteral("*Empty markdown cell*")
                                                      : mdBody);
            m_mdBrowser->document()->setTextWidth(std::max(300, width() - 36));
            const int docH =
                std::clamp(qRound(m_mdBrowser->document()->size().height()) + 12, 28, 420);
            m_mdBrowser->setFixedHeight(docH);
            m_editor->setVisible(false);
            m_mdPreviewContainer->setVisible(true);
        } else {
            m_mdPreviewContainer->setVisible(false);
            m_editor->setVisible(true);
            m_editor->updateAutoHeight();
        }
    }

    void setMarkdownMathSvg(const QString &svgText) {
        if (svgText.trimmed().isEmpty()) {
            m_mdMathSvg->setVisible(false);
            return;
        }
        m_mdMathSvg->setSvgData(svgText.toUtf8());
        m_mdMathSvg->setVisible(true);
    }

    void beginStreamingExecution() {
        m_running = true;
        m_outputs.clear();
        m_liveStreamLabel = nullptr;
        rebuildOutputsUi();
        updateHeaderVisuals();
    }

    void appendLiveStream(const QString &streamName, const QString &text) {
        if (text.isEmpty()) return;
        m_outputContainer->setVisible(true);
        if (!m_liveStreamLabel) {
            m_liveStreamLabel = new QPlainTextEdit(m_outputContainer);
            m_liveStreamLabel->setReadOnly(true);
            m_liveStreamLabel->setFrameShape(QFrame::NoFrame);
            m_liveStreamLabel->setMaximumHeight(220);
            m_outputLayout->addWidget(m_liveStreamLabel);
        }
        Q_UNUSED(streamName);
        m_liveStreamLabel->moveCursor(QTextCursor::End);
        m_liveStreamLabel->insertPlainText(stripAnsiEscapes(text));
        const int lines = std::clamp(m_liveStreamLabel->blockCount(), 1, 14);
        m_liveStreamLabel->setFixedHeight(lines * std::max(14, fontMetrics().lineSpacing()) + 12);
    }

    void setExecutionResult(int executionCount, const QList<core::NotebookOutput> &outputs) {
        m_running = false;
        m_executionCount = executionCount;
        m_outputs = outputs;
        m_liveStreamLabel = nullptr;
        updateHeaderVisuals();
        rebuildOutputsUi();
    }

    void clearOutputs() {
        m_executionCount = -1;
        m_outputs.clear();
        m_liveStreamLabel = nullptr;
        updateHeaderVisuals();
        rebuildOutputsUi();
    }

    core::NotebookCell toModel() const {
        core::NotebookCell c;
        c.id = m_cellId;
        c.cellType = m_cellType;
        c.source = m_editor->toPlainText();
        c.executionCount = (m_cellType == core::NotebookCellType::Code) ? m_executionCount : -1;
        c.outputs = (m_cellType == core::NotebookCellType::Code) ? m_outputs : QList<core::NotebookOutput>{};
        c.metadata = m_metadata;
        return c;
    }

protected:
    void mousePressEvent(QMouseEvent *event) override {
        QFrame::mousePressEvent(event);
        if (onSelected) onSelected();
    }

    void mouseDoubleClickEvent(QMouseEvent *event) override {
        QFrame::mouseDoubleClickEvent(event);
        if (isMarkdownRendered()) {
            setMarkdownRendered(false);
            m_editor->setFocus();
        }
    }

    bool eventFilter(QObject *watched, QEvent *event) override {
        if (m_mdBrowser && watched == m_mdBrowser->viewport()) {
            if (event->type() == QEvent::MouseButtonPress) {
                if (onSelected) onSelected();
            } else if (event->type() == QEvent::MouseButtonDblClick) {
                setMarkdownRendered(false);
                m_editor->setFocus();
                return true;
            }
        }
        return QFrame::eventFilter(watched, event);
    }

    void changeEvent(QEvent *event) override {
        QFrame::changeEvent(event);
        if (event->type() == QEvent::PaletteChange ||
            event->type() == QEvent::ApplicationPaletteChange) {
            updateBorderStyle();
        }
    }

private:
    void updateHeaderVisuals() {
        if (m_cellType == core::NotebookCellType::Markdown) {
            m_execLabel->setText(QObject::tr("Markdown"));
            m_typeToggleBtn->setIcon(AppTheme::icon(QStringLiteral("document-edit")));
        } else {
            m_typeToggleBtn->setIcon(AppTheme::icon(QStringLiteral("code-context")));
            if (m_running) {
                m_execLabel->setText(QStringLiteral("In [*]:"));
            } else if (m_executionCount >= 0) {
                m_execLabel->setText(QStringLiteral("In [%1]:").arg(m_executionCount));
            } else {
                m_execLabel->setText(QStringLiteral("In [ ]:"));
            }
        }
    }

    void updateBorderStyle() {
        const QPalette pal = palette();
        const QColor border = m_selected ? pal.color(QPalette::Highlight) : pal.color(QPalette::Mid);
        const QColor bg = pal.color(QPalette::Window);
        setStyleSheet(
            QStringLiteral("NotebookCellCard { background-color: %1; border: 1px solid %2; "
                           "border-left: %3px solid %2; border-radius: 4px; }")
                .arg(bg.name(), border.name(), m_selected ? QStringLiteral("4") : QStringLiteral("1")));
    }

    void rebuildOutputsUi() {
        while (QLayoutItem *item = m_outputLayout->takeAt(0)) {
            if (QWidget *w = item->widget()) {
                w->deleteLater();
            }
            delete item;
        }
        m_liveStreamLabel = nullptr;

        if (m_outputs.isEmpty()) {
            m_outputContainer->setVisible(false);
            return;
        }
        m_outputContainer->setVisible(true);

        const QPalette pal = palette();
        const bool isDark = pal.color(QPalette::Base).lightness() < 128;

        for (const auto &out : m_outputs) {
            if (out.outputType == QStringLiteral("stream")) {
                auto *box = new QPlainTextEdit(m_outputContainer);
                box->setReadOnly(true);
                box->setFrameShape(QFrame::NoFrame);
                const QString cleanStream = stripAnsiEscapes(
                    out.text.endsWith(QLatin1Char('\n')) ? out.text.chopped(1) : out.text);
                box->setPlainText(cleanStream);
                const int lines = std::clamp(box->blockCount(), 1, 16);
                box->setFixedHeight(lines * std::max(14, fontMetrics().lineSpacing()) + 10);
                if (out.streamName == QStringLiteral("stderr")) {
                    const bool isWarning =
                        cleanStream.contains(QStringLiteral("Warning:"), Qt::CaseInsensitive);
                    const QColor bg = isWarning
                                          ? (isDark ? QColor(QStringLiteral("#38311f"))
                                                    : QColor(QStringLiteral("#fff8e1")))
                                          : (isDark ? QColor(QStringLiteral("#3a2224"))
                                                    : QColor(QStringLiteral("#fdecea")));
                    box->setStyleSheet(QStringLiteral("QPlainTextEdit { background: %1; }")
                                           .arg(bg.name()));
                }
                m_outputLayout->addWidget(box);
                continue;
            }

            if (out.outputType == QStringLiteral("error")) {
                auto *errBox = new QPlainTextEdit(m_outputContainer);
                errBox->setReadOnly(true);
                const QString rawErr = out.traceback.isEmpty()
                                           ? QStringLiteral("%1: %2").arg(out.errorName, out.errorValue)
                                           : out.traceback.join(QLatin1Char('\n'));
                errBox->setPlainText(stripAnsiEscapes(rawErr));
                const int lines = std::clamp(errBox->blockCount(), 2, 18);
                errBox->setFixedHeight(lines * std::max(14, fontMetrics().lineSpacing()) + 12);
                const QColor errBg = isDark ? QColor(QStringLiteral("#3b1f24"))
                                            : QColor(QStringLiteral("#fdecea"));
                const QColor errFg = isDark ? QColor(QStringLiteral("#ffb4b4"))
                                            : QColor(QStringLiteral("#8b1a1a"));
                errBox->setStyleSheet(
                    QStringLiteral("QPlainTextEdit { background: %1; color: %2; "
                                   "border: 1px solid #c0392b; border-radius: 3px; }")
                        .arg(errBg.name(), errFg.name()));
                m_outputLayout->addWidget(errBox);
                continue;
            }

            // display_data / execute_result MIME bundle
            bool renderedRich = false;

            if (out.mimeData.contains(QStringLiteral("image/png"))) {
                const QByteArray raw =
                    QByteArray::fromBase64(out.mimeData.value(QStringLiteral("image/png")).toLatin1());
                QPixmap pm;
                if (pm.loadFromData(raw, "PNG")) {
                    auto *imgLbl = new QLabel(m_outputContainer);
                    imgLbl->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
                    imgLbl->setContextMenuPolicy(Qt::CustomContextMenu);
                    QObject::connect(imgLbl, &QWidget::customContextMenuRequested, imgLbl,
                                     [imgLbl, raw, pm](const QPoint &pos) {
                                         QMenu menu(imgLbl);
                                         menu.addAction(QObject::tr("Copy Image"), [pm]() {
                                             if (auto *cb = QApplication::clipboard()) {
                                                 cb->setPixmap(pm);
                                             }
                                         });
                                         menu.addAction(QObject::tr("Save Image (.png)..."),
                                                        [imgLbl, raw]() {
                                                            const QString path =
                                                                QFileDialog::getSaveFileName(
                                                                    imgLbl,
                                                                    QObject::tr("Save Output Image"),
                                                                    QStringLiteral("figure.png"),
                                                                    QObject::tr("PNG Image (*.png)"));
                                                            if (!path.isEmpty()) {
                                                                QFile f(path);
                                                                if (f.open(QIODevice::WriteOnly |
                                                                           QIODevice::Truncate)) {
                                                                    f.write(raw);
                                                                }
                                                            }
                                                        });
                                         menu.exec(imgLbl->mapToGlobal(pos));
                                     });
                    QPixmap shown = (pm.width() > 760)
                                        ? pm.scaledToWidth(760, Qt::SmoothTransformation)
                                        : pm;
                    imgLbl->setPixmap(shown);
                    m_outputLayout->addWidget(imgLbl);
                    renderedRich = true;
                }
            }

            if (!renderedRich && out.mimeData.contains(QStringLiteral("image/svg+xml"))) {
                const QString svg = out.mimeData.value(QStringLiteral("image/svg+xml"));
                if (!svg.trimmed().isEmpty()) {
                    auto *svgView = new SvgPreviewCanvas(m_outputContainer);
                    svgView->setSvgData(svg.toUtf8());
                    m_outputLayout->addWidget(svgView);
                    renderedRich = true;
                }
            }

            if (!renderedRich && out.mimeData.contains(QStringLiteral("text/html"))) {
                const QString html = out.mimeData.value(QStringLiteral("text/html"));
                if (!html.trimmed().isEmpty()) {
                    auto *browser = new QTextBrowser(m_outputContainer);
                    browser->setOpenExternalLinks(true);
                    browser->setHtml(html);
                    browser->document()->setTextWidth(560);
                    const int h =
                        std::clamp(qRound(browser->document()->size().height()) + 16, 48, 280);
                    browser->setFixedHeight(h);
                    m_outputLayout->addWidget(browser);
                    renderedRich = true;
                }
            }

            if (!renderedRich) {
                const QString txt = out.mimeData.contains(QStringLiteral("text/latex"))
                                        ? out.mimeData.value(QStringLiteral("text/latex"))
                                        : out.mimeData.value(QStringLiteral("text/plain"));
                if (!txt.isEmpty()) {
                    auto *plain = new QPlainTextEdit(m_outputContainer);
                    plain->setReadOnly(true);
                    plain->setFrameShape(QFrame::NoFrame);
                    plain->setPlainText(txt);
                    const int lines = std::clamp(plain->blockCount(), 1, 12);
                    plain->setFixedHeight(lines * std::max(14, fontMetrics().lineSpacing()) + 10);
                    m_outputLayout->addWidget(plain);
                }
            }
        }
    }

    QString m_cellId;
    core::NotebookCellType m_cellType = core::NotebookCellType::Code;
    int m_executionCount = -1;
    QList<core::NotebookOutput> m_outputs;
    QJsonObject m_metadata;
    bool m_selected = false;
    bool m_running = false;

    QLabel *m_execLabel = nullptr;
    QLabel *m_viStatusLabel = nullptr;
    QToolButton *m_runBtn = nullptr;
    QToolButton *m_typeToggleBtn = nullptr;
    integrations::CodeCellEditor *m_editor = nullptr;
    QWidget *m_mdPreviewContainer = nullptr;
    QTextBrowser *m_mdBrowser = nullptr;
    SvgPreviewCanvas *m_mdMathSvg = nullptr;
    QWidget *m_outputContainer = nullptr;
    QVBoxLayout *m_outputLayout = nullptr;
    QPlainTextEdit *m_liveStreamLabel = nullptr;
};

// =============================================================================
// NotebookWidget
// =============================================================================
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

    m_toolbar->addAction(AppTheme::icon(QStringLiteral("document-new")), tr("New"), this,
                         [this]() { newNotebook(m_linkedCircuitTitle); });
    m_toolbar->addAction(AppTheme::icon(QStringLiteral("document-open")), tr("Open"), this,
                         [this]() {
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
                             const int idx = (m_selectedIndex >= 0) ? (m_selectedIndex + 1)
                                                                    : static_cast<int>(m_cards.size());
                             insertCellAt(idx, core::NotebookCellType::Code);
                         });
    m_toolbar->addAction(AppTheme::icon(QStringLiteral("document-edit")), tr("+ Markdown"), this,
                         [this]() {
                             const int idx = (m_selectedIndex >= 0) ? (m_selectedIndex + 1)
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

void NotebookWidget::setStripOutputsOnSave(bool strip) {
    m_stripOutputsOnSave = strip;
    if (m_stripToggleBtn && m_stripToggleBtn->isChecked() != strip) {
        m_stripToggleBtn->setChecked(strip);
    }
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
    m_document = doc;
    if (m_document.cells.isEmpty()) {
        core::NotebookCell blank;
        blank.id = core::NotebookCell::generateId();
        blank.cellType = core::NotebookCellType::Code;
        m_document.cells.push_back(std::move(blank));
    }
    rebuildCellCards();
    selectCellIndex(0, false);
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
        card->cellType() == core::NotebookCellType::Markdown ? QStringLiteral("LaTeX")
                                                             : QStringLiteral("Python"));
    fullEditor->setViModeEnabled(m_viMode);
    fullEditor->setText(card->source());
    lay->addWidget(fullEditor->widget(), 1);

    auto *btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(btns);

    if (dlg.exec() == QDialog::Accepted) {
        card->setSource(fullEditor->text());
        markModified(true);
        if (card->cellType() == core::NotebookCellType::Markdown && card->isMarkdownRendered()) {
            card->setMarkdownRendered(true);
            renderMarkdownLatexAsync(card);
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
            for (const QString &p : ctx.symbolPaths) sp.append(p);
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
        const QString cid = m_pendingMdSvgReqs.take(requestId);
        if (error.isEmpty() && result.value(QStringLiteral("ok")).toBool()) {
            const QString svg = result.value(QStringLiteral("svg")).toString();
            for (auto *c : m_cards) {
                if (c->cellId() == cid) {
                    c->setMarkdownMathSvg(svg);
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
                if (!ov.isObject()) continue;
                const QJsonObject oo = ov.toObject();
                core::NotebookOutput o;
                o.outputType = oo.value(QStringLiteral("output_type")).toString(QStringLiteral("stream"));
                if (o.outputType == QStringLiteral("stream")) {
                    o.streamName = oo.value(QStringLiteral("name")).toString(QStringLiteral("stdout"));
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
    const QString mathExpr = extractFirstDisplayLatex(card->source());
    if (mathExpr.isEmpty()) {
        card->setMarkdownMathSvg(QString());
        return;
    }
    QJsonObject params;
    params.insert(QStringLiteral("tex"), mathExpr);
    params.insert(QStringLiteral("is_math"), true);
    params.insert(QStringLiteral("fg_hex"), palette().color(QPalette::Text).name(QColor::HexRgb));
    const quint64 reqId = m_pythonBridge->sendRequest(QStringLiteral("render_svg"), params);
    m_pendingMdSvgReqs.insert(reqId, card->cellId());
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
                card->setCellType(core::NotebookCellType::Markdown);
                markModified(true);
                return true;
            }
            if (key == Qt::Key_Y) {
                card->setCellType(core::NotebookCellType::Code);
                markModified(true);
                return true;
            }
            if (key == Qt::Key_J || key == Qt::Key_Down) {
                selectCellIndex(idx + 1, false);
                if (m_selectedIndex >= 0) m_cards.at(m_selectedIndex)->setFocus();
                return true;
            }
            if (key == Qt::Key_K || key == Qt::Key_Up) {
                selectCellIndex(idx - 1, false);
                if (m_selectedIndex >= 0) m_cards.at(m_selectedIndex)->setFocus();
                return true;
            }
            if (key == Qt::Key_D) {
                const qint64 now = QDateTime::currentMSecsSinceEpoch();
                if (now - m_lastDPressMs <= 600) {
                    m_lastDPressMs = 0;
                    deleteCell(idx);
                    if (m_selectedIndex >= 0) m_cards.at(m_selectedIndex)->setFocus();
                } else {
                    m_lastDPressMs = now;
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
    if (!m_kernelStatusLabel) return;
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
    if (!m_linkedCircuitLabel) return;
    if (m_linkedCircuitTitle.isEmpty()) {
        m_linkedCircuitLabel->setText(tr("Circuit: (none)"));
    } else {
        m_linkedCircuitLabel->setText(tr("Circuit: %1").arg(m_linkedCircuitTitle));
    }
}

} // namespace qucsse::app
