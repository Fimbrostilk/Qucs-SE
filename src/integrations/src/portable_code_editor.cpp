#include "portable_code_editor.h"

#include "fallback_syntax_highlight_service.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QClipboard>
#include <QCompleter>
#include <QEvent>
#include <QFrame>
#include <QKeyEvent>
#include <QPainter>
#include <QScrollBar>
#include <QStringListModel>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextOption>

#include <algorithm>

namespace qucsse::integrations {

PortableCodeEditor::PortableCodeEditor(QWidget *parent)
    : QPlainTextEdit(parent),
      m_lineNumberArea(new LineNumberArea(this)),
      m_highlighter(new PortableSyntaxHighlighter(document(), this)) {
    setFrameShape(QFrame::NoFrame);

    m_completionModel = new QStringListModel(this);
    m_completer = new QCompleter(m_completionModel, this);
    m_completer->setWidget(this);
    m_completer->setCompletionMode(QCompleter::PopupCompletion);
    m_completer->setCaseSensitivity(Qt::CaseInsensitive);
    connect(m_completer, qOverload<const QString &>(&QCompleter::activated), this,
            &PortableCodeEditor::insertCompletion);

    connect(this, &QPlainTextEdit::blockCountChanged, this,
            &PortableCodeEditor::updateLineNumberAreaWidth);
    connect(this, &QPlainTextEdit::updateRequest, this, &PortableCodeEditor::updateLineNumberArea);
    connect(this, &QPlainTextEdit::cursorPositionChanged, this, [this]() {
        refreshExtraSelections();
        if (onStateChanged) {
            onStateChanged();
        }
    });

    setLanguage(QStringLiteral("SPICE"));
    applyConfig(PortableEditorConfig::load());
}

void PortableCodeEditor::applyConfig(const PortableEditorConfig &cfg) {
    m_config = cfg;
    setLineWrapMode(cfg.wordWrap ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap);

    QTextOption opt = document()->defaultTextOption();
    auto flags = opt.flags();
    if (cfg.showWhitespace) {
        flags |= QTextOption::ShowTabsAndSpaces;
    } else {
        flags &= ~QTextOption::ShowTabsAndSpaces;
    }
    opt.setFlags(flags);
    document()->setDefaultTextOption(opt);

    const qreal spaceW = fontMetrics().horizontalAdvance(QLatin1Char(' '));
    setTabStopDistance(std::max<qreal>(8.0, spaceW * cfg.tabWidth));

    m_lineNumberArea->setVisible(cfg.showLineNumbers);
    updateLineNumberAreaWidth(0);
    refreshExtraSelections();
    updateCursorAppearance();
    if (onStateChanged) {
        onStateChanged();
    }
}

void PortableCodeEditor::setLanguage(const QString &language) {
    const QString norm = FallbackSyntaxHighlightService::normalizeLanguage(language);
    m_language = norm;
    m_highlighter->setLanguage(norm);
    m_completionModel->setStringList(completionsForLanguage(norm, false));
    if (onStateChanged) {
        onStateChanged();
    }
}

void PortableCodeEditor::setViModeEnabled(bool enabled) {
    if (m_viEnabled == enabled) {
        return;
    }
    m_viEnabled = enabled;
    m_viMode = ViMode::Normal;
    m_pendingOp = QChar();
    m_pendingCount.clear();
    updateCursorAppearance();
    refreshExtraSelections();
    if (onStateChanged) {
        onStateChanged();
    }
}

QString PortableCodeEditor::viModeBadgeText() const {
    if (!m_viEnabled) {
        return {};
    }
    QString label;
    switch (m_viMode) {
    case ViMode::Normal: label = QStringLiteral("NORMAL"); break;
    case ViMode::Insert: label = QStringLiteral("INSERT"); break;
    case ViMode::Visual: label = QStringLiteral("VISUAL"); break;
    case ViMode::VisualLine: label = QStringLiteral("V-LINE"); break;
    }
    if (!m_pendingCount.isEmpty() || !m_pendingOp.isNull()) {
        label += QStringLiteral("  %1%2")
                     .arg(m_pendingCount, m_pendingOp.isNull() ? QString() : QString(m_pendingOp));
    }
    return label;
}

void PortableCodeEditor::setSearchHighlights(const QList<QTextEdit::ExtraSelection> &selections) {
    m_searchSelections = selections;
    refreshExtraSelections();
}

void PortableCodeEditor::clearSearchHighlights() {
    m_searchSelections.clear();
    refreshExtraSelections();
}

void PortableCodeEditor::toggleLineComment() {
    toggleLineCommentOnEdit(this, m_language);
}

int PortableCodeEditor::lineNumberAreaWidth() const {
    if (!m_config.showLineNumbers) {
        return 0;
    }
    int digits = 1;
    int max = std::max(1, blockCount());
    while (max >= 10) {
        max /= 10;
        ++digits;
    }
    digits = std::max(digits, 2);
    return 12 + fontMetrics().horizontalAdvance(QLatin1Char('9')) * digits;
}

void PortableCodeEditor::paintLineNumberArea(QPaintEvent *event) {
    if (!m_config.showLineNumbers) {
        return;
    }
    QPainter painter(m_lineNumberArea);
    const QPalette pal = palette();
    const QColor gutterBg = pal.color(QPalette::Window);
    const QColor borderCol = pal.color(QPalette::Mid);
    const QColor normalNum = pal.color(QPalette::PlaceholderText).isValid()
                                 ? pal.color(QPalette::PlaceholderText)
                                 : pal.color(QPalette::Mid);
    const QColor activeNum = pal.color(QPalette::WindowText);

    painter.fillRect(event->rect(), gutterBg);
    painter.setPen(borderCol);
    painter.drawLine(m_lineNumberArea->width() - 1, event->rect().top(),
                     m_lineNumberArea->width() - 1, event->rect().bottom());

    const int curBlockNum = textCursor().blockNumber();
    QTextBlock block = firstVisibleBlock();
    int blockNumber = block.blockNumber();
    int top = qRound(blockBoundingGeometry(block).translated(contentOffset()).top());
    int bottom = top + qRound(blockBoundingRect(block).height());

    while (block.isValid() && top <= event->rect().bottom()) {
        if (block.isVisible() && bottom >= event->rect().top()) {
            const bool isCurrent = (blockNumber == curBlockNum);
            QFont f = font();
            f.setBold(isCurrent);
            painter.setFont(f);
            painter.setPen(isCurrent ? activeNum : normalNum);
            painter.drawText(0, top, m_lineNumberArea->width() - 6, fontMetrics().height(),
                             Qt::AlignRight | Qt::AlignVCenter, QString::number(blockNumber + 1));
        }
        block = block.next();
        top = bottom;
        bottom = top + qRound(blockBoundingRect(block).height());
        ++blockNumber;
    }
}

void PortableCodeEditor::resizeEvent(QResizeEvent *event) {
    QPlainTextEdit::resizeEvent(event);
    const QRect cr = contentsRect();
    m_lineNumberArea->setGeometry(QRect(cr.left(), cr.top(), lineNumberAreaWidth(), cr.height()));
}

void PortableCodeEditor::changeEvent(QEvent *event) {
    QPlainTextEdit::changeEvent(event);
    if (event->type() == QEvent::PaletteChange ||
        event->type() == QEvent::ApplicationPaletteChange) {
        m_highlighter->rehighlight();
        refreshExtraSelections();
        m_lineNumberArea->update();
    } else if (event->type() == QEvent::FontChange ||
               event->type() == QEvent::ApplicationFontChange) {
        const qreal spaceW = fontMetrics().horizontalAdvance(QLatin1Char(' '));
        setTabStopDistance(std::max<qreal>(8.0, spaceW * m_config.tabWidth));
        updateLineNumberAreaWidth(0);
        updateCursorAppearance();
    }
}

void PortableCodeEditor::keyPressEvent(QKeyEvent *event) {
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
    if (mods == Qt::ControlModifier) {
        if (event->key() == Qt::Key_F) {
            if (onFindRequested) onFindRequested(false);
            event->accept();
            return;
        }
        if (event->key() == Qt::Key_H) {
            if (onFindRequested) onFindRequested(true);
            event->accept();
            return;
        }
        if (event->key() == Qt::Key_G) {
            if (onGoToLineRequested) onGoToLineRequested();
            event->accept();
            return;
        }
        if (event->key() == Qt::Key_Slash) {
            toggleLineComment();
            event->accept();
            return;
        }
        if (event->key() == Qt::Key_Space) {
            triggerCompleter(true);
            event->accept();
            return;
        }
    }

    if (m_viEnabled) {
        if (m_viMode == ViMode::Insert) {
            if (event->key() == Qt::Key_Escape ||
                (mods == Qt::ControlModifier && event->key() == Qt::Key_BracketLeft)) {
                m_viMode = ViMode::Normal;
                m_pendingOp = QChar();
                m_pendingCount.clear();
                QTextCursor c = textCursor();
                if (c.positionInBlock() > 0) {
                    c.movePosition(QTextCursor::Left);
                    setTextCursor(c);
                }
                updateCursorAppearance();
                if (onStateChanged) onStateChanged();
                event->accept();
                return;
            }
        } else if (handleViNonInsertKey(event)) {
            event->accept();
            return;
        }
    }

    if (event->key() == Qt::Key_Tab && mods == Qt::NoModifier) {
        indentSelectionOrTabOnEdit(this, true, m_config);
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Backtab ||
        (event->key() == Qt::Key_Tab && mods == Qt::ShiftModifier)) {
        indentSelectionOrTabOnEdit(this, false, m_config);
        event->accept();
        return;
    }
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) &&
        mods == Qt::NoModifier && m_config.autoIndent) {
        autoIndentReturnOnEdit(this, m_language, m_config);
        event->accept();
        return;
    }

    QPlainTextEdit::keyPressEvent(event);

    if (m_config.autoComplete && (!m_viEnabled || m_viMode == ViMode::Insert)) {
        const QString txt = event->text();
        if (!txt.isEmpty() &&
            (txt.at(0).isLetterOrNumber() || txt == QStringLiteral(".") ||
             txt == QStringLiteral("\\") || txt == QStringLiteral("_"))) {
            triggerCompleter(false);
        } else if (m_completer && m_completer->popup()->isVisible() &&
                   event->key() != Qt::Key_Backspace) {
            m_completer->popup()->hide();
        }
    }
}

