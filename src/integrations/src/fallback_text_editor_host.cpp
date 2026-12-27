#include "fallback_text_editor_host.h"

#include "fallback_syntax_highlight_service.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCompleter>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEvent>
#include <QFile>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSettings>
#include <QShortcut>
#include <QSpinBox>
#include <QStringListModel>
#include <QSyntaxHighlighter>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextOption>
#include <QTextStream>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

namespace qucsse::integrations {

namespace {

struct PortableEditorConfig {
    bool showLineNumbers = true;
    bool highlightCurrentLine = true;
    bool highlightMatchingBrackets = true;
    bool autoIndent = true;
    bool useSpacesForTabs = true;
    int tabWidth = 4;
    bool wordWrap = false;
    bool showWhitespace = false;
    bool autoComplete = true;

    static PortableEditorConfig load() {
        QSettings s;
        PortableEditorConfig c;
        c.showLineNumbers = s.value(QStringLiteral("editor/portable/showLineNumbers"), true).toBool();
        c.highlightCurrentLine =
            s.value(QStringLiteral("editor/portable/highlightCurrentLine"), true).toBool();
        c.highlightMatchingBrackets =
            s.value(QStringLiteral("editor/portable/highlightMatchingBrackets"), true).toBool();
        c.autoIndent = s.value(QStringLiteral("editor/portable/autoIndent"), true).toBool();
        c.useSpacesForTabs =
            s.value(QStringLiteral("editor/portable/useSpacesForTabs"), true).toBool();
        c.tabWidth = std::clamp(s.value(QStringLiteral("editor/portable/tabWidth"), 4).toInt(), 2, 8);
        c.wordWrap = s.value(QStringLiteral("editor/portable/wordWrap"), false).toBool();
        c.showWhitespace = s.value(QStringLiteral("editor/portable/showWhitespace"), false).toBool();
        c.autoComplete = s.value(QStringLiteral("editor/portable/autoComplete"), true).toBool();
        return c;
    }

    void save() const {
        QSettings s;
        s.setValue(QStringLiteral("editor/portable/showLineNumbers"), showLineNumbers);
        s.setValue(QStringLiteral("editor/portable/highlightCurrentLine"), highlightCurrentLine);
        s.setValue(QStringLiteral("editor/portable/highlightMatchingBrackets"),
                   highlightMatchingBrackets);
        s.setValue(QStringLiteral("editor/portable/autoIndent"), autoIndent);
        s.setValue(QStringLiteral("editor/portable/useSpacesForTabs"), useSpacesForTabs);
        s.setValue(QStringLiteral("editor/portable/tabWidth"), tabWidth);
        s.setValue(QStringLiteral("editor/portable/wordWrap"), wordWrap);
        s.setValue(QStringLiteral("editor/portable/showWhitespace"), showWhitespace);
        s.setValue(QStringLiteral("editor/portable/autoComplete"), autoComplete);
    }
};

class PortableEditorConfigHub final : public QObject {
public:
    static PortableEditorConfigHub &instance() {
        static PortableEditorConfigHub hub;
        return hub;
    }

    void notifyConfigChanged() {
        for (const auto &cb : m_listeners) {
            if (cb.second) {
                cb.second();
            }
        }
    }

    void addListener(const void *key, std::function<void()> cb) {
        removeListener(key);
        m_listeners.push_back({key, std::move(cb)});
    }

    void removeListener(const void *key) {
        m_listeners.erase(std::remove_if(m_listeners.begin(), m_listeners.end(),
                                         [key](const auto &p) { return p.first == key; }),
                          m_listeners.end());
    }

private:
    QList<std::pair<const void *, std::function<void()>>> m_listeners;
};

QStringList completionsForLanguage(const QString &language) {
    const QString norm = FallbackSyntaxHighlightService::normalizeLanguage(language);
    if (norm == QStringLiteral("Python")) {
        return {
            QStringLiteral("cct"),         QStringLiteral("cct_sym"),
            QStringLiteral("cct_z("),      QStringLiteral("show("),
            QStringLiteral("draw("),       QStringLiteral("show_nodal("),
            QStringLiteral("eval_at("),    QStringLiteral("s_model()"),
            QStringLiteral("ac_model()"),  QStringLiteral("kill()"),
            QStringLiteral("transfer("),   QStringLiteral("thevenin("),
            QStringLiteral("norton("),     QStringLiteral("impedance("),
            QStringLiteral("admittance("), QStringLiteral("simplify()"),
            QStringLiteral("poles()"),     QStringLiteral("zeros()"),
            QStringLiteral("omega"),       QStringLiteral("sympy"),
            QStringLiteral("import "),     QStringLiteral("from "),
            QStringLiteral("def "),        QStringLiteral("return "),
            QStringLiteral("for "),        QStringLiteral("while "),
            QStringLiteral("if "),         QStringLiteral("elif "),
            QStringLiteral("else:"),       QStringLiteral("print("),
            QStringLiteral("range("),      QStringLiteral("len("),
            QStringLiteral("complex("),    QStringLiteral("abs("),
        };
    }
    if (norm == QStringLiteral("LaTeX")) {
        return {
            QStringLiteral("\\begin{circuitikz}"), QStringLiteral("\\end{circuitikz}"),
            QStringLiteral("\\begin{aligned}"),    QStringLiteral("\\end{aligned}"),
            QStringLiteral("\\begin{equation*}"),  QStringLiteral("\\end{equation*}"),
            QStringLiteral("\\frac{}{}"),          QStringLiteral("\\sqrt{}"),
            QStringLiteral("\\omega"),             QStringLiteral("\\Omega"),
            QStringLiteral("\\angle"),             QStringLiteral("\\mathrm{}"),
            QStringLiteral("\\text{}"),            QStringLiteral("\\textbf{}"),
            QStringLiteral("\\SI{}{}"),            QStringLiteral("\\draw "),
            QStringLiteral("to[R]"),               QStringLiteral("to[C]"),
            QStringLiteral("to[L]"),               QStringLiteral("to[V]"),
            QStringLiteral("node[ground]"),        QStringLiteral("\\usepackage{}"),
            QStringLiteral("\\newcommand{}{}"),    QStringLiteral("\\cdot"),
            QStringLiteral("\\times"),             QStringLiteral("\\approx"),
            QStringLiteral("\\infty"),             QStringLiteral("\\pi"),
            QStringLiteral("\\phi"),               QStringLiteral("\\theta"),
        };
    }
    if (norm == QStringLiteral("Equations")) {
        return {
            QStringLiteral("dB("),    QStringLiteral("mag("),   QStringLiteral("phase("),
            QStringLiteral("arg("),   QStringLiteral("deg("),   QStringLiteral("rad("),
            QStringLiteral("real("),  QStringLiteral("imag("),  QStringLiteral("conj("),
            QStringLiteral("abs("),   QStringLiteral("sqrt("),  QStringLiteral("sin("),
            QStringLiteral("cos("),   QStringLiteral("tan("),   QStringLiteral("log("),
            QStringLiteral("log10("), QStringLiteral("exp("),   QStringLiteral("rms("),
            QStringLiteral("avg("),   QStringLiteral("mean("),  QStringLiteral("max("),
            QStringLiteral("min("),   QStringLiteral("ac.v("),  QStringLiteral("ac.i("),
            QStringLiteral("tran.v("), QStringLiteral("tran.i("), QStringLiteral("dc.v("),
            QStringLiteral("dc.i("),
        };
    }
    // SPICE default
    return {
        QStringLiteral(".tran "),    QStringLiteral(".ac dec "),
        QStringLiteral(".dc "),      QStringLiteral(".op"),
        QStringLiteral(".param "),   QStringLiteral(".meas "),
        QStringLiteral(".subckt "),  QStringLiteral(".ends"),
        QStringLiteral(".model "),   QStringLiteral(".include "),
        QStringLiteral(".lib "),     QStringLiteral(".control"),
        QStringLiteral(".endc"),     QStringLiteral(".options "),
        QStringLiteral(".ic "),      QStringLiteral(".nodeset "),
        QStringLiteral(".temp "),    QStringLiteral(".step "),
        QStringLiteral(".four "),    QStringLiteral(".noise "),
        QStringLiteral(".tf "),      QStringLiteral(".sens "),
        QStringLiteral(".save "),    QStringLiteral(".print "),
        QStringLiteral(".plot "),    QStringLiteral(".end"),
        QStringLiteral("PULSE("),    QStringLiteral("SIN("),
        QStringLiteral("EXP("),      QStringLiteral("PWL("),
        QStringLiteral("AC 1"),      QStringLiteral("DC 0"),
        QStringLiteral("QUCSSE_OPAMP_IDEAL"),
    };
}

class PortableSyntaxHighlighter final : public QSyntaxHighlighter {
public:
    explicit PortableSyntaxHighlighter(QTextDocument *doc, QWidget *paletteSource)
        : QSyntaxHighlighter(doc), m_paletteSource(paletteSource) {}

