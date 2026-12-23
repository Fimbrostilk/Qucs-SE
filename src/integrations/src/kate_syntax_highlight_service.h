#pragma once

#include "qucsse/integrations/syntax_highlight_service.h"

#include <KSyntaxHighlighting/Repository>

namespace qucsse::integrations {

class KateSyntaxHighlightService final : public ISyntaxHighlightService {
    Q_OBJECT

public:
    explicit KateSyntaxHighlightService(QObject *parent = nullptr);

    EditorThemeColors themeColors(const QPalette &fallbackPalette) const override;
    QList<HighlightedCodeLine> highlight(const QString &code,
                                         const QString &language,
                                         const QPalette &fallbackPalette) const override;

private:
    KSyntaxHighlighting::Repository m_repository;
};

} // namespace qucsse::integrations
