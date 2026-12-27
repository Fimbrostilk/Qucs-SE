#pragma once

#include "qucsse/integrations/syntax_highlight_service.h"

namespace qucsse::integrations {

class FallbackSyntaxHighlightService final : public ISyntaxHighlightService {
    Q_OBJECT

public:
    explicit FallbackSyntaxHighlightService(QObject *parent = nullptr);

    EditorThemeColors themeColors(const QPalette &fallbackPalette) const override;
    QList<HighlightedCodeLine> highlight(const QString &code,
                                         const QString &language,
                                         const QPalette &fallbackPalette) const override;

    static QString normalizeLanguage(const QString &language);
    static QString lineCommentPrefix(const QString &language);
    static QList<SyntaxSpan> highlightSingleLine(const QString &line,
                                                 const QString &language,
                                                 const QPalette &fallbackPalette);
};

} // namespace qucsse::integrations