    void setLanguage(const QString &language) {
        const QString norm = FallbackSyntaxHighlightService::normalizeLanguage(language);
        if (norm == m_language) {
            return;
        }
        m_language = norm;
        rehighlight();
    }

    QString language() const { return m_language; }

protected:
    void highlightBlock(const QString &text) override {
        const QPalette pal = m_paletteSource ? m_paletteSource->palette() : QApplication::palette();
        const QList<SyntaxSpan> spans =
            FallbackSyntaxHighlightService::highlightSingleLine(text, m_language, pal);
        for (const auto &sp : spans) {
            if (sp.start < 0 || sp.length <= 0 || sp.start >= text.size()) {
                continue;
            }
            const int len = std::min(sp.length, static_cast<int>(text.size()) - sp.start);
            QTextCharFormat fmt;
            fmt.setForeground(sp.color);
            if (sp.bold) {
                fmt.setFontWeight(QFont::Bold);
            }
            if (sp.italic) {
                fmt.setFontItalic(true);
            }
            setFormat(sp.start, len, fmt);
        }
    }

private:
    QWidget *m_paletteSource = nullptr;
    QString m_language = QStringLiteral("SPICE");
};

enum class ViMode {
    Normal,
    Insert,
    Visual,
    VisualLine,
};

bool isOpenBracket(QChar ch) {
    return ch == QLatin1Char('(') || ch == QLatin1Char('[') || ch == QLatin1Char('{');
}

bool isCloseBracket(QChar ch) {
    return ch == QLatin1Char(')') || ch == QLatin1Char(']') || ch == QLatin1Char('}');
}

QChar matchingBracketFor(QChar ch) {
    switch (ch.unicode()) {
    case '(': return QLatin1Char(')');
    case ')': return QLatin1Char('(');
    case '[': return QLatin1Char(']');
    case ']': return QLatin1Char('[');
    case '{': return QLatin1Char('}');
    case '}': return QLatin1Char('{');
    default: return {};
    }
}

int findMatchingBracketPos(const QString &docText, int pos) {
    if (pos < 0 || pos >= docText.size()) {
        return -1;
    }
    const QChar ch = docText.at(pos);
    const QChar match = matchingBracketFor(ch);
    if (match.isNull()) {
        return -1;
    }
    const int step = isOpenBracket(ch) ? 1 : -1;
    int depth = 0;
    for (int i = pos; i >= 0 && i < docText.size(); i += step) {
        const QChar cur = docText.at(i);
        if (cur == ch) {
            ++depth;
        } else if (cur == match) {
            --depth;
            if (depth == 0) {
                return i;
            }
        }
    }
    return -1;
}

} // namespace

// =============================================================================
// PortableCodeEditor: Kate-inspired QPlainTextEdit with line numbers, syntax
// highlighting, bracket matching, auto-indent, autocomplete, and VI mode.
// =============================================================================
class PortableCodeEditor final : public QPlainTextEdit {
public:
    class LineNumberArea final : public QWidget {
    public:
        explicit LineNumberArea(PortableCodeEditor *editor) : QWidget(editor), m_editor(editor) {}

        QSize sizeHint() const override { return QSize(m_editor->lineNumberAreaWidth(), 0); }

    protected:
        void paintEvent(QPaintEvent *event) override { m_editor->paintLineNumberArea(event); }

    private:
        PortableCodeEditor *m_editor = nullptr;
    };

    explicit PortableCodeEditor(QWidget *parent = nullptr)
        : QPlainTextEdit(parent),
          m_lineNumberArea(new LineNumberArea(this)),
          m_highlighter(new PortableSyntaxHighlighter(document(), this)) {
        setFrameShape(QFrame::NoFrame);

        // Autocompleter
        m_completionModel = new QStringListModel(this);
        m_completer = new QCompleter(m_completionModel, this);
        m_completer->setWidget(this);
        m_completer->setCompletionMode(QCompleter::PopupCompletion);
        m_completer->setCaseSensitivity(Qt::CaseInsensitive);
        connect(m_completer, qOverload<const QString &>(&QCompleter::activated), this,
                &PortableCodeEditor::insertCompletion);

        connect(this, &QPlainTextEdit::blockCountChanged, this,
                &PortableCodeEditor::updateLineNumberAreaWidth);
        connect(this, &QPlainTextEdit::updateRequest, this,
                &PortableCodeEditor::updateLineNumberArea);
        connect(this, &QPlainTextEdit::cursorPositionChanged, this, [this]() {
            refreshExtraSelections();
            if (onStateChanged) {
                onStateChanged();
            }
        });

        setLanguage(QStringLiteral("SPICE"));
        applyConfig(PortableEditorConfig::load());
    }

    std::function<void()> onStateChanged;
    std::function<void(QChar)> onViCommandRequested; // ':' or '/'
    std::function<void(bool)> onFindRequested;       // withReplace
    std::function<void()> onGoToLineRequested;
    std::function<void(const QString &)> onStatusMessage;
    std::function<void(bool)> onRepeatSearch;        // forward

