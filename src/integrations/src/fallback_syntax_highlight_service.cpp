#include "fallback_syntax_highlight_service.h"

#include <QRegularExpression>

namespace qucsse::integrations {

FallbackSyntaxHighlightService::FallbackSyntaxHighlightService(QObject *parent)
    : ISyntaxHighlightService(parent) {}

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
    c.themeName = isDark ? QStringLiteral("System Dark") : QStringLiteral("System Light");
    return c;
}

QList<HighlightedCodeLine> FallbackSyntaxHighlightService::highlight(
    const QString &code,
    const QString & /*language*/,
    const QPalette &fallbackPalette) const {
    const EditorThemeColors theme = themeColors(fallbackPalette);
    const bool isDark = theme.background.lightness() < 128;

    const QColor directiveColor = isDark ? QColor(118, 185, 255) : QColor(16, 92, 184);
    const QColor commentColor = isDark ? QColor(126, 158, 126) : QColor(92, 126, 92);
    const QColor numberColor = isDark ? QColor(246, 179, 107) : QColor(178, 86, 16);
    const QColor stringColor = isDark ? QColor(229, 138, 138) : QColor(168, 42, 42);
    const QColor funcColor = isDark ? QColor(187, 146, 255) : QColor(110, 56, 176);

    static const QRegularExpression dotCmdRe(QStringLiteral("(^|\\s)(\\.[A-Za-z_][A-Za-z0-9_]*)"));
    static const QRegularExpression numRe(
        QStringLiteral("\\b([0-9]+(?:\\.[0-9]+)?(?:[eE][+-]?[0-9]+|[TtGgMmKkUuNnPpFf]|Meg|meg)?)\\b"));
    static const QRegularExpression strRe(QStringLiteral("\"[^\"]*\"|'[^']*'"));
    static const QRegularExpression fnRe(QStringLiteral("\\b([A-Za-z_][A-Za-z0-9_]*)\\s*(?=\\()"));

    QList<HighlightedCodeLine> result;
    const QStringList lines = code.split(QRegularExpression(QStringLiteral("\\r?\\n")));
    for (const QString &line : lines) {
        HighlightedCodeLine hl;
        hl.text = line;

        const QString trimmed = line.trimmed();
        if (trimmed.startsWith(QLatin1Char('*'))) {
            hl.spans.push_back({0, static_cast<int>(line.size()), commentColor, false, true});
            result.push_back(std::move(hl));
            continue;
        }

        // Split off inline comment starting with ';' or '$'
        int codeEnd = static_cast<int>(line.size());
        bool inQuote = false;
        for (int i = 0; i < line.size(); ++i) {
            const QChar ch = line.at(i);
            if (ch == QLatin1Char('"') || ch == QLatin1Char('\'')) {
                inQuote = !inQuote;
            } else if (!inQuote && (ch == QLatin1Char(';') || ch == QLatin1Char('$'))) {
                codeEnd = i;
                break;
            }
        }

        const QString codePart = line.left(codeEnd);

        auto addMatches = [&](const QRegularExpression &re, int group, const QColor &col,
                              bool bold, bool italic) {
            auto it = re.globalMatch(codePart);
            while (it.hasNext()) {
                const auto m = it.next();
                hl.spans.push_back({static_cast<int>(m.capturedStart(group)),
                                    static_cast<int>(m.capturedLength(group)), col, bold, italic});
            }
        };

        addMatches(numRe, 1, numberColor, false, false);
        addMatches(fnRe, 1, funcColor, false, false);
        addMatches(dotCmdRe, 2, directiveColor, true, false);
        addMatches(strRe, 0, stringColor, false, false);

        if (codeEnd < line.size()) {
            hl.spans.push_back({codeEnd, static_cast<int>(line.size()) - codeEnd, commentColor,
                                false, true});
        }

        result.push_back(std::move(hl));
    }
    return result;
}

} // namespace qucsse::integrations
