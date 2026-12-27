#include "qucsse/integrations/code_cell_editor.h"

#include "fallback_syntax_highlight_service.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QClipboard>
#include <QCompleter>
#include <QEvent>
#include <QFocusEvent>
#include <QKeyEvent>
#include <QPainter>
#include <QRegularExpression>
#include <QScrollBar>
#include <QStringListModel>
#include <QSyntaxHighlighter>
#include <QTextBlock>
#include <QTextCursor>
#include <QWheelEvent>

#include <algorithm>

namespace qucsse::integrations {

namespace {

class CellSyntaxHighlighter final : public QSyntaxHighlighter {
public:
    explicit CellSyntaxHighlighter(QTextDocument *doc, QWidget *paletteSource)
        : QSyntaxHighlighter(doc), m_paletteSource(paletteSource) {}

    void setLanguage(const QString &lang) {
        m_language = lang;
        rehighlight();
    }

protected:
    void highlightBlock(const QString &text) override {
        const QPalette pal = m_paletteSource ? m_paletteSource->palette() : QApplication::palette();
        const bool isDark = pal.color(QPalette::Base).lightness() < 128;

        if (m_language.compare(QStringLiteral("Markdown"), Qt::CaseInsensitive) == 0) {
            // Lightweight Markdown + inline LaTeX highlighting
            const QColor headingCol = isDark ? QColor(QStringLiteral("#61afef"))
                                             : QColor(QStringLiteral("#1565c0"));
            const QColor codeCol = isDark ? QColor(QStringLiteral("#98c379"))
                                          : QColor(QStringLiteral("#2e7d32"));
            const QColor mathCol = isDark ? QColor(QStringLiteral("#c678dd"))
                                          : QColor(QStringLiteral("#6a1b9a"));

            if (text.trimmed().startsWith(QLatin1Char('#'))) {
                QTextCharFormat f;
                f.setForeground(headingCol);
                f.setFontWeight(QFont::Bold);
                setFormat(0, static_cast<int>(text.size()), f);
                return;
            }
            static const QRegularExpression codeRe(QStringLiteral("`[^`]+`"));
            auto cit = codeRe.globalMatch(text);
            while (cit.hasNext()) {
                const auto m = cit.next();
                QTextCharFormat f;
                f.setForeground(codeCol);
                setFormat(static_cast<int>(m.capturedStart()),
                          static_cast<int>(m.capturedLength()), f);
            }
            static const QRegularExpression mathRe(QStringLiteral("\\$\\$[^$]+\\$\\$|\\$[^$]+\\$"));
            auto mit = mathRe.globalMatch(text);
            while (mit.hasNext()) {
                const auto m = mit.next();
                QTextCharFormat f;
                f.setForeground(mathCol);
                setFormat(static_cast<int>(m.capturedStart()),
                          static_cast<int>(m.capturedLength()), f);
            }
            return;
        }

        const QList<SyntaxSpan> spans =
            FallbackSyntaxHighlightService::highlightSingleLine(text, m_language, pal);
        for (const auto &sp : spans) {
            if (sp.start < 0 || sp.length <= 0 || sp.start >= text.size()) {
                continue;
            }
            const int len = std::min(sp.length, static_cast<int>(text.size()) - sp.start);
            QTextCharFormat fmt;
            fmt.setForeground(sp.color);
            if (sp.bold) fmt.setFontWeight(QFont::Bold);
            if (sp.italic) fmt.setFontItalic(true);
            setFormat(sp.start, len, fmt);
        }
    }

private:
    QWidget *m_paletteSource = nullptr;
    QString m_language = QStringLiteral("Python");
};

QStringList notebookCompletions() {
    return {
        QStringLiteral("sch"),
        QStringLiteral("sch.components"),
        QStringLiteral("sch.nets"),
        QStringLiteral("sch.title"),
        QStringLiteral("sim"),
        QStringLiteral("sim.ac"),
        QStringLiteral("sim.tran"),
        QStringLiteral("sim.dc"),
        QStringLiteral("sim.freq"),
        QStringLiteral("sim.time"),
        QStringLiteral("cct"),
        QStringLiteral("cct_sym"),
        QStringLiteral("run_sim("),
        QStringLiteral("run_sim(overrides={})"),
        QStringLiteral("set_param("),
        QStringLiteral("push_display("),
        QStringLiteral("push_table("),
        QStringLiteral("push_plot("),
        QStringLiteral("display("),
        QStringLiteral("show("),
        QStringLiteral("import numpy as np"),
        QStringLiteral("import matplotlib.pyplot as plt"),
        QStringLiteral("plt.figure("),
        QStringLiteral("plt.plot("),
        QStringLiteral("plt.semilogx("),
        QStringLiteral("plt.grid(True)"),
        QStringLiteral("plt.xlabel("),
        QStringLiteral("plt.ylabel("),
        QStringLiteral("plt.title("),
        QStringLiteral("plt.legend()"),
        QStringLiteral("plt.show()"),
        QStringLiteral("np.abs("),
        QStringLiteral("np.angle("),
        QStringLiteral("np.log10("),
        QStringLiteral("np.linspace("),
        QStringLiteral("np.logspace("),
        QStringLiteral("transfer("),
        QStringLiteral("thevenin("),
        QStringLiteral("impedance("),
        QStringLiteral("simplify()"),
    };
}

} // namespace

class CodeCellEditor::Gutter final : public QWidget {
public:
    explicit Gutter(CodeCellEditor *editor) : QWidget(editor), m_editor(editor) {}
    QSize sizeHint() const override { return QSize(m_editor->gutterWidth(), 0); }

protected:
    void paintEvent(QPaintEvent *event) override { m_editor->paintGutter(event); }

private:
    CodeCellEditor *m_editor = nullptr;
};

CodeCellEditor::CodeCellEditor(QWidget *parent)
    : QPlainTextEdit(parent),
      m_gutter(new Gutter(this)),
      m_highlighter(new CellSyntaxHighlighter(document(), this)) {
    setLineWrapMode(QPlainTextEdit::NoWrap);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    m_completionModel = new QStringListModel(notebookCompletions(), this);
    m_completer = new QCompleter(m_completionModel, this);
    m_completer->setWidget(this);
    m_completer->setCompletionMode(QCompleter::PopupCompletion);
    m_completer->setCaseSensitivity(Qt::CaseInsensitive);
    connect(m_completer, qOverload<const QString &>(&QCompleter::activated), this,
            &CodeCellEditor::insertCompletion);

    connect(this, &QPlainTextEdit::blockCountChanged, this, [this](int) {
        updateGutterWidth();
        updateAutoHeight();
    });
    connect(this, &QPlainTextEdit::updateRequest, this, &CodeCellEditor::updateGutter);
    connect(this, &QPlainTextEdit::cursorPositionChanged, this,
            &CodeCellEditor::refreshCurrentLineHighlight);
    connect(this, &QPlainTextEdit::textChanged, this, &CodeCellEditor::updateAutoHeight);

    const qreal spaceW = fontMetrics().horizontalAdvance(QLatin1Char(' '));
    setTabStopDistance(std::max<qreal>(8.0, spaceW * m_tabWidth));
    updateGutterWidth();
    updateAutoHeight();
}

void CodeCellEditor::setLanguage(const QString &language) {
    m_language = language;
    if (auto *hl = static_cast<CellSyntaxHighlighter *>(m_highlighter)) {
        hl->setLanguage(language);
    }
    setLineWrapMode(language.compare(QStringLiteral("Markdown"), Qt::CaseInsensitive) == 0
                        ? QPlainTextEdit::WidgetWidth
                        : QPlainTextEdit::NoWrap);
    updateAutoHeight();
}

void CodeCellEditor::setViModeEnabled(bool enabled) {
    if (m_viEnabled == enabled) {
        return;
    }
    m_viEnabled = enabled;
    m_viInsert = !enabled;
    m_viPendingOp = QChar();
    updateCursorAppearance();
    emit viModeStatusChanged(viModeStatusText());
}

QString CodeCellEditor::viModeStatusText() const {
    if (!m_viEnabled) {
        return {};
    }
    return m_viInsert ? QStringLiteral("INSERT") : QStringLiteral("NORMAL");
}

void CodeCellEditor::setLineNumbersVisible(bool visible) {
    m_showLineNumbers = visible;
    m_gutter->setVisible(visible);
    updateGutterWidth();
}

void CodeCellEditor::toggleLineComment() {
    const QString prefix =
        m_language.compare(QStringLiteral("Markdown"), Qt::CaseInsensitive) == 0
            ? QStringLiteral("> ")
            : FallbackSyntaxHighlightService::lineCommentPrefix(m_language);
    const QString trimmedPrefix = prefix.trimmed();

    QTextCursor cur = textCursor();
    const int startPos = std::min(cur.anchor(), cur.position());
    const int endPos = std::max(cur.anchor(), cur.position());
    QTextBlock startBlock = document()->findBlock(startPos);
    QTextBlock endBlock = document()->findBlock(endPos);
    if (endPos > startPos && endBlock.position() == endPos && endBlock.previous().isValid()) {
        endBlock = endBlock.previous();
    }

    bool allCommented = true;
    bool hasNonEmpty = false;
    for (QTextBlock b = startBlock; b.isValid(); b = b.next()) {
        if (!b.text().trimmed().isEmpty()) {
            hasNonEmpty = true;
            if (!b.text().trimmed().startsWith(trimmedPrefix)) {
                allCommented = false;
                break;
            }
        }
        if (b == endBlock) break;
    }
    if (!hasNonEmpty) allCommented = false;

    cur.beginEditBlock();
    for (QTextBlock b = startBlock; b.isValid(); b = b.next()) {
        const QString line = b.text();
        int indent = 0;
        while (indent < line.size() && line.at(indent).isSpace()) ++indent;
        QTextCursor lc(b);
        if (allCommented) {
            if (line.mid(indent).startsWith(prefix)) {
                lc.setPosition(b.position() + indent);
                lc.setPosition(b.position() + indent + static_cast<int>(prefix.size()),
                               QTextCursor::KeepAnchor);
                lc.removeSelectedText();
            } else if (line.mid(indent).startsWith(trimmedPrefix)) {
                lc.setPosition(b.position() + indent);
                lc.setPosition(b.position() + indent + static_cast<int>(trimmedPrefix.size()),
                               QTextCursor::KeepAnchor);
                lc.removeSelectedText();
            }
        } else {
            lc.setPosition(b.position() + indent);
            lc.insertText(prefix);
        }
        if (b == endBlock) break;
    }
    cur.endEditBlock();
}

void CodeCellEditor::updateAutoHeight() {
    const int lineH = std::max(14, fontMetrics().lineSpacing());
    const int lines = std::clamp(blockCount(), 2, 26);
    const int hScroll = (horizontalScrollBar() && horizontalScrollBar()->isVisible()) ? 14 : 0;
    const int targetH = lines * lineH + 14 + hScroll;
    if (minimumHeight() != targetH || maximumHeight() != targetH) {
        setFixedHeight(targetH);
        updateGeometry();
    }
}

QSize CodeCellEditor::sizeHint() const {
    const int lineH = std::max(14, fontMetrics().lineSpacing());
    const int lines = std::clamp(blockCount(), 2, 26);
    return QSize(480, lines * lineH + 14);
}

int CodeCellEditor::gutterWidth() const {
    if (!m_showLineNumbers) {
        return 0;
    }
    int digits = 2;
    int max = std::max(1, blockCount());
    while (max >= 100) {
        max /= 10;
        ++digits;
    }
    return 10 + fontMetrics().horizontalAdvance(QLatin1Char('9')) * digits;
}

void CodeCellEditor::paintGutter(QPaintEvent *event) {
    if (!m_showLineNumbers) {
        return;
    }
    QPainter painter(m_gutter);
    const QPalette pal = palette();
    painter.fillRect(event->rect(), pal.color(QPalette::Window));
    painter.setPen(pal.color(QPalette::Mid));
    painter.drawLine(m_gutter->width() - 1, event->rect().top(),
                     m_gutter->width() - 1, event->rect().bottom());

    const int curBlock = textCursor().blockNumber();
    QTextBlock block = firstVisibleBlock();
    int blockNum = block.blockNumber();
    int top = qRound(blockBoundingGeometry(block).translated(contentOffset()).top());
    int bottom = top + qRound(blockBoundingRect(block).height());

    while (block.isValid() && top <= event->rect().bottom()) {
        if (block.isVisible() && bottom >= event->rect().top()) {
            QFont f = font();
            f.setBold(blockNum == curBlock && hasFocus());
            painter.setFont(f);
            painter.setPen(blockNum == curBlock && hasFocus()
                               ? pal.color(QPalette::WindowText)
                               : pal.color(QPalette::PlaceholderText));
            painter.drawText(0, top, m_gutter->width() - 5, fontMetrics().height(),
                             Qt::AlignRight | Qt::AlignVCenter, QString::number(blockNum + 1));
        }
        block = block.next();
        top = bottom;
        bottom = top + qRound(blockBoundingRect(block).height());
        ++blockNum;
    }
}

void CodeCellEditor::updateGutterWidth() {
    setViewportMargins(gutterWidth(), 0, 0, 0);
}

void CodeCellEditor::updateGutter(const QRect &rect, int dy) {
    if (dy != 0) {
        m_gutter->scroll(0, dy);
    } else {
        m_gutter->update(0, rect.y(), m_gutter->width(), rect.height());
    }
    if (rect.contains(viewport()->rect())) {
        updateGutterWidth();
    }
}

void CodeCellEditor::updateCursorAppearance() {
    if (m_viEnabled && !m_viInsert) {
        setCursorWidth(std::max(7, fontMetrics().horizontalAdvance(QLatin1Char('0'))));
    } else {
        setCursorWidth(2);
    }
}

void CodeCellEditor::refreshCurrentLineHighlight() {
    QList<QTextEdit::ExtraSelection> extra;
    if (hasFocus() && !isReadOnly()) {
        const QPalette pal = palette();
        const bool isDark = pal.color(QPalette::Base).lightness() < 128;
        QTextEdit::ExtraSelection sel;
        QColor c = pal.color(QPalette::Highlight);
        c.setAlphaF(isDark ? 0.12 : 0.08);
        sel.format.setBackground(c);
        sel.format.setProperty(QTextFormat::FullWidthSelection, true);
        sel.cursor = textCursor();
        sel.cursor.clearSelection();
        extra.push_back(sel);
    }
    setExtraSelections(extra);
    m_gutter->update();
}

void CodeCellEditor::resizeEvent(QResizeEvent *event) {
    QPlainTextEdit::resizeEvent(event);
    const QRect cr = contentsRect();
    m_gutter->setGeometry(QRect(cr.left(), cr.top(), gutterWidth(), cr.height()));
}

void CodeCellEditor::changeEvent(QEvent *event) {
    QPlainTextEdit::changeEvent(event);
    if (event->type() == QEvent::PaletteChange ||
        event->type() == QEvent::ApplicationPaletteChange) {
        if (m_highlighter) m_highlighter->rehighlight();
        refreshCurrentLineHighlight();
        m_gutter->update();
    } else if (event->type() == QEvent::FontChange ||
               event->type() == QEvent::ApplicationFontChange) {
        const qreal spaceW = fontMetrics().horizontalAdvance(QLatin1Char(' '));
        setTabStopDistance(std::max<qreal>(8.0, spaceW * m_tabWidth));
        updateGutterWidth();
        updateAutoHeight();
        updateCursorAppearance();
    }
}

void CodeCellEditor::focusInEvent(QFocusEvent *event) {
    QPlainTextEdit::focusInEvent(event);
    refreshCurrentLineHighlight();
    emit cellFocused();
}

void CodeCellEditor::wheelEvent(QWheelEvent *event) {
    const QScrollBar *vsb = verticalScrollBar();
    if (!vsb || vsb->maximum() <= vsb->minimum()) {
        event->ignore();
        return;
    }
    QPlainTextEdit::wheelEvent(event);
}

void CodeCellEditor::keyPressEvent(QKeyEvent *event) {
    if (m_completer && m_completer->popup()->isVisible()) {
        switch (event->key()) {
        case Qt::Key_Enter:
        case Qt::Key_Return:
        case Qt::Key_Tab:
        case Qt::Key_Backtab:
            event->ignore();
            return;
        case Qt::Key_Escape:
            m_completer->popup()->hide();
            event->accept();
            return;
        default:
            break;
        }
    }

    const Qt::KeyboardModifiers mods = event->modifiers();
    const int key = event->key();

    // Jupyter cell execution shortcuts (always active)
    if (key == Qt::Key_Return || key == Qt::Key_Enter) {
        if (mods == Qt::ShiftModifier) {
            emit runCellRequested(true, false);
            event->accept();
            return;
        }
        if (mods == Qt::ControlModifier) {
            emit runCellRequested(false, false);
            event->accept();
            return;
        }
        if (mods == Qt::AltModifier) {
            emit runCellRequested(false, true);
            event->accept();
            return;
        }
    }

    if (mods == Qt::ControlModifier) {
        if (key == Qt::Key_Slash) {
            toggleLineComment();
            event->accept();
            return;
        }
        if (key == Qt::Key_Space &&
            m_language.compare(QStringLiteral("Python"), Qt::CaseInsensitive) == 0) {
            triggerCompleter(true);
            event->accept();
            return;
        }
    }

    // Harmonized Escape: VI Insert -> VI Normal; VI Normal (or VI off) -> Notebook Command mode
    if (key == Qt::Key_Escape) {
        if (m_viEnabled && m_viInsert) {
            m_viInsert = false;
            m_viPendingOp = QChar();
            QTextCursor c = textCursor();
            if (c.positionInBlock() > 0) {
                c.movePosition(QTextCursor::Left);
                setTextCursor(c);
            }
            updateCursorAppearance();
            emit viModeStatusChanged(viModeStatusText());
            event->accept();
            return;
        }
        emit escapeToCommandModeRequested();
        event->accept();
        return;
    }

    if (m_viEnabled && !m_viInsert) {
        if (handleViNonInsertKey(event)) {
            event->accept();
            return;
        }
    }

    if (key == Qt::Key_Tab && mods == Qt::NoModifier) {
        indentSelectionOrTab(true);
        event->accept();
        return;
    }
    if (key == Qt::Key_Backtab || (key == Qt::Key_Tab && mods == Qt::ShiftModifier)) {
        indentSelectionOrTab(false);
        event->accept();
        return;
    }
    if ((key == Qt::Key_Return || key == Qt::Key_Enter) && mods == Qt::NoModifier) {
        handleAutoIndentReturn();
        event->accept();
        return;
    }

    QPlainTextEdit::keyPressEvent(event);

    if (m_language.compare(QStringLiteral("Python"), Qt::CaseInsensitive) == 0 &&
        (!m_viEnabled || m_viInsert)) {
        const QString txt = event->text();
        if (!txt.isEmpty() && (txt.at(0).isLetterOrNumber() || txt == QStringLiteral("_") ||
                               txt == QStringLiteral("."))) {
            triggerCompleter(false);
        } else if (m_completer && m_completer->popup()->isVisible() &&
                   key != Qt::Key_Backspace) {
            m_completer->popup()->hide();
        }
    }
}

void CodeCellEditor::handleAutoIndentReturn() {
    QTextCursor c = textCursor();
    const QString line = c.block().text();
    QString indent;
    for (QChar ch : line) {
        if (ch == QLatin1Char(' ') || ch == QLatin1Char('\t')) {
            indent.append(ch);
        } else {
            break;
        }
    }
    if (line.left(c.positionInBlock()).trimmed().endsWith(QLatin1Char(':'))) {
        indent += QString(m_tabWidth, QLatin1Char(' '));
    }
    c.beginEditBlock();
    c.insertText(QLatin1Char('\n') + indent);
    c.endEditBlock();
    setTextCursor(c);
}

void CodeCellEditor::indentSelectionOrTab(bool indent) {
    QTextCursor cur = textCursor();
    const QString unit(m_tabWidth, QLatin1Char(' '));
    if (!cur.hasSelection()) {
        if (indent) {
            cur.insertText(unit);
        } else {
            unindentBlock(cur.block());
        }
        return;
    }
    const int startPos = std::min(cur.anchor(), cur.position());
    const int endPos = std::max(cur.anchor(), cur.position());
    QTextBlock sb = document()->findBlock(startPos);
    QTextBlock eb = document()->findBlock(endPos);
    if (endPos > startPos && eb.position() == endPos && eb.previous().isValid()) {
        eb = eb.previous();
    }
    cur.beginEditBlock();
    for (QTextBlock b = sb; b.isValid(); b = b.next()) {
        if (indent) {
            QTextCursor lc(b);
            lc.insertText(unit);
        } else {
            unindentBlock(b);
        }
        if (b == eb) break;
    }
    cur.endEditBlock();
}

void CodeCellEditor::unindentBlock(const QTextBlock &block) {
    const QString text = block.text();
    int remove = 0;
    while (remove < m_tabWidth && remove < text.size() && text.at(remove) == QLatin1Char(' ')) {
        ++remove;
    }
    if (remove == 0 && text.startsWith(QLatin1Char('\t'))) {
        remove = 1;
    }
    if (remove > 0) {
        QTextCursor lc(block);
        lc.setPosition(block.position());
        lc.setPosition(block.position() + remove, QTextCursor::KeepAnchor);
        lc.removeSelectedText();
    }
}

QString CodeCellEditor::completionPrefix() const {
    const QTextCursor c = textCursor();
    const QString line = c.block().text();
    int start = c.positionInBlock();
    while (start > 0) {
        const QChar ch = line.at(start - 1);
        if (ch.isLetterOrNumber() || ch == QLatin1Char('_') || ch == QLatin1Char('.')) {
            --start;
        } else {
            break;
        }
    }
    return line.mid(start, c.positionInBlock() - start);
}

void CodeCellEditor::triggerCompleter(bool forcePopup) {
    if (!m_completer) {
        return;
    }
    const QString prefix = completionPrefix();
    if (!forcePopup && prefix.size() < 2) {
        m_completer->popup()->hide();
        return;
    }
    m_completer->setCompletionPrefix(prefix);
    if (m_completer->completionCount() == 0) {
        m_completer->popup()->hide();
        return;
    }
    if (!forcePopup && m_completer->completionCount() == 1 &&
        m_completer->currentCompletion().compare(prefix, Qt::CaseInsensitive) == 0) {
        m_completer->popup()->hide();
        return;
    }
    m_completer->popup()->setCurrentIndex(m_completer->completionModel()->index(0, 0));
    QRect cr = cursorRect();
    cr.setWidth(200);
    m_completer->complete(cr);
}

void CodeCellEditor::insertCompletion(const QString &completion) {
    const QString prefix = completionPrefix();
    QTextCursor c = textCursor();
    c.beginEditBlock();
    c.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor, static_cast<int>(prefix.size()));
    c.insertText(completion);
    c.endEditBlock();
    setTextCursor(c);
}