    void applyConfig(const PortableEditorConfig &cfg) {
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

    const PortableEditorConfig &config() const { return m_config; }

    void setLanguage(const QString &language) {
        const QString norm = FallbackSyntaxHighlightService::normalizeLanguage(language);
        m_language = norm;
        m_highlighter->setLanguage(norm);
        m_completionModel->setStringList(completionsForLanguage(norm));
        if (onStateChanged) {
            onStateChanged();
        }
    }

    QString language() const { return m_language; }

    void setViModeEnabled(bool enabled) {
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

    bool viModeEnabled() const { return m_viEnabled; }
    ViMode viMode() const { return m_viMode; }

    QString viModeBadgeText() const {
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

    void setSearchHighlights(const QList<QTextEdit::ExtraSelection> &selections) {
        m_searchSelections = selections;
        refreshExtraSelections();
    }

    void clearSearchHighlights() {
        m_searchSelections.clear();
        refreshExtraSelections();
    }

    void toggleLineComment() {
        const QString prefix = FallbackSyntaxHighlightService::lineCommentPrefix(m_language);
        const QString trimmedPrefix = prefix.trimmed();

        QTextCursor cur = textCursor();
        const int startPos = std::min(cur.anchor(), cur.position());
        const int endPos = std::max(cur.anchor(), cur.position());

        QTextBlock startBlock = document()->findBlock(startPos);
        QTextBlock endBlock = document()->findBlock(endPos);
        if (endPos > startPos && endBlock.position() == endPos && endBlock.previous().isValid()) {
            endBlock = endBlock.previous();
        }

        // Determine whether all non-empty lines are already commented
        bool allCommented = true;
        bool hasNonEmpty = false;
        for (QTextBlock b = startBlock; b.isValid(); b = b.next()) {
            const QString t = b.text().trimmed();
            if (!t.isEmpty()) {
                hasNonEmpty = true;
                if (!t.startsWith(trimmedPrefix)) {
                    allCommented = false;
                    break;
                }
            }
            if (b == endBlock) {
                break;
            }
        }
        if (!hasNonEmpty) {
            allCommented = false;
        }

        cur.beginEditBlock();
        for (QTextBlock b = startBlock; b.isValid(); b = b.next()) {
            const QString line = b.text();
            int indent = 0;
            while (indent < line.size() && line.at(indent).isSpace()) {
                ++indent;
            }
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
            if (b == endBlock) {
                break;
            }
        }
        cur.endEditBlock();
    }

    int lineNumberAreaWidth() const {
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

    void paintLineNumberArea(QPaintEvent *event) {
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
                const QString number = QString::number(blockNumber + 1);
                const bool isCurrent = (blockNumber == curBlockNum);
                QFont f = font();
                f.setBold(isCurrent);
                painter.setFont(f);
                painter.setPen(isCurrent ? activeNum : normalNum);
                painter.drawText(0, top, m_lineNumberArea->width() - 6, fontMetrics().height(),
                                 Qt::AlignRight | Qt::AlignVCenter, number);
            }
            block = block.next();
            top = bottom;
            bottom = top + qRound(blockBoundingRect(block).height());
            ++blockNumber;
        }
    }

protected:
    void resizeEvent(QResizeEvent *event) override {
        QPlainTextEdit::resizeEvent(event);
        const QRect cr = contentsRect();
        m_lineNumberArea->setGeometry(QRect(cr.left(), cr.top(), lineNumberAreaWidth(), cr.height()));
    }

    void changeEvent(QEvent *event) override {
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

    void keyPressEvent(QKeyEvent *event) override {
        // Completer popup navigation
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

        // Standard editor shortcuts active in all modes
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

        // VI Input Mode interception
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
            } else {
                if (handleViNonInsertKey(event)) {
                    event->accept();
                    return;
                }
            }
        }

        // Smart Tab / Shift+Tab / Auto-indent
        if (event->key() == Qt::Key_Tab && mods == Qt::NoModifier) {
            indentSelectionOrInsertTab(true);
            event->accept();
            return;
        }
        if (event->key() == Qt::Key_Backtab ||
            (event->key() == Qt::Key_Tab && mods == Qt::ShiftModifier)) {
            indentSelectionOrInsertTab(false);
            event->accept();
            return;
        }
        if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) &&
            mods == Qt::NoModifier && m_config.autoIndent) {
            handleAutoIndentReturn();
            event->accept();
            return;
        }

        QPlainTextEdit::keyPressEvent(event);

        // Trigger contextual autocomplete while typing in normal/insert mode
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

private:
    QString indentUnit() const {
        return m_config.useSpacesForTabs ? QString(m_config.tabWidth, QLatin1Char(' '))
                                         : QStringLiteral("\t");
    }

    void updateLineNumberAreaWidth(int /*newBlockCount*/) {
        setViewportMargins(lineNumberAreaWidth(), 0, 0, 0);
    }

    void updateLineNumberArea(const QRect &rect, int dy) {
        if (dy != 0) {
            m_lineNumberArea->scroll(0, dy);
        } else {
            m_lineNumberArea->update(0, rect.y(), m_lineNumberArea->width(), rect.height());
        }
        if (rect.contains(viewport()->rect())) {
            updateLineNumberAreaWidth(0);
        }
    }

    void updateCursorAppearance() {
        if (m_viEnabled && m_viMode != ViMode::Insert) {
            const int charW = std::max(7, fontMetrics().horizontalAdvance(QLatin1Char('0')));
            setCursorWidth(charW);
        } else {
            setCursorWidth(2);
        }
    }

    void refreshExtraSelections() {
        QList<QTextEdit::ExtraSelection> extra;
        const QPalette pal = palette();
        const bool isDark = pal.color(QPalette::Base).lightness() < 128;

        // 1. Current line highlight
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

        // 2. Search matches
        extra.append(m_searchSelections);

        // 3. Matching brackets
        if (m_config.highlightMatchingBrackets) {
            const QString docText = toPlainText();
            const int pos = textCursor().position();
            int probe = -1;
            if (pos < docText.size() &&
                (isOpenBracket(docText.at(pos)) || isCloseBracket(docText.at(pos)))) {
                probe = pos;
            } else if (pos > 0 &&
                       (isOpenBracket(docText.at(pos - 1)) || isCloseBracket(docText.at(pos - 1)))) {
                probe = pos - 1;
            }
            if (probe >= 0) {
                const int other = findMatchingBracketPos(docText, probe);
                if (other >= 0) {
                    QColor brBg = pal.color(QPalette::Highlight);
                    brBg.setAlphaF(isDark ? 0.35 : 0.25);
                    for (int idx : {probe, other}) {
                        QTextEdit::ExtraSelection bs;
                        bs.format.setBackground(brBg);
                        bs.format.setFontWeight(QFont::Bold);
                        QTextCursor bc = textCursor();
                        bc.setPosition(idx);
                        bc.setPosition(idx + 1, QTextCursor::KeepAnchor);
                        bs.cursor = bc;
                        extra.append(bs);
                    }
                }
            }
        }

        setExtraSelections(extra);
        m_lineNumberArea->update();
    }

    void handleAutoIndentReturn() {
        QTextCursor c = textCursor();
        const QString lineText = c.block().text();
        const int col = c.positionInBlock();
        const QString before = lineText.left(col);

        QString indent;
        for (QChar ch : lineText) {
            if (ch == QLatin1Char(' ') || ch == QLatin1Char('\t')) {
                indent.append(ch);
            } else {
                break;
            }
        }

        const QString trimmedBefore = before.trimmed();
        bool extraIndent = false;
        if (m_language == QStringLiteral("Python") && trimmedBefore.endsWith(QLatin1Char(':'))) {
            extraIndent = true;
        } else if (m_language == QStringLiteral("LaTeX") &&
                   trimmedBefore.contains(QStringLiteral("\\begin{"))) {
            extraIndent = true;
        } else if (m_language == QStringLiteral("SPICE") &&
                   (trimmedBefore.compare(QStringLiteral(".control"), Qt::CaseInsensitive) == 0 ||
                    trimmedBefore.startsWith(QStringLiteral(".subckt "), Qt::CaseInsensitive))) {
            extraIndent = true;
        }
        if (extraIndent) {
            indent += indentUnit();
        }

        c.beginEditBlock();
        c.insertText(QLatin1Char('\n') + indent);
        c.endEditBlock();
        setTextCursor(c);
    }

    void indentSelectionOrInsertTab(bool indent) {
        QTextCursor cur = textCursor();
        const QString unit = indentUnit();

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
        QTextBlock startBlock = document()->findBlock(startPos);
        QTextBlock endBlock = document()->findBlock(endPos);
        if (endPos > startPos && endBlock.position() == endPos && endBlock.previous().isValid()) {
            endBlock = endBlock.previous();
        }

        cur.beginEditBlock();
        for (QTextBlock b = startBlock; b.isValid(); b = b.next()) {
            if (indent) {
                QTextCursor lc(b);
                lc.insertText(unit);
            } else {
                unindentBlock(b);
            }
            if (b == endBlock) {
                break;
            }
        }
        cur.endEditBlock();
    }