void PortableCodeEditor::updateLineNumberAreaWidth(int /*newBlockCount*/) {
    setViewportMargins(lineNumberAreaWidth(), 0, 0, 0);
}

void PortableCodeEditor::updateLineNumberArea(const QRect &rect, int dy) {
    if (dy != 0) {
        m_lineNumberArea->scroll(0, dy);
    } else {
        m_lineNumberArea->update(0, rect.y(), m_lineNumberArea->width(), rect.height());
    }
    if (rect.contains(viewport()->rect())) {
        updateLineNumberAreaWidth(0);
    }
}

void PortableCodeEditor::updateCursorAppearance() {
    if (m_viEnabled && m_viMode != ViMode::Insert) {
        setCursorWidth(std::max(7, fontMetrics().horizontalAdvance(QLatin1Char('0'))));
    } else {
        setCursorWidth(2);
    }
}

void PortableCodeEditor::refreshExtraSelections() {
    QList<QTextEdit::ExtraSelection> extra;
    const QPalette pal = palette();
    const bool isDark = pal.color(QPalette::Base).lightness() < 128;

    if (m_config.highlightCurrentLine && !isReadOnly()) {
        QTextEdit::ExtraSelection sel;
        QColor lineColor = pal.color(QPalette::Highlight);
        lineColor.setAlphaF(isDark ? 0.13 : 0.09);
        sel.format.setBackground(lineColor);
        sel.format.setProperty(QTextFormat::FullWidthSelection, true);
        sel.cursor = textCursor();
        sel.cursor.clearSelection();
        extra.append(sel);
    }

    extra.append(m_searchSelections);

    if (m_config.highlightMatchingBrackets) {
        appendMatchingBracketSelections(this, pal, extra);
    }

    setExtraSelections(extra);
    m_lineNumberArea->update();
}

