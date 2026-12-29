#include "editor_shared_helpers.h"

#include "fallback_syntax_highlight_service.h"

#include <QApplication>
#include <QPlainTextEdit>
#include <QSettings>
#include <QTextCursor>
#include <QTextDocument>
#include <QWidget>

#include <algorithm>

namespace qucsse::integrations {

QString PortableEditorConfig::indentUnit() const {
    return useSpacesForTabs ? QString(tabWidth, QLatin1Char(' ')) : QStringLiteral("\t");
}

PortableEditorConfig PortableEditorConfig::load() {
    QSettings s;
    PortableEditorConfig c;
    c.showLineNumbers = s.value(QStringLiteral("editor/portable/showLineNumbers"), true).toBool();
    c.highlightCurrentLine =
        s.value(QStringLiteral("editor/portable/highlightCurrentLine"), true).toBool();
    c.highlightMatchingBrackets =
        s.value(QStringLiteral("editor/portable/highlightMatchingBrackets"), true).toBool();
    c.autoIndent = s.value(QStringLiteral("editor/portable/autoIndent"), true).toBool();
    c.useSpacesForTabs = s.value(QStringLiteral("editor/portable/useSpacesForTabs"), true).toBool();
    c.tabWidth = std::clamp(s.value(QStringLiteral("editor/portable/tabWidth"), 4).toInt(), 2, 8);
    c.wordWrap = s.value(QStringLiteral("editor/portable/wordWrap"), false).toBool();
    c.showWhitespace = s.value(QStringLiteral("editor/portable/showWhitespace"), false).toBool();
    c.autoComplete = s.value(QStringLiteral("editor/portable/autoComplete"), true).toBool();
    return c;
}

void PortableEditorConfig::save() const {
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

PortableEditorConfigHub &PortableEditorConfigHub::instance() {
    static PortableEditorConfigHub hub;
    return hub;
}

void PortableEditorConfigHub::notifyConfigChanged() {
    const auto snapshot = m_listeners;
    for (const auto &cb : snapshot) {
        if (cb.second) {
            cb.second();
        }
    }
}

void PortableEditorConfigHub::addListener(const void *key, std::function<void()> cb) {
    removeListener(key);
    m_listeners.push_back({key, std::move(cb)});
}

void PortableEditorConfigHub::removeListener(const void *key) {
    m_listeners.erase(std::remove_if(m_listeners.begin(), m_listeners.end(),
                                     [key](const auto &p) { return p.first == key; }),
                      m_listeners.end());
}

PortableSyntaxHighlighter::PortableSyntaxHighlighter(QTextDocument *doc, QWidget *paletteSource)
    : QSyntaxHighlighter(doc), m_paletteSource(paletteSource) {}

void PortableSyntaxHighlighter::setLanguage(const QString &language) {
    const QString norm = FallbackSyntaxHighlightService::normalizeLanguage(language);
    if (norm == m_language) {
        return;
    }
    m_language = norm;
    rehighlight();
}

void PortableSyntaxHighlighter::highlightBlock(const QString &text) {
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

QStringList completionsForLanguage(const QString &language, bool includeNotebookHelpers) {
    const QString norm = FallbackSyntaxHighlightService::normalizeLanguage(language);
    if (norm == QStringLiteral("Python")) {
        QStringList items = {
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
        if (includeNotebookHelpers) {
            items << QStringLiteral("sch") << QStringLiteral("sch.components")
                  << QStringLiteral("sch.nets") << QStringLiteral("sch.title")
                  << QStringLiteral("sim") << QStringLiteral("sim.ac")
                  << QStringLiteral("sim.tran") << QStringLiteral("sim.dc")
                  << QStringLiteral("sim.measurements") << QStringLiteral("get_param(")
                  << QStringLiteral("set_param(") << QStringLiteral("run_sim(")
                  << QStringLiteral("run_sim(overrides={})") << QStringLiteral("push_display(")
                  << QStringLiteral("push_table(") << QStringLiteral("push_plot(")
                  << QStringLiteral("display(") << QStringLiteral("import numpy as np")
                  << QStringLiteral("import matplotlib.pyplot as plt")
                  << QStringLiteral("plt.figure(") << QStringLiteral("plt.plot(")
                  << QStringLiteral("plt.semilogx(") << QStringLiteral("plt.grid(True)")
                  << QStringLiteral("plt.xlabel(") << QStringLiteral("plt.ylabel(")
                  << QStringLiteral("plt.title(") << QStringLiteral("plt.legend()")
                  << QStringLiteral("plt.show()") << QStringLiteral("np.abs(")
                  << QStringLiteral("np.angle(") << QStringLiteral("np.log10(")
                  << QStringLiteral("np.linspace(") << QStringLiteral("np.logspace(");
        }
        return items;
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
            QStringLiteral("dB("),    QStringLiteral("mag("),    QStringLiteral("phase("),
            QStringLiteral("arg("),   QStringLiteral("deg("),    QStringLiteral("rad("),
            QStringLiteral("real("),  QStringLiteral("imag("),   QStringLiteral("conj("),
            QStringLiteral("abs("),   QStringLiteral("sqrt("),   QStringLiteral("sin("),
            QStringLiteral("cos("),   QStringLiteral("tan("),    QStringLiteral("log("),
            QStringLiteral("log10("), QStringLiteral("exp("),    QStringLiteral("rms("),
            QStringLiteral("avg("),   QStringLiteral("mean("),   QStringLiteral("max("),
            QStringLiteral("min("),   QStringLiteral("ac.v("),   QStringLiteral("ac.i("),
            QStringLiteral("tran.v("), QStringLiteral("tran.i("), QStringLiteral("dc.v("),
            QStringLiteral("dc.i("),
        };
    }
    if (norm == QStringLiteral("Markdown")) {
        return {};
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

bool isOpenBracket(QChar ch) {
    return ch == QLatin1Char('(') || ch == QLatin1Char('[') || ch == QLatin1Char('{');
}

bool isCloseBracket(QChar ch) {
    return ch == QLatin1Char(')') || ch == QLatin1Char(']') || ch == QLatin1Char('}');
}

static QChar matchingBracketFor(QChar ch) {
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

void appendMatchingBracketSelections(QPlainTextEdit *edit,
                                     const QPalette &pal,
                                     QList<QTextEdit::ExtraSelection> &out) {
    const QString docText = edit->toPlainText();
    const int pos = edit->textCursor().position();
    int probe = -1;
    if (pos < docText.size() &&
        (isOpenBracket(docText.at(pos)) || isCloseBracket(docText.at(pos)))) {
        probe = pos;
    } else if (pos > 0 &&
               (isOpenBracket(docText.at(pos - 1)) || isCloseBracket(docText.at(pos - 1)))) {
        probe = pos - 1;
    }
    if (probe < 0) {
        return;
    }
    const int other = findMatchingBracketPos(docText, probe);
    if (other < 0) {
        return;
    }
    const bool isDark = pal.color(QPalette::Base).lightness() < 128;
    QColor brBg = pal.color(QPalette::Highlight);
    brBg.setAlphaF(isDark ? 0.35 : 0.25);
    for (int idx : {probe, other}) {
        QTextEdit::ExtraSelection bs;
        bs.format.setBackground(brBg);
        bs.format.setFontWeight(QFont::Bold);
        QTextCursor bc = edit->textCursor();
        bc.setPosition(idx);
        bc.setPosition(idx + 1, QTextCursor::KeepAnchor);
        bs.cursor = bc;
        out.append(bs);
    }
}

void toggleLineCommentOnEdit(QPlainTextEdit *edit, const QString &language) {
    const QString prefix = FallbackSyntaxHighlightService::lineCommentPrefix(language);
    const QString trimmedPrefix = prefix.trimmed();

    QTextCursor cur = edit->textCursor();
    const int startPos = std::min(cur.anchor(), cur.position());
    const int endPos = std::max(cur.anchor(), cur.position());

    QTextBlock startBlock = edit->document()->findBlock(startPos);
    QTextBlock endBlock = edit->document()->findBlock(endPos);
    if (endPos > startPos && endBlock.position() == endPos && endBlock.previous().isValid()) {
        endBlock = endBlock.previous();
    }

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

void unindentBlock(const QTextBlock &block, int tabWidth) {
    const QString text = block.text();
    if (text.isEmpty()) {
        return;
    }
    QTextCursor lc(block);
    if (text.startsWith(QLatin1Char('\t'))) {
        lc.setPosition(block.position());
        lc.setPosition(block.position() + 1, QTextCursor::KeepAnchor);
        lc.removeSelectedText();
        return;
    }
    int removeCount = 0;
    while (removeCount < tabWidth && removeCount < text.size() &&
           text.at(removeCount) == QLatin1Char(' ')) {
        ++removeCount;
    }
    if (removeCount > 0) {
        lc.setPosition(block.position());
        lc.setPosition(block.position() + removeCount, QTextCursor::KeepAnchor);
        lc.removeSelectedText();
    }
}

void indentSelectionOrTabOnEdit(QPlainTextEdit *edit,
                                bool indent,
                                const PortableEditorConfig &cfg) {
    QTextCursor cur = edit->textCursor();
    const QString unit = cfg.indentUnit();

    if (!cur.hasSelection()) {
        if (indent) {
            cur.insertText(unit);
        } else {
            unindentBlock(cur.block(), cfg.tabWidth);
        }
        return;
    }

    const int startPos = std::min(cur.anchor(), cur.position());
    const int endPos = std::max(cur.anchor(), cur.position());
    QTextBlock startBlock = edit->document()->findBlock(startPos);
    QTextBlock endBlock = edit->document()->findBlock(endPos);
    if (endPos > startPos && endBlock.position() == endPos && endBlock.previous().isValid()) {
        endBlock = endBlock.previous();
    }

    cur.beginEditBlock();
    for (QTextBlock b = startBlock; b.isValid(); b = b.next()) {
        if (indent) {
            QTextCursor lc(b);
            lc.insertText(unit);
        } else {
            unindentBlock(b, cfg.tabWidth);
        }
        if (b == endBlock) {
            break;
        }
    }
    cur.endEditBlock();
}

void autoIndentReturnOnEdit(QPlainTextEdit *edit,
                            const QString &language,
                            const PortableEditorConfig &cfg) {
    QTextCursor c = edit->textCursor();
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

    const QString normLang = FallbackSyntaxHighlightService::normalizeLanguage(language);
    const QString trimmedBefore = before.trimmed();
    bool extraIndent = false;
    if (normLang == QStringLiteral("Python") && trimmedBefore.endsWith(QLatin1Char(':'))) {
        extraIndent = true;
    } else if (normLang == QStringLiteral("LaTeX") &&
               trimmedBefore.contains(QStringLiteral("\\begin{"))) {
        extraIndent = true;
    } else if (normLang == QStringLiteral("SPICE") &&
               (trimmedBefore.compare(QStringLiteral(".control"), Qt::CaseInsensitive) == 0 ||
                trimmedBefore.startsWith(QStringLiteral(".subckt "), Qt::CaseInsensitive))) {
        extraIndent = true;
    }
    if (extraIndent) {
        indent += cfg.indentUnit();
    }

    c.beginEditBlock();
    c.insertText(QLatin1Char('\n') + indent);
    c.endEditBlock();
    edit->setTextCursor(c);
}

void deleteLinesOnEdit(QPlainTextEdit *edit,
                       int count,
                       bool intoInsert,
                       QString &outYankedText) {
    QTextCursor c = edit->textCursor();
    c.beginEditBlock();

    QTextBlock firstBlk = c.block();
    QTextBlock lastBlk = firstBlk;
    QStringList yanked;
    for (int i = 0; i < count && lastBlk.isValid(); ++i) {
        yanked << lastBlk.text();
        if (i + 1 < count && lastBlk.next().isValid()) {
            lastBlk = lastBlk.next();
        } else {
            break;
        }
    }
    outYankedText = yanked.join(QLatin1Char('\n')) + QLatin1Char('\n');

    if (intoInsert) {
        // cc / Ncc: remove all selected lines' text while keeping one empty line to type on.
        const int startPos = firstBlk.position();
        const int endPos = lastBlk.position() + std::max(0, lastBlk.length() - 1);
        c.setPosition(startPos);
        c.setPosition(endPos, QTextCursor::KeepAnchor);
        c.removeSelectedText();
        c.endEditBlock();
        edit->setTextCursor(c);
        return;
    }

    if (lastBlk.next().isValid()) {
        // Delete from start of firstBlk through start of block after lastBlk (includes trailing \n)
        c.setPosition(firstBlk.position());
        c.setPosition(lastBlk.next().position(), QTextCursor::KeepAnchor);
    } else if (firstBlk.previous().isValid()) {
        // Deleting through the final block of a multi-line buffer: also remove preceding \n
        const int prevEnd =
            firstBlk.previous().position() + std::max(0, firstBlk.previous().length() - 1);
        const int endPos = lastBlk.position() + std::max(0, lastBlk.length() - 1);
        c.setPosition(prevEnd);
        c.setPosition(endPos, QTextCursor::KeepAnchor);
    } else {
        // Single-line buffer: clear its contents
        c.setPosition(firstBlk.position());
        c.setPosition(lastBlk.position() + std::max(0, lastBlk.length() - 1),
                      QTextCursor::KeepAnchor);
    }
    c.removeSelectedText();
    c.movePosition(QTextCursor::StartOfBlock);
    c.endEditBlock();
    edit->setTextCursor(c);
}

} // namespace qucsse::integrations
