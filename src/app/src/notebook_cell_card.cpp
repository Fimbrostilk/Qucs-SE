#include "notebook_cell_card.h"

#include "app_theme.h"
#include "svg_preview_canvas.h"

#include "qucsse/integrations/code_cell_editor.h"

#include <QApplication>
#include <QClipboard>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QTextBrowser>
#include <QTextDocument>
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

QColor blendColors(const QColor &base, const QColor &tint, qreal alpha) {
    const qreal a = std::clamp(alpha, 0.0, 1.0);
    return QColor::fromRgbF(base.redF() * (1.0 - a) + tint.redF() * a,
                            base.greenF() * (1.0 - a) + tint.greenF() * a,
                            base.blueF() * (1.0 - a) + tint.blueF() * a);
}

} // namespace

QStringList NotebookCellCard::extractDisplayLatexBlocks(const QString &markdown) {
    static const QRegularExpression blockMathRe(QStringLiteral("\\$\\$([\\s\\S]+?)\\$\\$"));
    QStringList blocks;
    auto it = blockMathRe.globalMatch(markdown);
    while (it.hasNext()) {
        const QString expr = it.next().captured(1).trimmed();
        if (!expr.isEmpty()) {
            blocks.push_back(expr);
        }
    }
    return blocks;
}

QString NotebookCellCard::stripDisplayLatexForMarkdown(const QString &markdown) {
    static const QRegularExpression blockMathRe(QStringLiteral("\\$\\$([\\s\\S]+?)\\$\\$"));
    QString out = markdown;
    out.replace(blockMathRe, QString());
    return out.trimmed();
}