QString PortableCodeEditor::completionPrefixUnderCursor() const {
    const QTextCursor c = textCursor();
    const QString line = c.block().text();
    const int col = c.positionInBlock();
    int start = col;
    while (start > 0) {
        const QChar ch = line.at(start - 1);
        if (ch.isLetterOrNumber() || ch == QLatin1Char('_') || ch == QLatin1Char('.') ||
            ch == QLatin1Char('\\')) {
            --start;
        } else {
            break;
        }
    }
    return line.mid(start, col - start);
}

void PortableCodeEditor::triggerCompleter(bool forcePopup) {
    if (!m_completer) {
        return;
    }
    const QString prefix = completionPrefixUnderCursor();
    const int minLen = (prefix.startsWith(QLatin1Char('.')) ||
                        prefix.startsWith(QLatin1Char('\\')))
                           ? 1
                           : 2;
    if (!forcePopup && prefix.size() < minLen) {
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
    cr.setWidth(std::max(180, m_completer->popup()->sizeHintForColumn(0) +
                                  m_completer->popup()->verticalScrollBar()->sizeHint().width() +
                                  16));
    m_completer->complete(cr);
}

void PortableCodeEditor::insertCompletion(const QString &completion) {
    const QString prefix = completionPrefixUnderCursor();
    QTextCursor c = textCursor();
    c.beginEditBlock();
    c.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor, static_cast<int>(prefix.size()));
    c.insertText(completion);
    c.endEditBlock();
    setTextCursor(c);
}

