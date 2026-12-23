#include "kate_syntax_highlight_service.h"

#include "fallback_syntax_highlight_service.h"

#include <KSyntaxHighlighting/AbstractHighlighter>
#include <KSyntaxHighlighting/Definition>
#include <KSyntaxHighlighting/Format>
#include <KSyntaxHighlighting/State>
#include <KSyntaxHighlighting/Theme>
#include <KTextEditor/Editor>

#include <QRegularExpression>

namespace qucsse::integrations {

namespace {

KSyntaxHighlighting::Theme activeKateTheme(const KSyntaxHighlighting::Repository &repo,
                                           const QPalette &fallbackPalette) {
    if (auto *editor = KTextEditor::Editor::instance()) {
        const KSyntaxHighlighting::Theme t = editor->theme();
        if (t.isValid()) {
            return t;
        }
    }
    return repo.themeForPalette(fallbackPalette);
}

class LineSpanCollector final : public KSyntaxHighlighting::AbstractHighlighter {
public:
    explicit LineSpanCollector(const KSyntaxHighlighting::Theme &theme) : m_theme(theme) {
        setTheme(theme);
    }

    QList<SyntaxSpan> highlightSingleLine(const QString &line, KSyntaxHighlighting::State &state) {
        m_spans.clear();
        state = highlightLine(line, state);
        return m_spans;
    }

protected:
    void applyFormat(int offset, int length, const KSyntaxHighlighting::Format &format) override {
        if (length <= 0) {
            return;
        }
        SyntaxSpan span;
        span.start = offset;
        span.length = length;
        if (format.hasTextColor(m_theme)) {
            span.color = format.textColor(m_theme);
        } else {
            span.color = QColor(m_theme.textColor(KSyntaxHighlighting::Theme::Normal));
        }
        span.bold = format.isBold(m_theme);
        span.italic = format.isItalic(m_theme);
        m_spans.push_back(std::move(span));
    }

private:
    KSyntaxHighlighting::Theme m_theme;
    QList<SyntaxSpan> m_spans;
};

} // namespace

KateSyntaxHighlightService::KateSyntaxHighlightService(QObject *parent)
    : ISyntaxHighlightService(parent) {
    if (auto *editor = KTextEditor::Editor::instance()) {
        connect(editor, &KTextEditor::Editor::configChanged, this,
                [this](KTextEditor::Editor *) { emit themeChanged(); });
    }
}

EditorThemeColors KateSyntaxHighlightService::themeColors(const QPalette &fallbackPalette) const {
    const KSyntaxHighlighting::Theme theme = activeKateTheme(m_repository, fallbackPalette);
    if (!theme.isValid()) {
        FallbackSyntaxHighlightService fb;
        return fb.themeColors(fallbackPalette);
    }

    EditorThemeColors c;
    c.background = QColor(theme.editorColor(KSyntaxHighlighting::Theme::BackgroundColor));
    if (!c.background.isValid()) {
        c.background = fallbackPalette.color(QPalette::Base);
    }
    const bool isDark = c.background.lightness() < 128;

    c.headerBackground = QColor(theme.editorColor(KSyntaxHighlighting::Theme::IconBorder));
    if (!c.headerBackground.isValid() || c.headerBackground == c.background) {
        c.headerBackground = isDark ? c.background.lighter(122) : c.background.darker(106);
    }

    c.border = QColor(theme.editorColor(KSyntaxHighlighting::Theme::Separator));
    if (!c.border.isValid()) {
        c.border = fallbackPalette.color(QPalette::Mid);
    }

    c.foreground = QColor(theme.textColor(KSyntaxHighlighting::Theme::Normal));
    if (!c.foreground.isValid()) {
        c.foreground = fallbackPalette.color(QPalette::Text);
    }

    c.accent = QColor(theme.textColor(KSyntaxHighlighting::Theme::Keyword));
    if (!c.accent.isValid()) {
        c.accent = fallbackPalette.color(QPalette::Highlight);
    }

    c.muted = QColor(theme.textColor(KSyntaxHighlighting::Theme::Comment));
    if (!c.muted.isValid()) {
        c.muted = fallbackPalette.color(QPalette::Mid);
    }

    c.themeName = theme.name();
    return c;
}

QList<HighlightedCodeLine> KateSyntaxHighlightService::highlight(
    const QString &code,
    const QString &language,
    const QPalette &fallbackPalette) const {
    const KSyntaxHighlighting::Theme theme = activeKateTheme(m_repository, fallbackPalette);
    KSyntaxHighlighting::Definition def = m_repository.definitionForName(language);
    if (!def.isValid() && language.compare(QStringLiteral("SPICE"), Qt::CaseInsensitive) == 0) {
        def = m_repository.definitionForFileName(QStringLiteral("circuit.cir"));
    }

    if (!theme.isValid() || !def.isValid()) {
        FallbackSyntaxHighlightService fb;
        return fb.highlight(code, language, fallbackPalette);
    }

    LineSpanCollector collector(theme);
    collector.setDefinition(def);

    KSyntaxHighlighting::State state;
    QList<HighlightedCodeLine> result;
    const QStringList lines = code.split(QRegularExpression(QStringLiteral("\\r?\\n")));
    for (const QString &line : lines) {
        HighlightedCodeLine hl;
        hl.text = line;
        hl.spans = collector.highlightSingleLine(line, state);
        result.push_back(std::move(hl));
    }
    return result;
}

} // namespace qucsse::integrations