NotebookCellCard::NotebookCellCard(const core::NotebookCell &cell, bool viMode, QWidget *parent)
    : QFrame(parent), m_cellId(cell.id.isEmpty() ? core::NotebookCell::generateId() : cell.id),
      m_cellType(cell.cellType), m_executionCount(cell.executionCount), m_outputs(cell.outputs),
      m_metadata(cell.metadata) {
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
        connect(btn, &QToolButton::clicked, this, [cb = std::move(cb)]() {
            if (cb) {
                cb();
            }
        });
        hdr->addWidget(btn);
        return btn;
    };

    m_runBtn = makeBtn(QStringLiteral("media-playback-start"), tr("Run cell (Shift+Enter)"),
                       [this]() {
                           if (onRunRequested) {
                               onRunRequested(false, false);
                           }
                       });
    m_upBtn = makeBtn(QStringLiteral("go-up"), tr("Move cell up"), [this]() {
        if (onMoveRequested) {
            onMoveRequested(-1);
        }
    });
    m_downBtn = makeBtn(QStringLiteral("go-down"), tr("Move cell down"), [this]() {
        if (onMoveRequested) {
            onMoveRequested(+1);
        }
    });
    m_fullEditBtn = makeBtn(QStringLiteral("kate"), tr("Open cell in full editor"), [this]() {
        if (onFullEditorRequested) {
            onFullEditorRequested();
        }
    });
    m_typeToggleBtn = makeBtn(QStringLiteral("code-context"), tr("Toggle Code / Markdown"),
                              [this]() {
                                  if (onToggleTypeRequested) {
                                      onToggleTypeRequested();
                                  }
                              });
    m_deleteBtn = makeBtn(QStringLiteral("edit-delete"), tr("Delete cell"), [this]() {
        if (onDeleteRequested) {
            onDeleteRequested();
        }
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
    connect(m_editor, &QPlainTextEdit::textChanged, this, [this]() {
        if (onContentChanged) {
            onContentChanged();
        }
    });
    connect(m_editor, &integrations::CodeCellEditor::cellFocused, this, [this]() {
        if (onSelected) {
            onSelected();
        }
    });
    connect(m_editor, &integrations::CodeCellEditor::runCellRequested, this,
            [this](bool adv, bool ins) {
                if (onRunRequested) {
                    onRunRequested(adv, ins);
                }
            });
    connect(m_editor, &integrations::CodeCellEditor::escapeToCommandModeRequested, this, [this]() {
        setFocus(Qt::OtherFocusReason);
        if (onSelected) {
            onSelected();
        }
    });
    connect(m_editor, &integrations::CodeCellEditor::viModeStatusChanged, this,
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

    m_mdMathContainer = new QWidget(m_mdPreviewContainer);
    m_mdMathLayout = new QVBoxLayout(m_mdMathContainer);
    m_mdMathLayout->setContentsMargins(0, 2, 0, 2);
    m_mdMathLayout->setSpacing(4);
    m_mdMathContainer->setVisible(false);
    mdLay->addWidget(m_mdMathContainer);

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

QString NotebookCellCard::source() const {
    return m_editor->toPlainText();
}

void NotebookCellCard::setSource(const QString &src) {
    m_editor->setPlainText(src);
}

void NotebookCellCard::setSelected(bool sel) {
    if (m_selected == sel) {
        return;
    }
    m_selected = sel;
    updateBorderStyle();
}

void NotebookCellCard::setRunning(bool running) {
    m_running = running;
    updateHeaderVisuals();
}

void NotebookCellCard::setViModeEnabled(bool enabled) {
    m_editor->setViModeEnabled(enabled);
    const QString st = m_editor->viModeStatusText();
    m_viStatusLabel->setVisible(!st.isEmpty());
    m_viStatusLabel->setText(st.isEmpty() ? QString() : QStringLiteral("[%1]").arg(st));
}

void NotebookCellCard::setCellType(core::NotebookCellType type) {
    if (m_cellType == type) {
        return;
    }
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

bool NotebookCellCard::isMarkdownRendered() const {
    return m_cellType == core::NotebookCellType::Markdown && m_mdPreviewContainer->isVisible();
}

void NotebookCellCard::setMarkdownRendered(bool rendered) {
    if (m_cellType != core::NotebookCellType::Markdown) {
        m_mdPreviewContainer->setVisible(false);
        m_editor->setVisible(true);
        return;
    }
    if (rendered) {
        const QString raw = m_editor->toPlainText();
        const QStringList mathBlocks = extractDisplayLatexBlocks(raw);
        const QString mdBody = mathBlocks.isEmpty() ? raw : stripDisplayLatexForMarkdown(raw);

        if (mdBody.isEmpty() && !mathBlocks.isEmpty()) {
            m_mdBrowser->setVisible(false);
        } else {
            m_mdBrowser->setVisible(true);
            m_mdBrowser->setMarkdown(mdBody.isEmpty() ? tr("*Empty markdown cell*") : mdBody);
            updateMarkdownBrowserHeight();
        }

        // Rebuild placeholder slots for every display math block
        for (auto *w : m_mdMathSvgs) {
            m_mdMathLayout->removeWidget(w);
            w->deleteLater();
        }
        m_mdMathSvgs.clear();
        for (int i = 0; i < mathBlocks.size(); ++i) {
            auto *svg = new SvgPreviewCanvas(m_mdMathContainer);
            svg->setMaxRenderHeight(180);
            svg->setVisible(false);
            m_mdMathLayout->addWidget(svg);
            m_mdMathSvgs.push_back(svg);
        }
        m_mdMathContainer->setVisible(false);

        m_editor->setVisible(false);
        m_mdPreviewContainer->setVisible(true);
    } else {
        m_mdPreviewContainer->setVisible(false);
        m_editor->setVisible(true);
        m_editor->updateAutoHeight();
    }
}

void NotebookCellCard::setMarkdownMathSvg(int index, const QString &svgText) {
    if (index < 0 || index >= m_mdMathSvgs.size()) {
        return;
    }
    SvgPreviewCanvas *target = m_mdMathSvgs.at(index);
    if (svgText.trimmed().isEmpty()) {
        target->setVisible(false);
    } else {
        target->setSvgData(svgText.toUtf8());
        target->setVisible(true);
    }
    bool anyVisible = false;
    for (const auto *w : m_mdMathSvgs) {
        if (w->isVisible()) {
            anyVisible = true;
            break;
        }
    }
    m_mdMathContainer->setVisible(anyVisible);
}

void NotebookCellCard::beginStreamingExecution() {
    m_running = true;
    m_outputs.clear();
    m_liveStreamLabel = nullptr;
    rebuildOutputsUi();
    updateHeaderVisuals();
}

void NotebookCellCard::appendLiveStream(const QString &streamName, const QString &text) {
    if (text.isEmpty()) {
        return;
    }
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

void NotebookCellCard::setExecutionResult(int executionCount,
                                          const QList<core::NotebookOutput> &outputs) {
    m_running = false;
    m_executionCount = executionCount;
    m_outputs = outputs;
    m_liveStreamLabel = nullptr;
    updateHeaderVisuals();
    rebuildOutputsUi();
}

void NotebookCellCard::clearOutputs() {
    m_executionCount = -1;
    m_outputs.clear();
    m_liveStreamLabel = nullptr;
    updateHeaderVisuals();
    rebuildOutputsUi();
}

core::NotebookCell NotebookCellCard::toModel() const {
    core::NotebookCell c;
    c.id = m_cellId;
    c.cellType = m_cellType;
    c.source = m_editor->toPlainText();
    c.executionCount = (m_cellType == core::NotebookCellType::Code) ? m_executionCount : -1;
    c.outputs =
        (m_cellType == core::NotebookCellType::Code) ? m_outputs : QList<core::NotebookOutput>{};
    c.metadata = m_metadata;
    return c;
}

void NotebookCellCard::mousePressEvent(QMouseEvent *event) {
    QFrame::mousePressEvent(event);
    if (onSelected) {
        onSelected();
    }
}

void NotebookCellCard::mouseDoubleClickEvent(QMouseEvent *event) {
    QFrame::mouseDoubleClickEvent(event);
    if (isMarkdownRendered()) {
        setMarkdownRendered(false);
        m_editor->setFocus();
    }
}

void NotebookCellCard::resizeEvent(QResizeEvent *event) {
    QFrame::resizeEvent(event);
    if (isMarkdownRendered() && m_mdBrowser && m_mdBrowser->isVisible()) {
        updateMarkdownBrowserHeight();
    }
}

bool NotebookCellCard::eventFilter(QObject *watched, QEvent *event) {
    if (m_mdBrowser && watched == m_mdBrowser->viewport()) {
        if (event->type() == QEvent::MouseButtonPress) {
            if (onSelected) {
                onSelected();
            }
        } else if (event->type() == QEvent::MouseButtonDblClick) {
            setMarkdownRendered(false);
            m_editor->setFocus();
            return true;
        }
    }
    return QFrame::eventFilter(watched, event);
}

void NotebookCellCard::changeEvent(QEvent *event) {
    QFrame::changeEvent(event);
    if (event && (event->type() == QEvent::PaletteChange ||
                  event->type() == QEvent::ApplicationPaletteChange ||
                  event->type() == QEvent::FontChange)) {
        updateBorderStyle();
        updateHeaderVisuals();
        if (!m_running && !m_outputs.isEmpty()) {
            rebuildOutputsUi();
        }
    }
}

void NotebookCellCard::updateMarkdownBrowserHeight() {
    if (!m_mdBrowser) {
        return;
    }
    const int availW = std::max(160, (m_mdBrowser->width() > 40 ? m_mdBrowser->width()
                                                                : (width() - 32)) -
                                         4);
    m_mdBrowser->document()->setTextWidth(availW);
    const int docH = std::clamp(qRound(m_mdBrowser->document()->size().height()) + 12, 28, 520);
    m_mdBrowser->setFixedHeight(docH);
}

void NotebookCellCard::updateHeaderVisuals() {
    if (m_runBtn) {
        m_runBtn->setIcon(AppTheme::icon(QStringLiteral("media-playback-start")));
    }
    if (m_upBtn) {
        m_upBtn->setIcon(AppTheme::icon(QStringLiteral("go-up")));
    }
    if (m_downBtn) {
        m_downBtn->setIcon(AppTheme::icon(QStringLiteral("go-down")));
    }
    if (m_fullEditBtn) {
        m_fullEditBtn->setIcon(AppTheme::icon(QStringLiteral("kate")));
    }
    if (m_deleteBtn) {
        m_deleteBtn->setIcon(AppTheme::icon(QStringLiteral("edit-delete")));
    }

    if (m_cellType == core::NotebookCellType::Markdown) {
        m_execLabel->setText(tr("Markdown"));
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

void NotebookCellCard::updateBorderStyle() {
    const QPalette pal = palette();
    const QColor border = m_selected ? pal.color(QPalette::Highlight) : pal.color(QPalette::Mid);
    const QColor bg = pal.color(QPalette::Window);
    setStyleSheet(
        QStringLiteral("NotebookCellCard { background-color: %1; border: 1px solid %2; "
                       "border-left: %3px solid %2; border-radius: 4px; }")
            .arg(bg.name(), border.name(),
                 m_selected ? QStringLiteral("4") : QStringLiteral("1")));
}

void NotebookCellCard::rebuildOutputsUi() {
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
    const QColor baseBg = pal.color(QPalette::Base);
    const QColor baseFg = pal.color(QPalette::Text);
    const bool isDark = baseBg.lightness() < 128;

    const QColor warnBg = blendColors(baseBg, QColor(217, 155, 38), isDark ? 0.18 : 0.16);
    const QColor stderrBg = blendColors(baseBg, QColor(204, 58, 58), isDark ? 0.22 : 0.13);
    const QColor errFg =
        blendColors(baseFg, isDark ? QColor(255, 165, 165) : QColor(145, 22, 22), 0.72);
    const QColor errBorder = blendColors(pal.color(QPalette::Mid), QColor(204, 58, 58), 0.65);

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
                const QColor bg = isWarning ? warnBg : stderrBg;
                box->setStyleSheet(
                    QStringLiteral("QPlainTextEdit { background: %1; }").arg(bg.name()));
            }
            m_outputLayout->addWidget(box);
            continue;
        }

        if (out.outputType == QStringLiteral("error")) {
            auto *errBox = new QPlainTextEdit(m_outputContainer);
            errBox->setReadOnly(true);
            const QString rawErr =
                out.traceback.isEmpty()
                    ? QStringLiteral("%1: %2").arg(out.errorName, out.errorValue)
                    : out.traceback.join(QLatin1Char('\n'));
            errBox->setPlainText(stripAnsiEscapes(rawErr));
            const int lines = std::clamp(errBox->blockCount(), 2, 18);
            errBox->setFixedHeight(lines * std::max(14, fontMetrics().lineSpacing()) + 12);
            errBox->setStyleSheet(
                QStringLiteral("QPlainTextEdit { background: %1; color: %2; "
                               "border: 1px solid %3; border-radius: 3px; }")
                    .arg(stderrBg.name(), errFg.name(), errBorder.name()));
            m_outputLayout->addWidget(errBox);
            continue;
        }

        // display_data / execute_result MIME bundle
        bool renderedRich = false;

        if (out.mimeData.contains(QStringLiteral("image/png"))) {
            const QByteArray raw = QByteArray::fromBase64(
                out.mimeData.value(QStringLiteral("image/png")).toLatin1());
            QPixmap pm;
            if (pm.loadFromData(raw, "PNG")) {
                auto *imgLbl = new QLabel(m_outputContainer);
                imgLbl->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
                imgLbl->setContextMenuPolicy(Qt::CustomContextMenu);
                connect(imgLbl, &QWidget::customContextMenuRequested, imgLbl,
                        [imgLbl, raw, pm](const QPoint &pos) {
                            QMenu menu(imgLbl);
                            menu.addAction(tr("Copy Image"), [pm]() {
                                if (auto *cb = QApplication::clipboard()) {
                                    cb->setPixmap(pm);
                                }
                            });
                            menu.addAction(tr("Save Image (.png)..."), [imgLbl, raw]() {
                                const QString path = QFileDialog::getSaveFileName(
                                    imgLbl, tr("Save Output Image"), QStringLiteral("figure.png"),
                                    tr("PNG Image (*.png)"));
                                if (!path.isEmpty()) {
                                    QFile f(path);
                                    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                                        f.write(raw);
                                    }
                                }
                            });
                            menu.exec(imgLbl->mapToGlobal(pos));
                        });
                QPixmap shown =
                    (pm.width() > 760) ? pm.scaledToWidth(760, Qt::SmoothTransformation) : pm;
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

} // namespace qucsse::app