    void unindentBlock(const QTextBlock &b) {
        const QString text = b.text();
        if (text.isEmpty()) {
            return;
        }
        QTextCursor lc(b);
        if (text.startsWith(QLatin1Char('\t'))) {
            lc.setPosition(b.position());
            lc.setPosition(b.position() + 1, QTextCursor::KeepAnchor);
            lc.removeSelectedText();
            return;
        }
        int removeCount = 0;
        while (removeCount < m_config.tabWidth && removeCount < text.size() &&
               text.at(removeCount) == QLatin1Char(' ')) {
            ++removeCount;
        }
        if (removeCount > 0) {
            lc.setPosition(b.position());
            lc.setPosition(b.position() + removeCount, QTextCursor::KeepAnchor);
            lc.removeSelectedText();
        }
    }

    QString completionPrefixUnderCursor() const {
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

    void triggerCompleter(bool forcePopup) {
        if (!m_completer) {
            return;
        }
        const QString prefix = completionPrefixUnderCursor();
        const int minLen = (prefix.startsWith(QLatin1Char('.')) ||
                            prefix.startsWith(QLatin1Char('\\')))
                               ? 2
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
        // Don't pop up if exact match is the only completion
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

    void insertCompletion(const QString &completion) {
        const QString prefix = completionPrefixUnderCursor();
        QTextCursor c = textCursor();
        c.beginEditBlock();
        c.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor, static_cast<int>(prefix.size()));
        c.insertText(completion);
        c.endEditBlock();
        setTextCursor(c);
    }

    // -------------------------------------------------------------------------
    // VI Modal Input Engine (Normal / Visual / VisualLine)
    // -------------------------------------------------------------------------
    int consumeCount() {
        const int n = m_pendingCount.isEmpty() ? 1 : std::clamp(m_pendingCount.toInt(), 1, 999);
        m_pendingCount.clear();
        return n;
    }

    void enterInsertMode() {
        m_viMode = ViMode::Insert;
        m_pendingOp = QChar();
        m_pendingCount.clear();
        updateCursorAppearance();
        if (onStateChanged) onStateChanged();
    }

    void enterNormalMode() {
        m_viMode = ViMode::Normal;
        m_pendingOp = QChar();
        m_pendingCount.clear();
        QTextCursor c = textCursor();
        c.clearSelection();
        setTextCursor(c);
        updateCursorAppearance();
        if (onStateChanged) onStateChanged();
    }

    void updateVisualLineSelection() {
        QTextCursor c = textCursor();
        const int anchorPos = m_visualAnchor;
        const int curPos = c.position();
        const QTextBlock aBlk = document()->findBlock(anchorPos);
        const QTextBlock cBlk = document()->findBlock(curPos);
        const QTextBlock first = (aBlk.blockNumber() <= cBlk.blockNumber()) ? aBlk : cBlk;
        const QTextBlock last = (aBlk.blockNumber() <= cBlk.blockNumber()) ? cBlk : aBlk;

        c.setPosition(first.position());
        c.setPosition(last.position() + last.length() - 1, QTextCursor::KeepAnchor);
        setTextCursor(c);
    }

    void yankText(const QString &txt, bool linewise) {
        m_viRegister = txt;
        m_viRegisterLinewise = linewise;
        if (QClipboard *cb = QApplication::clipboard()) {
            cb->setText(txt);
        }
    }

    void deleteLines(int count, bool intoInsert) {
        QTextCursor c = textCursor();
        c.beginEditBlock();
        c.movePosition(QTextCursor::StartOfBlock);
        QTextBlock b = c.block();
        QStringList yanked;
        for (int i = 0; i < count && b.isValid(); ++i) {
            yanked << b.text();
            if (b.next().isValid()) {
                c.movePosition(QTextCursor::NextBlock, QTextCursor::KeepAnchor);
            } else {
                c.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
            }
            b = b.next();
        }
        yankText(yanked.join(QLatin1Char('\n')) + QLatin1Char('\n'), true);
        if (intoInsert) {
            // cc keeps the line and enters insert mode at indentation
            QTextCursor lc = textCursor();
            lc.movePosition(QTextCursor::StartOfBlock);
            lc.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
            lc.removeSelectedText();
            c.endEditBlock();
            setTextCursor(lc);
            enterInsertMode();
            return;
        }
        c.removeSelectedText();
        c.endEditBlock();
        setTextCursor(c);
    }

    void yankLines(int count) {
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

    void pasteRegister(bool after) {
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

    bool handleViNonInsertKey(QKeyEvent *event) {
        const Qt::KeyboardModifiers mods = event->modifiers();
        const int key = event->key();
        const QString text = event->text();

        // Ctrl+R -> redo
        if (mods == Qt::ControlModifier && key == Qt::Key_R) {
            redo();
            return true;
        }

        // Escape clears pending op / returns to Normal
        if (key == Qt::Key_Escape) {
            enterNormalMode();
            return true;
        }

        // Replace single character: r<ch>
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

        // Numeric count prefix (1-9, or 0 if already collecting digits)
        if (mods == Qt::NoModifier && text.size() == 1 && text.at(0).isDigit()) {
            if (text.at(0) != QLatin1Char('0') || !m_pendingCount.isEmpty()) {
                m_pendingCount.append(text.at(0));
                if (onStateChanged) onStateChanged();
                return true;
            }
        }

        // ':' Ex command or '/' search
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

        // Pending operator combos: dd, yy, cc, gg, >>, <<, dw, cw, yw, d$, c$, y$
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
                    lc.insertText(indentUnit());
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
                    unindentBlock(b);
                    b = b.next();
                }
                c.endEditBlock();
                if (onStateChanged) onStateChanged();
                return true;
            }
            if (onStateChanged) onStateChanged();
            return true;
        }

        // Visual mode actions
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
                indentSelectionOrInsertTab(true);
                enterNormalMode();
                return true;
            }
            if (text == QStringLiteral("<")) {
                indentSelectionOrInsertTab(false);
                enterNormalMode();
                return true;
            }
        }

        // Basic motions
        auto move = [&](QTextCursor::MoveOperation op) {
            const int count = consumeCount();
            QTextCursor c = textCursor();
            c.movePosition(op, moveMode, count);
            setTextCursor(c);
            if (m_viMode == ViMode::VisualLine) {
                updateVisualLineSelection();
            }
        };

