#include "fallback_syntax_highlight_service.h"

#include <QRegularExpression>

#include <algorithm>

namespace qucsse::integrations {

namespace {

struct SyntaxPalette {
    QColor keyword;    // directives, Python keywords, LaTeX commands
    QColor builtin;    // Lcapy helpers, SPICE designators, LaTeX env names
    QColor func;       // function calls
    QColor number;     // numeric literals + SI suffixes
    QColor string;     // string literals
    QColor comment;    // comments
    QColor accent;     // decorators, math delimiters, analysis prefixes
};

SyntaxPalette syntaxColorsFor(const QPalette &pal) {
    const bool isDark = pal.color(QPalette::Base).lightness() < 128;
    SyntaxPalette s;
    if (isDark) {
        // KDE Breeze Dark / Catppuccin-friendly high-contrast syntax colors
        s.keyword = QColor(QStringLiteral("#61afef"));
        s.builtin = QColor(QStringLiteral("#56b6c2"));
        s.func = QColor(QStringLiteral("#c678dd"));
        s.number = QColor(QStringLiteral("#e5c07b"));
        s.string = QColor(QStringLiteral("#98c379"));
        s.comment = QColor(QStringLiteral("#7f8c8d"));
        s.accent = QColor(QStringLiteral("#f38ba8"));
    } else {
        // Crisp light-mode syntax colors (Breeze Light / Paper)
        s.keyword = QColor(QStringLiteral("#1565c0"));
        s.builtin = QColor(QStringLiteral("#00796b"));
        s.func = QColor(QStringLiteral("#6a1b9a"));
        s.number = QColor(QStringLiteral("#b45309"));
        s.string = QColor(QStringLiteral("#2e7d32"));
        s.comment = QColor(QStringLiteral("#6c757d"));
        s.accent = QColor(QStringLiteral("#c2185b"));
    }
    return s;
}

void addRegexMatches(QList<SyntaxSpan> &spans,
                     const QString &text,
                     const QRegularExpression &re,
                     int group,
                     const QColor &color,
                     bool bold,
                     bool italic) {
    auto it = re.globalMatch(text);
    while (it.hasNext()) {
        const auto m = it.next();
        const int start = static_cast<int>(m.capturedStart(group));
        const int len = static_cast<int>(m.capturedLength(group));
        if (start >= 0 && len > 0) {
            spans.push_back({start, len, color, bold, italic});
        }
    }
}

QList<SyntaxSpan> highlightSpiceLine(const QString &line, const SyntaxPalette &c) {
    QList<SyntaxSpan> spans;
    const QString trimmed = line.trimmed();
    if (trimmed.startsWith(QLatin1Char('*'))) {
        spans.push_back({0, static_cast<int>(line.size()), c.comment, false, true});
        return spans;
    }

    int codeEnd = static_cast<int>(line.size());
    bool inSingle = false;
    bool inDouble = false;
    for (int i = 0; i < line.size(); ++i) {
        const QChar ch = line.at(i);
        if (ch == QLatin1Char('"') && !inSingle) {
            inDouble = !inDouble;
        } else if (ch == QLatin1Char('\'') && !inDouble) {
            inSingle = !inSingle;
        } else if (!inSingle && !inDouble && (ch == QLatin1Char(';') || ch == QLatin1Char('$'))) {
            codeEnd = i;
            break;
        }
    }

    const QString codePart = line.left(codeEnd);

    static const QRegularExpression compRe(
        QStringLiteral("^\\s*([RCLVIDQMXEFGHBKSTUWJ][A-Za-z0-9_]+)\\b"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression dotCmdRe(QStringLiteral("(^|\\s)(\\.[A-Za-z_][A-Za-z0-9_]*)"));
    static const QRegularExpression kwRe(
        QStringLiteral("\\b(dc|ac|tran|dec|lin|oct|sin|pulse|exp|pwl|sffm|param|params|run|write|"
                       "print|plot|meas|let|set|destroy|quit|end|endc|ends|gnd)\\b"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression numRe(
        QStringLiteral("\\b([0-9]+(?:\\.[0-9]+)?(?:[eE][+-]?[0-9]+|[TtGgMmKkUuNnPpFf]|Meg|meg)?)\\b"));
    static const QRegularExpression fnRe(QStringLiteral("\\b([A-Za-z_][A-Za-z0-9_]*)\\s*(?=\\()"));
    static const QRegularExpression strRe(QStringLiteral("\"[^\"]*\"|'[^']*'"));

    addRegexMatches(spans, codePart, compRe, 1, c.builtin, true, false);
    addRegexMatches(spans, codePart, numRe, 1, c.number, false, false);
    addRegexMatches(spans, codePart, kwRe, 1, c.accent, false, false);
    addRegexMatches(spans, codePart, fnRe, 1, c.func, false, false);
    addRegexMatches(spans, codePart, dotCmdRe, 2, c.keyword, true, false);
    addRegexMatches(spans, codePart, strRe, 0, c.string, false, false);

    if (codeEnd < line.size()) {
        spans.push_back({codeEnd, static_cast<int>(line.size()) - codeEnd, c.comment, false, true});
    }
    return spans;
}

QList<SyntaxSpan> highlightPythonLine(const QString &line, const SyntaxPalette &c) {
    QList<SyntaxSpan> spans;

    int codeEnd = static_cast<int>(line.size());
    bool inSingle = false;
    bool inDouble = false;
    for (int i = 0; i < line.size(); ++i) {
        const QChar ch = line.at(i);
        if (ch == QLatin1Char('\\') && (inSingle || inDouble)) {
            ++i;
            continue;
        }
        if (ch == QLatin1Char('"') && !inSingle) {
            inDouble = !inDouble;
        } else if (ch == QLatin1Char('\'') && !inDouble) {
            inSingle = !inSingle;
        } else if (!inSingle && !inDouble && ch == QLatin1Char('#')) {
            codeEnd = i;
            break;
        }
    }

    const QString codePart = line.left(codeEnd);

    static const QRegularExpression kwRe(
        QStringLiteral("\\b(and|as|assert|async|await|break|class|continue|def|del|elif|else|"
                       "except|False|finally|for|from|global|if|import|in|is|lambda|None|nonlocal|"
                       "not|or|pass|raise|return|True|try|while|with|yield)\\b"));
    static const QRegularExpression builtinRe(
        QStringLiteral("\\b(cct|cct_sym|cct_z|show|draw|show_nodal|eval_at|s_model|ac_model|"
                       "kill|transfer|thevenin|norton|impedance|admittance|simplify|poles|zeros|"
                       "omega|sympy|sp|np|print|len|range|float|int|str|list|dict|abs|complex)\\b"));
    static const QRegularExpression decoRe(QStringLiteral("^\\s*(@[A-Za-z_][A-Za-z0-9_\\.]*)"));
    static const QRegularExpression numRe(
        QStringLiteral("\\b(0[xX][0-9a-fA-F]+|[0-9]+(?:\\.[0-9]+)?(?:[eE][+-]?[0-9]+)?[jJ]?)\\b"));
    static const QRegularExpression fnRe(QStringLiteral("\\b([A-Za-z_][A-Za-z0-9_]*)\\s*(?=\\()"));
    static const QRegularExpression strRe(
        QStringLiteral("[fFrRbBuU]{0,2}(?:\"\"\"[^\"]*\"\"\"|'''[^']*'''|\"(?:\\\\.|[^\"\\\\])*\"|'(?:\\\\.|[^'\\\\])*')"));

    addRegexMatches(spans, codePart, numRe, 1, c.number, false, false);
    addRegexMatches(spans, codePart, fnRe, 1, c.func, false, false);
    addRegexMatches(spans, codePart, builtinRe, 1, c.builtin, false, false);
    addRegexMatches(spans, codePart, kwRe, 1, c.keyword, true, false);
    addRegexMatches(spans, codePart, decoRe, 1, c.accent, false, false);
    addRegexMatches(spans, codePart, strRe, 0, c.string, false, false);

    if (codeEnd < line.size()) {
        spans.push_back({codeEnd, static_cast<int>(line.size()) - codeEnd, c.comment, false, true});
    }
    return spans;
}

QList<SyntaxSpan> highlightLatexLine(const QString &line, const SyntaxPalette &c) {
    QList<SyntaxSpan> spans;

    int codeEnd = static_cast<int>(line.size());
    for (int i = 0; i < line.size(); ++i) {
        if (line.at(i) == QLatin1Char('%') && (i == 0 || line.at(i - 1) != QLatin1Char('\\'))) {
            codeEnd = i;
            break;
        }
    }

    const QString codePart = line.left(codeEnd);

    static const QRegularExpression envRe(
        QStringLiteral("(\\\\(?:begin|end))\\s*\\{([^\\}]+)\\}"));
    static const QRegularExpression cmdRe(QStringLiteral("(\\\\[A-Za-z@]+\\*?|\\\\[^A-Za-z\\s])"));
    static const QRegularExpression optRe(QStringLiteral("\\[[^\\]]*\\]"));
    static const QRegularExpression mathDelimRe(QStringLiteral("\\${1,2}"));
    static const QRegularExpression numRe(QStringLiteral("\\b([0-9]+(?:\\.[0-9]+)?)\\b"));

    addRegexMatches(spans, codePart, numRe, 1, c.number, false, false);
    addRegexMatches(spans, codePart, optRe, 0, c.string, false, false);
    addRegexMatches(spans, codePart, cmdRe, 1, c.keyword, true, false);
    addRegexMatches(spans, codePart, envRe, 2, c.builtin, true, false);
    addRegexMatches(spans, codePart, mathDelimRe, 0, c.accent, true, false);

    if (codeEnd < line.size()) {
        spans.push_back({codeEnd, static_cast<int>(line.size()) - codeEnd, c.comment, false, true});
    }
    return spans;
}

QList<SyntaxSpan> highlightEquationsLine(const QString &line, const SyntaxPalette &c) {
    QList<SyntaxSpan> spans;
    const QString trimmed = line.trimmed();
    if (trimmed.startsWith(QLatin1Char('*')) || trimmed.startsWith(QLatin1Char('#'))) {
        spans.push_back({0, static_cast<int>(line.size()), c.comment, false, true});
        return spans;
    }

    int codeEnd = static_cast<int>(line.size());
    for (int i = 0; i < line.size(); ++i) {
        const QChar ch = line.at(i);
        if (ch == QLatin1Char('#') || ch == QLatin1Char(';')) {
            codeEnd = i;
            break;
        }
    }

    const QString codePart = line.left(codeEnd);

    static const QRegularExpression lhsRe(
        QStringLiteral("^\\s*([A-Za-z_][A-Za-z0-9_]*)\\s*(?==[^=])"));
    static const QRegularExpression prefixRe(
        QStringLiteral("\\b(ac|tran|dc|op)\\."));
    static const QRegularExpression fnRe(
        QStringLiteral("\\b(dB|db|mag|abs|phase|arg|deg|rad|real|imag|conj|sqrt|sin|cos|tan|"
                       "log|log10|exp|rms|avg|mean|max|min|v|i)\\s*(?=\\()"));
    static const QRegularExpression numRe(
        QStringLiteral("\\b([0-9]+(?:\\.[0-9]+)?(?:[eE][+-]?[0-9]+|[TtGgMmKkUuNnPpFf]|Meg|meg)?)\\b"));

    addRegexMatches(spans, codePart, numRe, 1, c.number, false, false);
    addRegexMatches(spans, codePart, lhsRe, 1, c.builtin, true, false);
    addRegexMatches(spans, codePart, prefixRe, 1, c.accent, true, false);
    addRegexMatches(spans, codePart, fnRe, 1, c.func, true, false);

    if (codeEnd < line.size()) {
        spans.push_back({codeEnd, static_cast<int>(line.size()) - codeEnd, c.comment, false, true});
    }
    return spans;
}

QList<SyntaxSpan> highlightMarkdownLine(const QString &line, const SyntaxPalette &c) {
    QList<SyntaxSpan> spans;
    const QString trimmed = line.trimmed();
    if (trimmed.startsWith(QLatin1Char('#'))) {
        spans.push_back({0, static_cast<int>(line.size()), c.keyword, true, false});
        return spans;
    }
    if (trimmed.startsWith(QLatin1Char('>'))) {
        spans.push_back({0, static_cast<int>(line.size()), c.comment, false, true});
        return spans;
    }

    static const QRegularExpression codeRe(QStringLiteral("`[^`]+`"));
    static const QRegularExpression mathRe(QStringLiteral("\\$\\$[^$]+\\$\\$|\\$[^$]+\\$"));
    static const QRegularExpression boldRe(QStringLiteral("\\*\\*[^*]+\\*\\*"));
    static const QRegularExpression listRe(QStringLiteral("^\\s*([-*+]|[0-9]+\\.)\\s"));

    addRegexMatches(spans, line, listRe, 1, c.accent, true, false);
    addRegexMatches(spans, line, boldRe, 0, c.builtin, true, false);
    addRegexMatches(spans, line, codeRe, 0, c.string, false, false);
    addRegexMatches(spans, line, mathRe, 0, c.func, false, false);
    return spans;
}

} // namespace

FallbackSyntaxHighlightService::FallbackSyntaxHighlightService(QObject *parent)
    : ISyntaxHighlightService(parent) {}

QString FallbackSyntaxHighlightService::normalizeLanguage(const QString &language) {
    const QString key = language.trimmed().toLower();
    if (key.contains(QStringLiteral("python")) || key == QStringLiteral("py") ||
        key.contains(QStringLiteral("lcapy"))) {
        return QStringLiteral("Python");
    }
    if (key.contains(QStringLiteral("latex")) || key == QStringLiteral("tex") ||
        key.contains(QStringLiteral("circuitikz"))) {
        return QStringLiteral("LaTeX");
    }
    if (key.contains(QStringLiteral("equation")) || key == QStringLiteral("math")) {
        return QStringLiteral("Equations");
    }
    if (key.contains(QStringLiteral("markdown")) || key == QStringLiteral("md")) {
        return QStringLiteral("Markdown");
    }
    return QStringLiteral("SPICE");
}

QString FallbackSyntaxHighlightService::lineCommentPrefix(const QString &language) {
    const QString norm = normalizeLanguage(language);
    if (norm == QStringLiteral("Python") || norm == QStringLiteral("Equations")) {
        return QStringLiteral("# ");
    }
    if (norm == QStringLiteral("LaTeX")) {
        return QStringLiteral("% ");
    }
    if (norm == QStringLiteral("Markdown")) {
        return QStringLiteral("> ");
    }
    return QStringLiteral("* ");
}

EditorThemeColors FallbackSyntaxHighlightService::themeColors(
    const QPalette &fallbackPalette) const {
    EditorThemeColors c;
    const QColor base = fallbackPalette.color(QPalette::Base);
    const QColor text = fallbackPalette.color(QPalette::Text);
    const bool isDark = base.lightness() < 128;

    c.background = base;
    c.headerBackground = isDark ? base.lighter(125) : base.darker(106);
    c.border = fallbackPalette.color(QPalette::Mid);
    c.foreground = text;
    c.accent = fallbackPalette.color(QPalette::Highlight);
    c.muted = fallbackPalette.color(QPalette::PlaceholderText);
    if (!c.muted.isValid()) {
        c.muted = isDark ? QColor(145, 155, 168) : QColor(115, 125, 138);
    }
    c.themeName = isDark ? QStringLiteral("Qucs-SE Dark") : QStringLiteral("Qucs-SE Light");
    return c;
}

QList<SyntaxSpan> FallbackSyntaxHighlightService::highlightSingleLine(
    const QString &line,
    const QString &language,
    const QPalette &fallbackPalette) {
    const SyntaxPalette colors = syntaxColorsFor(fallbackPalette);
    const QString norm = normalizeLanguage(language);
    if (norm == QStringLiteral("Python")) {
        return highlightPythonLine(line, colors);
    }
    if (norm == QStringLiteral("LaTeX")) {
        return highlightLatexLine(line, colors);
    }
    if (norm == QStringLiteral("Equations")) {
        return highlightEquationsLine(line, colors);
    }
    if (norm == QStringLiteral("Markdown")) {
        return highlightMarkdownLine(line, colors);
    }
    return highlightSpiceLine(line, colors);
}

QList<HighlightedCodeLine> FallbackSyntaxHighlightService::highlight(
    const QString &code,
    const QString &language,
    const QPalette &fallbackPalette) const {
    static const QRegularExpression lineSplitRe(QStringLiteral("\\r?\\n"));
    QList<HighlightedCodeLine> result;
    const QStringList lines = code.split(lineSplitRe);
    result.reserve(lines.size());
    for (const QString &line : lines) {
        HighlightedCodeLine hl;
        hl.text = line;
        hl.spans = highlightSingleLine(line, language, fallbackPalette);
        result.push_back(std::move(hl));
    }
    return result;
}

} // namespace qucsse::integrations
