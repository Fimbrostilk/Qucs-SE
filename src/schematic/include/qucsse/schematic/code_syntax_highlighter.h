#pragma once

#include <QColor>
#include <QList>
#include <QPalette>
#include <QString>

namespace qucsse::schematic {

struct CodeColorSpan {
    int start = 0;
    int length = 0;
    QColor color;
    bool bold = false;
    bool italic = false;
};

struct HighlightedCodeLine {
    QString text;
    QList<CodeColorSpan> spans;
};

struct CodeCardTheme {
    QColor background;
    QColor headerBackground;
    QColor border;
    QColor foreground;
    QColor accent;
    QColor muted;
};

class ICodeSyntaxProvider {
public:
    virtual ~ICodeSyntaxProvider() = default;

    virtual CodeCardTheme theme(const QPalette &fallbackPalette) const = 0;
    virtual QList<HighlightedCodeLine> highlightSpice(const QString &code,
                                                      const QPalette &fallbackPalette) const = 0;
    virtual QList<HighlightedCodeLine> highlightCode(const QString &code,
                                                     const QString &mode,
                                                     const QPalette &fallbackPalette) const {
        Q_UNUSED(mode);
        return highlightSpice(code, fallbackPalette);
    }
};

} // namespace qucsse::schematic