        if (text == QStringLiteral("h") || key == Qt::Key_Left) {
            move(QTextCursor::Left);
            return true;
        }
        if (text == QStringLiteral("l") || key == Qt::Key_Right) {
            move(QTextCursor::Right);
            return true;
        }
        if (text == QStringLiteral("j") || key == Qt::Key_Down) {
            move(QTextCursor::Down);
            return true;
        }
        if (text == QStringLiteral("k") || key == Qt::Key_Up) {
            move(QTextCursor::Up);
            return true;
        }
        if (text == QStringLiteral("w")) {
            move(QTextCursor::NextWord);
            return true;
        }
        if (text == QStringLiteral("b")) {
            move(QTextCursor::PreviousWord);
            return true;
        }
        if (text == QStringLiteral("e")) {
            move(QTextCursor::EndOfWord);
            return true;
        }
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
            const QString docText = toPlainText();
            const int other = findMatchingBracketPos(docText, textCursor().position());
            if (other >= 0) {
                QTextCursor c = textCursor();
                c.setPosition(other, moveMode);
                setTextCursor(c);
            }
            return true;
        }
        if (text == QStringLiteral("n")) {
            if (onRepeatSearch) onRepeatSearch(true);
            return true;
        }
        if (text == QStringLiteral("N")) {
            if (onRepeatSearch) onRepeatSearch(false);
            return true;
        }

        // Visual toggles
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

        // Operator prefixes
        if (text == QStringLiteral("d") || text == QStringLiteral("c") ||
            text == QStringLiteral("y") || text == QStringLiteral("g") ||
            text == QStringLiteral(">") || text == QStringLiteral("<") ||
            text == QStringLiteral("r")) {
            m_pendingOp = text.at(0);
            if (onStateChanged) onStateChanged();
            return true;
        }

        // Enter Insert mode commands
        if (text == QStringLiteral("i")) {
            enterInsertMode();
            return true;
        }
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
                handleAutoIndentReturn();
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

        // Single-key Normal edits
        if (text == QStringLiteral("x")) {
            const int count = consumeCount();
            QTextCursor c = textCursor();
            c.beginEditBlock();
            for (int i = 0; i < count && !c.atBlockEnd(); ++i) {
                c.deleteChar();
            }
            c.endEditBlock();
            setTextCursor(c);
            return true;
        }
        if (text == QStringLiteral("X")) {
            const int count = consumeCount();
            QTextCursor c = textCursor();
            c.beginEditBlock();
            for (int i = 0; i < count && c.positionInBlock() > 0; ++i) {
                c.deletePreviousChar();
            }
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
        if (text == QStringLiteral("Y")) {
            yankLines(consumeCount());
            return true;
        }
        if (text == QStringLiteral("p")) {
            pasteRegister(true);
            return true;
        }
        if (text == QStringLiteral("P")) {
            pasteRegister(false);
            return true;
        }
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
        if (text == QStringLiteral("u")) {
            undo();
            return true;
        }

        // Ignore unhandled printable keys in Normal mode so they don't mutate the buffer
        if (mods == Qt::NoModifier || mods == Qt::ShiftModifier) {
            return true;
        }
        return false;
    }

    LineNumberArea *m_lineNumberArea = nullptr;
    PortableSyntaxHighlighter *m_highlighter = nullptr;
    QStringListModel *m_completionModel = nullptr;
    QCompleter *m_completer = nullptr;
    PortableEditorConfig m_config;
    QString m_language = QStringLiteral("SPICE");
    QList<QTextEdit::ExtraSelection> m_searchSelections;

    bool m_viEnabled = false;
    ViMode m_viMode = ViMode::Normal;
    QChar m_pendingOp;
    QString m_pendingCount;
    int m_visualAnchor = 0;
    QString m_viRegister;
    bool m_viRegisterLinewise = false;
};

// =============================================================================
// FallbackTextEditorHost: Full Kate-style container (Find/Replace + Editor + Status)
// =============================================================================
FallbackTextEditorHost::FallbackTextEditorHost(QWidget *parentWidget, QObject *parent)
    : ITextEditorHost(parent), m_container(new QWidget(parentWidget)) {
    auto *root = new QVBoxLayout(m_container);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // -------------------------------------------------------------------------
    // Collapsible Inline Find & Replace Bar (Ctrl+F / Ctrl+H)
    // -------------------------------------------------------------------------
    m_findBar = new QWidget(m_container);
    m_findBar->setVisible(false);
    auto *findOuter = new QVBoxLayout(m_findBar);
    findOuter->setContentsMargins(4, 3, 4, 3);
    findOuter->setSpacing(3);

    auto *findRow = new QHBoxLayout();
    findRow->setSpacing(4);
    m_findEdit = new QLineEdit(m_findBar);
    m_findEdit->setPlaceholderText(tr("Find..."));
    connect(m_findEdit, &QLineEdit::textChanged, this, [this]() {
        m_lastSearchPattern = m_findEdit->text();
        updateFindHighlights();
    });
    connect(m_findEdit, &QLineEdit::returnPressed, this, [this]() { findMatch(true); });

    m_matchCountLabel = new QLabel(QStringLiteral("0/0"), m_findBar);
    m_matchCountLabel->setMinimumWidth(42);
    m_matchCountLabel->setAlignment(Qt::AlignCenter);

    auto *prevBtn = new QToolButton(m_findBar);
    prevBtn->setText(QStringLiteral("↑"));
    prevBtn->setToolTip(tr("Previous match"));
    connect(prevBtn, &QToolButton::clicked, this, [this]() { findMatch(false); });

    auto *nextBtn = new QToolButton(m_findBar);
    nextBtn->setText(QStringLiteral("↓"));
    nextBtn->setToolTip(tr("Next match"));
    connect(nextBtn, &QToolButton::clicked, this, [this]() { findMatch(true); });

    m_caseBtn = new QToolButton(m_findBar);
    m_caseBtn->setText(QStringLiteral("Aa"));
    m_caseBtn->setCheckable(true);
    m_caseBtn->setToolTip(tr("Match case"));
    connect(m_caseBtn, &QToolButton::toggled, this,
            [this](bool) { updateFindHighlights(); });

    m_regexBtn = new QToolButton(m_findBar);
    m_regexBtn->setText(QStringLiteral(".*"));
    m_regexBtn->setCheckable(true);
    m_regexBtn->setToolTip(tr("Regular expression"));
    connect(m_regexBtn, &QToolButton::toggled, this,
            [this](bool) { updateFindHighlights(); });

    auto *closeFindBtn = new QToolButton(m_findBar);
    closeFindBtn->setText(QStringLiteral("×"));
    closeFindBtn->setToolTip(tr("Close (Esc)"));
    connect(closeFindBtn, &QToolButton::clicked, this, &FallbackTextEditorHost::closeFindBar);

    findRow->addWidget(m_findEdit, 1);
    findRow->addWidget(m_matchCountLabel);
    findRow->addWidget(prevBtn);
    findRow->addWidget(nextBtn);
    findRow->addWidget(m_caseBtn);
    findRow->addWidget(m_regexBtn);
    findRow->addWidget(closeFindBtn);
    findOuter->addLayout(findRow);

    m_replaceRow = new QWidget(m_findBar);
    auto *repLay = new QHBoxLayout(m_replaceRow);
    repLay->setContentsMargins(0, 0, 0, 0);
    repLay->setSpacing(4);
    m_replaceEdit = new QLineEdit(m_replaceRow);
    m_replaceEdit->setPlaceholderText(tr("Replace with..."));
    connect(m_replaceEdit, &QLineEdit::returnPressed, this,
            &FallbackTextEditorHost::replaceCurrentMatch);
    auto *repOneBtn = new QPushButton(tr("Replace"), m_replaceRow);
    connect(repOneBtn, &QPushButton::clicked, this, &FallbackTextEditorHost::replaceCurrentMatch);
    auto *repAllBtn = new QPushButton(tr("All"), m_replaceRow);
    connect(repAllBtn, &QPushButton::clicked, this, &FallbackTextEditorHost::replaceAllMatches);
    repLay->addWidget(m_replaceEdit, 1);
    repLay->addWidget(repOneBtn);
    repLay->addWidget(repAllBtn);
    findOuter->addWidget(m_replaceRow);

    auto *escFind = new QShortcut(QKeySequence(Qt::Key_Escape), m_findBar);
    escFind->setContext(Qt::WidgetWithChildrenShortcut);
    connect(escFind, &QShortcut::activated, this, &FallbackTextEditorHost::closeFindBar);

    root->addWidget(m_findBar);

    // -------------------------------------------------------------------------
    // Core Code Editor Widget
    // -------------------------------------------------------------------------
    m_editor = new PortableCodeEditor(m_container);
    m_editor->onStateChanged = [this]() { updateStatusBar(); };
    m_editor->onFindRequested = [this](bool withReplace) { openFindBar(withReplace); };
    m_editor->onGoToLineRequested = [this]() { openGoToLineDialog(); };
    m_editor->onStatusMessage = [this](const QString &msg) {
        if (m_statusMsgLabel) {
            m_statusMsgLabel->setText(msg);
        }
    };
    m_editor->onRepeatSearch = [this](bool forward) {
        if (!m_lastSearchPattern.isEmpty()) {
            m_findEdit->setText(m_lastSearchPattern);
            findMatch(forward);
        }
    };
    m_editor->onViCommandRequested = [this](QChar prefix) {
        m_viCmdEdit->setVisible(true);
        m_viCmdEdit->setText(QString(prefix));
        m_viCmdEdit->setFocus();
        m_viCmdEdit->setCursorPosition(1);
    };
    root->addWidget(m_editor, 1);

    // -------------------------------------------------------------------------
    // Compact Kate-Style Status Bar
    // -------------------------------------------------------------------------
    m_statusBar = new QWidget(m_container);
    auto *sbLay = new QHBoxLayout(m_statusBar);
    sbLay->setContentsMargins(6, 2, 6, 2);
    sbLay->setSpacing(8);

    m_viBadge = new QLabel(m_statusBar);
    m_viBadge->setVisible(false);
    QFont bf = m_viBadge->font();
    bf.setBold(true);
    m_viBadge->setFont(bf);

    m_viCmdEdit = new QLineEdit(m_statusBar);
    m_viCmdEdit->setVisible(false);
    m_viCmdEdit->setMaximumHeight(20);
    connect(m_viCmdEdit, &QLineEdit::returnPressed, this, [this]() {
        const QString cmd = m_viCmdEdit->text();
        m_viCmdEdit->setVisible(false);
        m_editor->setFocus();
        executeViCommand(cmd);
    });
    auto *escViCmd = new QShortcut(QKeySequence(Qt::Key_Escape), m_viCmdEdit);
    escViCmd->setContext(Qt::WidgetShortcut);
    connect(escViCmd, &QShortcut::activated, this, [this]() {
        m_viCmdEdit->setVisible(false);
        m_editor->setFocus();
    });

    m_statusMsgLabel = new QLabel(m_statusBar);
    m_statusMsgLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);

    m_cursorPosBtn = new QToolButton(m_statusBar);
    m_cursorPosBtn->setAutoRaise(true);
    m_cursorPosBtn->setToolTip(tr("Go to Line (Ctrl+G)"));
    connect(m_cursorPosBtn, &QToolButton::clicked, this,
            &FallbackTextEditorHost::openGoToLineDialog);

    m_modeLabel = new QLabel(m_language, m_statusBar);
    m_indentLabel = new QLabel(m_statusBar);

    sbLay->addWidget(m_viBadge);
    sbLay->addWidget(m_viCmdEdit, 1);
    sbLay->addWidget(m_statusMsgLabel, 1);
    sbLay->addWidget(m_cursorPosBtn);
    sbLay->addWidget(m_modeLabel);
    sbLay->addWidget(m_indentLabel);
    root->addWidget(m_statusBar);

    connect(m_editor->document(), &QTextDocument::modificationChanged, this,
            &ITextEditorHost::modifiedChanged);
    connect(m_editor, &QPlainTextEdit::textChanged, this, [this]() {
        if (!m_settingText) {
            emit textChanged();
        }
        if (m_findBar->isVisible() && !m_findEdit->text().isEmpty()) {
            updateFindHighlights();
        }
    });

    PortableEditorConfigHub::instance().addListener(this, [this]() {
        applyStoredConfig();
        emit editorConfigChanged();
    });

    updateStatusBar();
}