bool CodeCellEditor::handleViNonInsertKey(QKeyEvent *event) {
    const Qt::KeyboardModifiers mods = event->modifiers();
    const int key = event->key();
    const QString t = event->text();

    if (mods == Qt::ControlModifier && key == Qt::Key_R) {
        redo();
        return true;
    }

    auto enterInsert = [this]() {
        m_viInsert = true;
        m_viPendingOp = QChar();
        updateCursorAppearance();
        emit viModeStatusChanged(viModeStatusText());
    };

    if (!m_viPendingOp.isNull()) {
        const QChar op = m_viPendingOp;
        m_viPendingOp = QChar();
        if (op == QLatin1Char('g') && t == QStringLiteral("g")) {
            QTextCursor c = textCursor();
            c.movePosition(QTextCursor::Start);
            setTextCursor(c);
            return true;
        }
        if (op == QLatin1Char('d') && t == QStringLiteral("d")) {
            QTextCursor c = textCursor();
            c.beginEditBlock();
            c.movePosition(QTextCursor::StartOfBlock);
            m_viRegister = c.block().text() + QLatin1Char('\n');
            m_viRegisterLinewise = true;
            if (c.block().next().isValid()) {
                c.movePosition(QTextCursor::NextBlock, QTextCursor::KeepAnchor);
            } else {
                c.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
            }
            c.removeSelectedText();
            c.endEditBlock();
            setTextCursor(c);
            return true;
        }
        if (op == QLatin1Char('y') && t == QStringLiteral("y")) {
            m_viRegister = textCursor().block().text() + QLatin1Char('\n');
            m_viRegisterLinewise = true;
            if (auto *cb = QApplication::clipboard()) {
                cb->setText(m_viRegister);
            }
            return true;
        }
        return true;
    }

    auto mv = [this](QTextCursor::MoveOperation op) {
        QTextCursor c = textCursor();
        c.movePosition(op);
        setTextCursor(c);
    };

    if (t == QStringLiteral("h") || key == Qt::Key_Left) { mv(QTextCursor::Left); return true; }
    if (t == QStringLiteral("l") || key == Qt::Key_Right) { mv(QTextCursor::Right); return true; }
    if (t == QStringLiteral("j") || key == Qt::Key_Down) { mv(QTextCursor::Down); return true; }
    if (t == QStringLiteral("k") || key == Qt::Key_Up) { mv(QTextCursor::Up); return true; }
    if (t == QStringLiteral("w")) { mv(QTextCursor::NextWord); return true; }
    if (t == QStringLiteral("b")) { mv(QTextCursor::PreviousWord); return true; }
    if (t == QStringLiteral("e")) { mv(QTextCursor::EndOfWord); return true; }
    if (t == QStringLiteral("0")) { mv(QTextCursor::StartOfBlock); return true; }
    if (t == QStringLiteral("$")) { mv(QTextCursor::EndOfBlock); return true; }
    if (t == QStringLiteral("G")) { mv(QTextCursor::End); mv(QTextCursor::StartOfBlock); return true; }

    if (t == QStringLiteral("d") || t == QStringLiteral("y") || t == QStringLiteral("g")) {
        m_viPendingOp = t.at(0);
        return true;
    }
    if (t == QStringLiteral("i")) { enterInsert(); return true; }
    if (t == QStringLiteral("a")) {
        QTextCursor c = textCursor();
        if (!c.atBlockEnd()) c.movePosition(QTextCursor::Right);
        setTextCursor(c);
        enterInsert();
        return true;
    }
    if (t == QStringLiteral("A")) { mv(QTextCursor::EndOfBlock); enterInsert(); return true; }
    if (t == QStringLiteral("I")) { mv(QTextCursor::StartOfBlock); enterInsert(); return true; }
    if (t == QStringLiteral("o")) {
        mv(QTextCursor::EndOfBlock);
        handleAutoIndentReturn();
        enterInsert();
        return true;
    }
    if (t == QStringLiteral("O")) {
        QTextCursor c = textCursor();
        c.beginEditBlock();
        c.movePosition(QTextCursor::StartOfBlock);
        const int pos = c.position();
        c.insertText(QStringLiteral("\n"));
        c.setPosition(pos);
        c.endEditBlock();
        setTextCursor(c);
        enterInsert();
        return true;
    }
    if (t == QStringLiteral("x")) {
        QTextCursor c = textCursor();
        if (!c.atBlockEnd()) c.deleteChar();
        setTextCursor(c);
        return true;
    }
    if (t == QStringLiteral("p")) {
        if (!m_viRegister.isEmpty()) {
            QTextCursor c = textCursor();
            c.beginEditBlock();
            if (m_viRegisterLinewise) {
                QString clean = m_viRegister;
                if (clean.endsWith(QLatin1Char('\n'))) clean.chop(1);
                c.movePosition(QTextCursor::EndOfBlock);
                c.insertText(QLatin1Char('\n') + clean);
                c.movePosition(QTextCursor::StartOfBlock);
            } else {
                if (!c.atBlockEnd()) c.movePosition(QTextCursor::Right);
                c.insertText(m_viRegister);
            }
            c.endEditBlock();
            setTextCursor(c);
        }
        return true;
    }
    if (t == QStringLiteral("u")) { undo(); return true; }

    if (mods == Qt::NoModifier || mods == Qt::ShiftModifier) {
        return true;
    }
    return false;
}

} // namespace qucsse::integrations