int PortableCodeEditor::consumeCount() {
    const int n = m_pendingCount.isEmpty() ? 1 : std::clamp(m_pendingCount.toInt(), 1, 999);
    m_pendingCount.clear();
    return n;
}

void PortableCodeEditor::enterInsertMode() {
    m_viMode = ViMode::Insert;
    m_pendingOp = QChar();
    m_pendingCount.clear();
    updateCursorAppearance();
    if (onStateChanged) onStateChanged();
}

void PortableCodeEditor::enterNormalMode() {
    m_viMode = ViMode::Normal;
    m_pendingOp = QChar();
    m_pendingCount.clear();
    QTextCursor c = textCursor();
    c.clearSelection();
    setTextCursor(c);
    updateCursorAppearance();
    if (onStateChanged) onStateChanged();
}

void PortableCodeEditor::updateVisualLineSelection() {
    QTextCursor c = textCursor();
    const QTextBlock aBlk = document()->findBlock(m_visualAnchor);
    const QTextBlock cBlk = document()->findBlock(c.position());
    const QTextBlock first = (aBlk.blockNumber() <= cBlk.blockNumber()) ? aBlk : cBlk;
    const QTextBlock last = (aBlk.blockNumber() <= cBlk.blockNumber()) ? cBlk : aBlk;

    c.setPosition(first.position());
    c.setPosition(last.position() + std::max(0, last.length() - 1), QTextCursor::KeepAnchor);
    setTextCursor(c);
}

void PortableCodeEditor::yankText(const QString &txt, bool linewise) {
    m_viRegister = txt;
    m_viRegisterLinewise = linewise;
    if (QClipboard *cb = QApplication::clipboard()) {
        cb->setText(txt);
    }
}

void PortableCodeEditor::deleteLines(int count, bool intoInsert) {
    QString yanked;
    deleteLinesOnEdit(this, count, intoInsert, yanked);
    yankText(yanked, true);
    if (intoInsert) {
        enterInsertMode();
    }
}