FallbackTextEditorHost::~FallbackTextEditorHost() {
    PortableEditorConfigHub::instance().removeListener(this);
}

QWidget *FallbackTextEditorHost::widget() {
    return m_container;
}

QString FallbackTextEditorHost::backendName() const {
    return QStringLiteral("Qucs-SE Code Editor (Qt 6 Kate-Style)");
}

QString FallbackTextEditorHost::text() const {
    return m_editor->toPlainText();
}

void FallbackTextEditorHost::setText(const QString &content) {
    if (m_editor->toPlainText() == content) {
        return;
    }
    m_settingText = true;
    m_editor->setPlainText(content);
    m_editor->document()->setModified(false);
    m_settingText = false;
    updateStatusBar();
}

bool FallbackTextEditorHost::openFile(const QString &filePath) {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return false;
    }

    QTextStream in(&file);
    m_settingText = true;
    m_editor->setPlainText(in.readAll());
    m_editor->document()->setModified(false);
    m_settingText = false;
    m_currentFilePath = filePath;

    if (filePath.endsWith(QStringLiteral(".py"), Qt::CaseInsensitive)) {
        setHighlightingMode(QStringLiteral("Python"));
    } else if (filePath.endsWith(QStringLiteral(".tex"), Qt::CaseInsensitive)) {
        setHighlightingMode(QStringLiteral("LaTeX"));
    } else if (filePath.endsWith(QStringLiteral(".cir"), Qt::CaseInsensitive) ||
               filePath.endsWith(QStringLiteral(".sp"), Qt::CaseInsensitive) ||
               filePath.endsWith(QStringLiteral(".net"), Qt::CaseInsensitive)) {
        setHighlightingMode(QStringLiteral("SPICE"));
    }

    emit filePathChanged(m_currentFilePath);
    updateStatusBar();
    return true;
}

bool FallbackTextEditorHost::save() {
    if (m_currentFilePath.isEmpty()) {
        return false;
    }
    return saveAs(m_currentFilePath);
}

bool FallbackTextEditorHost::saveAs(const QString &filePath) {
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
        return false;
    }

    QTextStream out(&file);
    out << m_editor->toPlainText();
    m_editor->document()->setModified(false);

    if (m_currentFilePath != filePath) {
        m_currentFilePath = filePath;
        emit filePathChanged(m_currentFilePath);
    }
    if (m_statusMsgLabel) {
        m_statusMsgLabel->setText(tr("Saved."));
    }
    return true;
}

QString FallbackTextEditorHost::currentFilePath() const {
    return m_currentFilePath;
}

void FallbackTextEditorHost::setHighlightingMode(const QString &mode) {
    m_language = FallbackSyntaxHighlightService::normalizeLanguage(mode);
    m_editor->setLanguage(m_language);
    updateStatusBar();
}

bool FallbackTextEditorHost::supportsViMode() const {
    return true;
}

bool FallbackTextEditorHost::viModeEnabled() const {
    return m_editor && m_editor->viModeEnabled();
}

void FallbackTextEditorHost::setViModeEnabled(bool enabled) {
    if (m_editor) {
        m_editor->setViModeEnabled(enabled);
        updateStatusBar();
    }
}

bool FallbackTextEditorHost::supportsNativeSettingsDialog() const {
    return true;
}

void FallbackTextEditorHost::openNativeSettingsDialog(QWidget *parent) {
    PortableEditorConfig cfg = PortableEditorConfig::load();

    QDialog dlg(parent ? parent : m_container);
    dlg.setWindowTitle(tr("Qucs-SE Code Editor Settings"));
    dlg.resize(420, 340);

    auto *lay = new QVBoxLayout(&dlg);

    auto *dispGroup = new QGroupBox(tr("Display"), &dlg);
    auto *dispLay = new QVBoxLayout(dispGroup);
    auto *lineNumsChk = new QCheckBox(tr("Show line numbers"), dispGroup);
    lineNumsChk->setChecked(cfg.showLineNumbers);
    auto *curLineChk = new QCheckBox(tr("Highlight current line"), dispGroup);
    curLineChk->setChecked(cfg.highlightCurrentLine);
    auto *bracketsChk = new QCheckBox(tr("Highlight matching brackets"), dispGroup);
    bracketsChk->setChecked(cfg.highlightMatchingBrackets);
    auto *wrapChk = new QCheckBox(tr("Word wrap long lines"), dispGroup);
    wrapChk->setChecked(cfg.wordWrap);
    auto *wsChk = new QCheckBox(tr("Show whitespace (spaces && tabs)"), dispGroup);
    wsChk->setChecked(cfg.showWhitespace);
    dispLay->addWidget(lineNumsChk);
    dispLay->addWidget(curLineChk);
    dispLay->addWidget(bracketsChk);
    dispLay->addWidget(wrapChk);
    dispLay->addWidget(wsChk);
    lay->addWidget(dispGroup);

    auto *editGroup = new QGroupBox(tr("Editing && Indentation"), &dlg);
    auto *editForm = new QFormLayout(editGroup);
    auto *tabSpin = new QSpinBox(editGroup);
    tabSpin->setRange(2, 8);
    tabSpin->setValue(cfg.tabWidth);
    tabSpin->setSuffix(tr(" spaces"));
    editForm->addRow(tr("Indent Width:"), tabSpin);

    auto *spacesChk = new QCheckBox(tr("Insert spaces instead of tabs"), editGroup);
    spacesChk->setChecked(cfg.useSpacesForTabs);
    editForm->addRow(QString(), spacesChk);

    auto *autoIndChk = new QCheckBox(tr("Auto-indent new lines"), editGroup);
    autoIndChk->setChecked(cfg.autoIndent);
    editForm->addRow(QString(), autoIndChk);

    auto *autoCompChk = new QCheckBox(tr("Enable contextual autocompletion (Ctrl+Space)"), editGroup);
    autoCompChk->setChecked(cfg.autoComplete);
    editForm->addRow(QString(), autoCompChk);
    lay->addWidget(editGroup);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(buttons);

    if (dlg.exec() != QDialog::Accepted) {
        return;
    }

    cfg.showLineNumbers = lineNumsChk->isChecked();
    cfg.highlightCurrentLine = curLineChk->isChecked();
    cfg.highlightMatchingBrackets = bracketsChk->isChecked();
    cfg.wordWrap = wrapChk->isChecked();
    cfg.showWhitespace = wsChk->isChecked();
    cfg.tabWidth = tabSpin->value();
    cfg.useSpacesForTabs = spacesChk->isChecked();
    cfg.autoIndent = autoIndChk->isChecked();
    cfg.autoComplete = autoCompChk->isChecked();
    cfg.save();

    PortableEditorConfigHub::instance().notifyConfigChanged();
}

void FallbackTextEditorHost::applyStoredConfig() {
    if (m_editor) {
        m_editor->applyConfig(PortableEditorConfig::load());
        updateStatusBar();
    }
}

void FallbackTextEditorHost::openFindBar(bool withReplace) {
    m_findBar->setVisible(true);
    m_replaceRow->setVisible(withReplace);
    const QString sel = m_editor->textCursor().selectedText();
    if (!sel.isEmpty() && !sel.contains(QChar::ParagraphSeparator)) {
        m_findEdit->setText(sel);
    }
    m_findEdit->setFocus();
    m_findEdit->selectAll();
    updateFindHighlights();
}

void FallbackTextEditorHost::closeFindBar() {
    m_findBar->setVisible(false);
    m_editor->clearSearchHighlights();
    m_editor->setFocus();
}

void FallbackTextEditorHost::openGoToLineDialog() {
    const int maxLine = std::max(1, m_editor->blockCount());
    const int curLine = m_editor->textCursor().blockNumber() + 1;
    bool ok = false;
    const int target = QInputDialog::getInt(m_container, tr("Go to Line"),
                                            tr("Line number (1–%1):").arg(maxLine), curLine, 1,
                                            maxLine, 1, &ok);
    if (!ok) {
        return;
    }
    const QTextBlock blk = m_editor->document()->findBlockByNumber(target - 1);
    if (blk.isValid()) {
        QTextCursor c(blk);
        m_editor->setTextCursor(c);
        m_editor->centerCursor();
        m_editor->setFocus();
    }
}

void FallbackTextEditorHost::toggleLineComment() {
    if (m_editor) {
        m_editor->toggleLineComment();
    }
}

void FallbackTextEditorHost::updateStatusBar() {
    if (!m_editor || !m_statusBar) {
        return;
    }
    const QTextCursor c = m_editor->textCursor();
    const int ln = c.blockNumber() + 1;
    const int col = c.positionInBlock() + 1;
    m_cursorPosBtn->setText(tr("Ln %1, Col %2").arg(ln).arg(col));
    m_modeLabel->setText(m_language);

    const auto &cfg = m_editor->config();
    m_indentLabel->setText(cfg.useSpacesForTabs ? tr("Spaces: %1").arg(cfg.tabWidth)
                                                : tr("Tabs: %1").arg(cfg.tabWidth));

    if (m_editor->viModeEnabled()) {
        m_viBadge->setVisible(true);
        m_viBadge->setText(QStringLiteral(" %1 ").arg(m_editor->viModeBadgeText()));
        const QPalette pal = m_container->palette();
        QColor badgeBg = pal.color(QPalette::Highlight);
        if (m_editor->viMode() == ViMode::Insert) {
            badgeBg = QColor(QStringLiteral("#2e7d32"));
        } else if (m_editor->viMode() == ViMode::Visual ||
                   m_editor->viMode() == ViMode::VisualLine) {
            badgeBg = QColor(QStringLiteral("#8e44ad"));
        }
        m_viBadge->setStyleSheet(
            QStringLiteral("QLabel { background-color: %1; color: #ffffff; border-radius: 3px; "
                           "padding: 1px 5px; }")
                .arg(badgeBg.name()));
    } else {
        m_viBadge->setVisible(false);
    }
}

void FallbackTextEditorHost::updateFindHighlights() {
    const QString pattern = m_findEdit->text();
    if (pattern.isEmpty()) {
        m_matchCountLabel->setText(QStringLiteral("0/0"));
        m_editor->clearSearchHighlights();
        return;
    }

    QList<QTextEdit::ExtraSelection> sels;
    QColor matchBg = m_container->palette().color(QPalette::Highlight);
    matchBg.setAlphaF(0.32);

    QTextDocument::FindFlags flags;
    if (m_caseBtn->isChecked()) {
        flags |= QTextDocument::FindCaseSensitively;
    }

    QTextCursor cur(m_editor->document());
    int total = 0;
    int activeIdx = 0;
    const int curPos = m_editor->textCursor().selectionStart();

    if (m_regexBtn->isChecked()) {
        QRegularExpression re(
            pattern, m_caseBtn->isChecked() ? QRegularExpression::NoPatternOption
                                            : QRegularExpression::CaseInsensitiveOption);
        if (!re.isValid()) {
            m_matchCountLabel->setText(tr("err"));
            m_editor->clearSearchHighlights();
            return;
        }
        while (!(cur = m_editor->document()->find(re, cur, flags)).isNull()) {
            if (cur.selectionStart() == cur.selectionEnd()) {
                cur.movePosition(QTextCursor::Right);
                continue;
            }
            ++total;
            if (cur.selectionStart() == curPos) {
                activeIdx = total;
            }
            QTextEdit::ExtraSelection s;
            s.cursor = cur;
            s.format.setBackground(matchBg);
            sels.push_back(s);
            if (total >= 1000) {
                break;
            }
        }
    } else {
        while (!(cur = m_editor->document()->find(pattern, cur, flags)).isNull()) {
            ++total;
            if (cur.selectionStart() == curPos) {
                activeIdx = total;
            }
            QTextEdit::ExtraSelection s;
            s.cursor = cur;
            s.format.setBackground(matchBg);
            sels.push_back(s);
            if (total >= 1000) {
                break;
            }
        }
    }

    m_matchCountLabel->setText(QStringLiteral("%1/%2").arg(activeIdx).arg(total));
    m_editor->setSearchHighlights(sels);
}