void PortableCodeEditor::yankLines(int count) {
    QTextBlock b = textCursor().block();
    QStringList yanked;
    for (int i = 0; i < count && b.isValid(); ++i) {
        yanked << b.text();
        b = b.next();
    }
    yankText(yanked.join(QLatin1Char('\n')) + QLatin1Char('\n'), true);
    if (onStatusMessage) {
        onStatusMessage(QObject::tr("Yanked %1 line(s)").arg(yanked.size()));
    }
}

void PortableCodeEditor::pasteRegister(bool after) {
    QString txt = m_viRegister;
    if (txt.isEmpty()) {
        if (const QClipboard *cb = QApplication::clipboard()) {
            txt = cb->text();
        }
    }
    if (txt.isEmpty()) {
        return;
    }
    QTextCursor c = textCursor();
    c.beginEditBlock();
    if (m_viRegisterLinewise) {
        QString clean = txt;
        if (clean.endsWith(QLatin1Char('\n'))) {
            clean.chop(1);
        }
        if (after) {
            c.movePosition(QTextCursor::EndOfBlock);
            c.insertText(QLatin1Char('\n') + clean);
            c.movePosition(QTextCursor::StartOfBlock);
        } else {
            c.movePosition(QTextCursor::StartOfBlock);
            const int startPos = c.position();
            c.insertText(clean + QLatin1Char('\n'));
            c.setPosition(startPos);
        }
    } else {
        if (after && !c.atBlockEnd()) {
            c.movePosition(QTextCursor::Right);
        }
        c.insertText(txt);
    }
    c.endEditBlock();
    setTextCursor(c);
}

bool PortableCodeEditor::handleViNonInsertKey(QKeyEvent *event) {
    const Qt::KeyboardModifiers mods = event->modifiers();
    const int key = event->key();
    const QString text = event->text();

    if (mods == Qt::ControlModifier && key == Qt::Key_R) {
        redo();
        return true;
    }
    if (key == Qt::Key_Escape) {
        enterNormalMode();
        return true;
    }

    if (m_pendingOp == QLatin1Char('r')) {
        m_pendingOp = QChar();
        if (!text.isEmpty() && text.at(0).isPrint()) {
            QTextCursor c = textCursor();
            if (!c.atBlockEnd()) {
                c.beginEditBlock();
                c.movePosition(QTextCursor::Right, QTextCursor::KeepAnchor);
                c.insertText(text.left(1));
                c.movePosition(QTextCursor::Left);
                c.endEditBlock();
                setTextCursor(c);
            }
        }
        if (onStateChanged) onStateChanged();
        return true;
    }

    if (mods == Qt::NoModifier && text.size() == 1 && text.at(0).isDigit()) {
        if (text.at(0) != QLatin1Char('0') || !m_pendingCount.isEmpty()) {
            m_pendingCount.append(text.at(0));
            if (onStateChanged) onStateChanged();
            return true;
        }
    }

    if (text == QStringLiteral(":") || text == QStringLiteral("/")) {
        m_pendingOp = QChar();
        m_pendingCount.clear();
        if (onViCommandRequested) {
            onViCommandRequested(text.at(0));
        }
        return true;
    }

    const bool visual = (m_viMode == ViMode::Visual || m_viMode == ViMode::VisualLine);
    const QTextCursor::MoveMode moveMode =
        (m_viMode == ViMode::Visual) ? QTextCursor::KeepAnchor : QTextCursor::MoveAnchor;

    if (!m_pendingOp.isNull()) {
        const QChar op = m_pendingOp;
        m_pendingOp = QChar();
        const int count = consumeCount();

        if (op == QLatin1Char('g') && text == QStringLiteral("g")) {
            QTextCursor c = textCursor();
            c.movePosition(QTextCursor::Start, moveMode);
            if (count > 1) {
                c.movePosition(QTextCursor::Down, moveMode, count - 1);
            }
            setTextCursor(c);
            if (m_viMode == ViMode::VisualLine) updateVisualLineSelection();
            if (onStateChanged) onStateChanged();
            return true;
        }
        if (op == QLatin1Char('d')) {
            if (text == QStringLiteral("d")) {
                deleteLines(count, false);
            } else if (text == QStringLiteral("w")) {
                QTextCursor c = textCursor();
                c.movePosition(QTextCursor::NextWord, QTextCursor::KeepAnchor, count);
                yankText(c.selectedText(), false);
                c.removeSelectedText();
                setTextCursor(c);
            } else if (text == QStringLiteral("$")) {
                QTextCursor c = textCursor();
                c.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
                yankText(c.selectedText(), false);
                c.removeSelectedText();
                setTextCursor(c);
            }
            if (onStateChanged) onStateChanged();
            return true;
        }
        if (op == QLatin1Char('c')) {
            if (text == QStringLiteral("c")) {
                deleteLines(count, true);
            } else if (text == QStringLiteral("w")) {
                QTextCursor c = textCursor();
                c.movePosition(QTextCursor::NextWord, QTextCursor::KeepAnchor, count);
                yankText(c.selectedText(), false);
                c.removeSelectedText();
                setTextCursor(c);
                enterInsertMode();
            } else if (text == QStringLiteral("$")) {
                QTextCursor c = textCursor();
                c.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
                yankText(c.selectedText(), false);
                c.removeSelectedText();
                setTextCursor(c);
                enterInsertMode();
            }
            if (onStateChanged) onStateChanged();
            return true;
        }
        if (op == QLatin1Char('y')) {
            if (text == QStringLiteral("y")) {
                yankLines(count);
            } else if (text == QStringLiteral("w")) {
                QTextCursor c = textCursor();
                c.movePosition(QTextCursor::NextWord, QTextCursor::KeepAnchor, count);
                yankText(c.selectedText(), false);
            } else if (text == QStringLiteral("$")) {
                QTextCursor c = textCursor();
                c.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
                yankText(c.selectedText(), false);
            }
            if (onStateChanged) onStateChanged();
            return true;
        }
        if (op == QLatin1Char('>') && text == QStringLiteral(">")) {
            QTextCursor c = textCursor();
            c.beginEditBlock();
            QTextBlock b = c.block();
            for (int i = 0; i < count && b.isValid(); ++i) {
                QTextCursor lc(b);
                lc.insertText(m_config.indentUnit());
                b = b.next();
            }
            c.endEditBlock();
            if (onStateChanged) onStateChanged();
            return true;
        }
        if (op == QLatin1Char('<') && text == QStringLiteral("<")) {
            QTextCursor c = textCursor();
            c.beginEditBlock();
            QTextBlock b = c.block();
            for (int i = 0; i < count && b.isValid(); ++i) {
                unindentBlock(b, m_config.tabWidth);
                b = b.next();
            }
            c.endEditBlock();
            if (onStateChanged) onStateChanged();
            return true;
        }
        if (onStateChanged) onStateChanged();
        return true;
    }

    if (visual) {
        if (text == QStringLiteral("d") || text == QStringLiteral("x")) {
            QTextCursor c = textCursor();
            yankText(c.selectedText(), m_viMode == ViMode::VisualLine);
            c.removeSelectedText();
            setTextCursor(c);
            enterNormalMode();
            return true;
        }
        if (text == QStringLiteral("y")) {
            yankText(textCursor().selectedText(), m_viMode == ViMode::VisualLine);
            enterNormalMode();
            return true;
        }
        if (text == QStringLiteral("c")) {
            QTextCursor c = textCursor();
            yankText(c.selectedText(), m_viMode == ViMode::VisualLine);
            c.removeSelectedText();
            setTextCursor(c);
            enterInsertMode();
            return true;
        }
        if (text == QStringLiteral(">")) {
            indentSelectionOrTabOnEdit(this, true, m_config);
            enterNormalMode();
            return true;
        }
        if (text == QStringLiteral("<")) {
            indentSelectionOrTabOnEdit(this, false, m_config);
            enterNormalMode();
            return true;
        }
    }

    auto move = [&](QTextCursor::MoveOperation op) {
        const int count = consumeCount();
        QTextCursor c = textCursor();
        c.movePosition(op, moveMode, count);
        setTextCursor(c);
        if (m_viMode == ViMode::VisualLine) {
            updateVisualLineSelection();
        }
    };

    if (text == QStringLiteral("h") || key == Qt::Key_Left) { move(QTextCursor::Left); return true; }
    if (text == QStringLiteral("l") || key == Qt::Key_Right) { move(QTextCursor::Right); return true; }
    if (text == QStringLiteral("j") || key == Qt::Key_Down) { move(QTextCursor::Down); return true; }
    if (text == QStringLiteral("k") || key == Qt::Key_Up) { move(QTextCursor::Up); return true; }
    if (text == QStringLiteral("w")) { move(QTextCursor::NextWord); return true; }
    if (text == QStringLiteral("b")) { move(QTextCursor::PreviousWord); return true; }
    if (text == QStringLiteral("e")) { move(QTextCursor::EndOfWord); return true; }
    if (text == QStringLiteral("0")) {
        QTextCursor c = textCursor();
        c.movePosition(QTextCursor::StartOfBlock, moveMode);
        setTextCursor(c);
        return true;
    }
    if (text == QStringLiteral("^")) {
        QTextCursor c = textCursor();
        const QString line = c.block().text();
        int idx = 0;
        while (idx < line.size() && line.at(idx).isSpace()) ++idx;
        c.setPosition(c.block().position() + idx, moveMode);
        setTextCursor(c);
        return true;
    }
    if (text == QStringLiteral("$")) {
        QTextCursor c = textCursor();
        c.movePosition(QTextCursor::EndOfBlock, moveMode);
        setTextCursor(c);
        return true;
    }
    if (text == QStringLiteral("G")) {
        const bool hasCount = !m_pendingCount.isEmpty();
        const int count = consumeCount();
        QTextCursor c = textCursor();
        if (hasCount) {
            QTextBlock target = document()->findBlockByNumber(std::max(0, count - 1));
            c.setPosition(target.isValid() ? target.position() : document()->characterCount() - 1,
                          moveMode);
        } else {
            c.movePosition(QTextCursor::End, moveMode);
            c.movePosition(QTextCursor::StartOfBlock, moveMode);
        }
        setTextCursor(c);
        if (m_viMode == ViMode::VisualLine) updateVisualLineSelection();
        return true;
    }
    if (text == QStringLiteral("%")) {
        const int other = findMatchingBracketPos(toPlainText(), textCursor().position());
        if (other >= 0) {
            QTextCursor c = textCursor();
            c.setPosition(other, moveMode);
            setTextCursor(c);
        }
        return true;
    }
    if (text == QStringLiteral("n")) { if (onRepeatSearch) onRepeatSearch(true); return true; }
    if (text == QStringLiteral("N")) { if (onRepeatSearch) onRepeatSearch(false); return true; }

    if (text == QStringLiteral("v")) {
        m_viMode = (m_viMode == ViMode::Visual) ? ViMode::Normal : ViMode::Visual;
        m_visualAnchor = textCursor().position();
        if (m_viMode == ViMode::Normal) {
            enterNormalMode();
        } else {
            updateCursorAppearance();
            if (onStateChanged) onStateChanged();
        }
        return true;
    }
    if (text == QStringLiteral("V")) {
        if (m_viMode == ViMode::VisualLine) {
            enterNormalMode();
        } else {
            m_viMode = ViMode::VisualLine;
            m_visualAnchor = textCursor().position();
            updateVisualLineSelection();
            updateCursorAppearance();
            if (onStateChanged) onStateChanged();
        }
        return true;
    }

    if (text == QStringLiteral("d") || text == QStringLiteral("c") ||
        text == QStringLiteral("y") || text == QStringLiteral("g") ||
        text == QStringLiteral(">") || text == QStringLiteral("<") ||
        text == QStringLiteral("r")) {
        m_pendingOp = text.at(0);
        if (onStateChanged) onStateChanged();
        return true;
    }

    if (text == QStringLiteral("i")) { enterInsertMode(); return true; }
    if (text == QStringLiteral("I")) {
        QTextCursor c = textCursor();
        const QString line = c.block().text();
        int idx = 0;
        while (idx < line.size() && line.at(idx).isSpace()) ++idx;
        c.setPosition(c.block().position() + idx);
        setTextCursor(c);
        enterInsertMode();
        return true;
    }
    if (text == QStringLiteral("a")) {
        QTextCursor c = textCursor();
        if (!c.atBlockEnd()) c.movePosition(QTextCursor::Right);
        setTextCursor(c);
        enterInsertMode();
        return true;
    }
    if (text == QStringLiteral("A")) {
        QTextCursor c = textCursor();
        c.movePosition(QTextCursor::EndOfBlock);
        setTextCursor(c);
        enterInsertMode();
        return true;
    }
    if (text == QStringLiteral("o")) {
        QTextCursor c = textCursor();
        c.movePosition(QTextCursor::EndOfBlock);
        setTextCursor(c);
        if (m_config.autoIndent) {
            autoIndentReturnOnEdit(this, m_language, m_config);
        } else {
            c.insertText(QStringLiteral("\n"));
            setTextCursor(c);
        }
        enterInsertMode();
        return true;
    }
    if (text == QStringLiteral("O")) {
        QTextCursor c = textCursor();
        c.beginEditBlock();
        c.movePosition(QTextCursor::StartOfBlock);
        const int pos = c.position();
        c.insertText(QStringLiteral("\n"));
        c.setPosition(pos);
        c.endEditBlock();
        setTextCursor(c);
        enterInsertMode();
        return true;
    }

    if (text == QStringLiteral("x")) {
        const int count = consumeCount();
        QTextCursor c = textCursor();
        c.beginEditBlock();
        for (int i = 0; i < count && !c.atBlockEnd(); ++i) c.deleteChar();
        c.endEditBlock();
        setTextCursor(c);
        return true;
    }
    if (text == QStringLiteral("X")) {
        const int count = consumeCount();
        QTextCursor c = textCursor();
        c.beginEditBlock();
        for (int i = 0; i < count && c.positionInBlock() > 0; ++i) c.deletePreviousChar();
        c.endEditBlock();
        setTextCursor(c);
        return true;
    }
    if (text == QStringLiteral("D")) {
        QTextCursor c = textCursor();
        c.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        yankText(c.selectedText(), false);
        c.removeSelectedText();
        setTextCursor(c);
        return true;
    }
    if (text == QStringLiteral("C")) {
        QTextCursor c = textCursor();
        c.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        yankText(c.selectedText(), false);
        c.removeSelectedText();
        setTextCursor(c);
        enterInsertMode();
        return true;
    }
    if (text == QStringLiteral("Y")) { yankLines(consumeCount()); return true; }
    if (text == QStringLiteral("p")) { pasteRegister(true); return true; }
    if (text == QStringLiteral("P")) { pasteRegister(false); return true; }
    if (text == QStringLiteral("J")) {
        QTextCursor c = textCursor();
        if (c.block().next().isValid()) {
            c.beginEditBlock();
            c.movePosition(QTextCursor::EndOfBlock);
            c.deleteChar();
            while (!c.atBlockEnd() &&
                   (document()->characterAt(c.position()) == QLatin1Char(' ') ||
                    document()->characterAt(c.position()) == QLatin1Char('\t'))) {
                c.deleteChar();
            }
            c.insertText(QStringLiteral(" "));
            c.endEditBlock();
            setTextCursor(c);
        }
        return true;
    }
    if (text == QStringLiteral("u")) { undo(); return true; }

    if (mods == Qt::NoModifier || mods == Qt::ShiftModifier) {
        return true;
    }
    return false;
}

} // namespace qucsse::integrations