bool FallbackTextEditorHost::findMatch(bool forward) {
    const QString pattern = m_findEdit->text();
    if (pattern.isEmpty()) {
        return false;
    }

    QTextDocument::FindFlags flags;
    if (!forward) {
        flags |= QTextDocument::FindBackward;
    }
    if (m_caseBtn->isChecked()) {
        flags |= QTextDocument::FindCaseSensitively;
    }

    auto runFind = [&](const QTextCursor &from) -> QTextCursor {
        if (m_regexBtn->isChecked()) {
            QRegularExpression re(
                pattern, m_caseBtn->isChecked() ? QRegularExpression::NoPatternOption
                                                : QRegularExpression::CaseInsensitiveOption);
            if (!re.isValid()) {
                return {};
            }
            return m_editor->document()->find(re, from, flags);
        }
        return m_editor->document()->find(pattern, from, flags);
    };

    QTextCursor found = runFind(m_editor->textCursor());
    if (found.isNull()) {
        // Wrap around document
        QTextCursor wrap(m_editor->document());
        wrap.movePosition(forward ? QTextCursor::Start : QTextCursor::End);
        found = runFind(wrap);
    }

    if (!found.isNull()) {
        m_editor->setTextCursor(found);
        m_editor->centerCursor();
        updateFindHighlights();
        return true;
    }
    return false;
}

void FallbackTextEditorHost::replaceCurrentMatch() {
    const QString pattern = m_findEdit->text();
    if (pattern.isEmpty()) {
        return;
    }
    QTextCursor c = m_editor->textCursor();
    const Qt::CaseSensitivity cs =
        m_caseBtn->isChecked() ? Qt::CaseSensitive : Qt::CaseInsensitive;
    bool matches = false;
    if (c.hasSelection()) {
        if (m_regexBtn->isChecked()) {
            QRegularExpression re(
                pattern, m_caseBtn->isChecked() ? QRegularExpression::NoPatternOption
                                                : QRegularExpression::CaseInsensitiveOption);
            const auto m = re.match(c.selectedText());
            matches = m.hasMatch() && m.capturedLength() == c.selectedText().size();
        } else {
            matches = (c.selectedText().compare(pattern, cs) == 0);
        }
    }
    if (matches) {
        c.insertText(m_replaceEdit->text());
        m_editor->setTextCursor(c);
    }
    findMatch(true);
}

void FallbackTextEditorHost::replaceAllMatches() {
    const QString pattern = m_findEdit->text();
    if (pattern.isEmpty()) {
        return;
    }
    const QString replacement = m_replaceEdit->text();
    QTextDocument::FindFlags flags;
    if (m_caseBtn->isChecked()) {
        flags |= QTextDocument::FindCaseSensitively;
    }

    QTextCursor editCur = m_editor->textCursor();
    editCur.beginEditBlock();
    QTextCursor cur(m_editor->document());
    int count = 0;

    if (m_regexBtn->isChecked()) {
        QRegularExpression re(
            pattern, m_caseBtn->isChecked() ? QRegularExpression::NoPatternOption
                                            : QRegularExpression::CaseInsensitiveOption);
        if (re.isValid()) {
            while (!(cur = m_editor->document()->find(re, cur, flags)).isNull()) {
                if (cur.selectionStart() == cur.selectionEnd()) {
                    cur.movePosition(QTextCursor::Right);
                    continue;
                }
                cur.insertText(replacement);
                ++count;
            }
        }
    } else {
        while (!(cur = m_editor->document()->find(pattern, cur, flags)).isNull()) {
            cur.insertText(replacement);
            ++count;
        }
    }
    editCur.endEditBlock();
    updateFindHighlights();
    if (m_statusMsgLabel) {
        m_statusMsgLabel->setText(tr("Replaced %1 occurrence(s).").arg(count));
    }
}

void FallbackTextEditorHost::executeViCommand(const QString &rawCommand) {
    const QString trimmed = rawCommand.trimmed();
    if (trimmed.isEmpty()) {
        return;
    }

    // Search: /pattern
    if (trimmed.startsWith(QLatin1Char('/'))) {
        const QString pattern = trimmed.mid(1);
        if (!pattern.isEmpty()) {
            m_lastSearchPattern = pattern;
            m_findEdit->setText(pattern);
            m_regexBtn->setChecked(false);
            if (!findMatch(true) && m_statusMsgLabel) {
                m_statusMsgLabel->setText(tr("Pattern not found: %1").arg(pattern));
            }
        }
        return;
    }

    if (!trimmed.startsWith(QLatin1Char(':'))) {
        return;
    }
    const QString cmd = trimmed.mid(1).trimmed();

    // :<lineNumber>
    bool isNum = false;
    const int lineNum = cmd.toInt(&isNum);
    if (isNum && lineNum >= 1) {
        const int clamped = std::clamp(lineNum, 1, std::max(1, m_editor->blockCount()));
        const QTextBlock blk = m_editor->document()->findBlockByNumber(clamped - 1);
        if (blk.isValid()) {
            m_editor->setTextCursor(QTextCursor(blk));
            m_editor->centerCursor();
        }
        return;
    }

    if (cmd == QStringLiteral("w") || cmd == QStringLiteral("wq")) {
        if (save()) {
            m_statusMsgLabel->setText(tr("Written: %1").arg(m_currentFilePath));
        } else {
            m_statusMsgLabel->setText(tr("Buffer has no file path (use File → Save)."));
        }
        return;
    }
    if (cmd == QStringLiteral("noh") || cmd == QStringLiteral("nohlsearch")) {
        m_editor->clearSearchHighlights();
        m_statusMsgLabel->clear();
        return;
    }
    if (cmd == QStringLiteral("set nu") || cmd == QStringLiteral("set number")) {
        auto cfg = m_editor->config();
        cfg.showLineNumbers = true;
        cfg.save();
        PortableEditorConfigHub::instance().notifyConfigChanged();
        return;
    }
    if (cmd == QStringLiteral("set nonu") || cmd == QStringLiteral("set nonumber")) {
        auto cfg = m_editor->config();
        cfg.showLineNumbers = false;
        cfg.save();
        PortableEditorConfigHub::instance().notifyConfigChanged();
        return;
    }
    if (cmd == QStringLiteral("set wrap")) {
        auto cfg = m_editor->config();
        cfg.wordWrap = true;
        cfg.save();
        PortableEditorConfigHub::instance().notifyConfigChanged();
        return;
    }
    if (cmd == QStringLiteral("set nowrap")) {
        auto cfg = m_editor->config();
        cfg.wordWrap = false;
        cfg.save();
        PortableEditorConfigHub::instance().notifyConfigChanged();
        return;
    }

    // :%s/old/new/g
    static const QRegularExpression subRe(QStringLiteral("^%?s/([^/]+)/([^/]*)/([gi]*)$"));
    const auto sm = subRe.match(cmd);
    if (sm.hasMatch()) {
        m_findEdit->setText(sm.captured(1));
        m_replaceEdit->setText(sm.captured(2));
        const QString flags = sm.captured(3);
        m_caseBtn->setChecked(!flags.contains(QLatin1Char('i')));
        m_regexBtn->setChecked(true);
        replaceAllMatches();
        return;
    }

    if (m_statusMsgLabel) {
        m_statusMsgLabel->setText(tr("Unknown command: :%1").arg(cmd));
    }
}

} // namespace qucsse::integrations
