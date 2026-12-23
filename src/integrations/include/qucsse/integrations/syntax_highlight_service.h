#pragma once

#include <QColor>
#include <QList>
#include <QObject>
#include <QPalette>
#include <QString>

namespace qucsse::integrations {

struct SyntaxSpan {
    int start = 0;
    int length = 0;
    QColor color;
    bool bold = false;
    bool italic = false;
};

struct HighlightedCodeLine {
    QString text;
    QList<SyntaxSpan> spans;
};

struct EditorThemeColors {
    QColor background;
    QColor headerBackground;
    QColor border;
    QColor foreground;
    QColor accent;
    QColor muted;
    QString themeName;
};

class ISyntaxHighlightService : public QObject {
    Q_OBJECT

public:
    explicit ISyntaxHighlightService(QObject *parent = nullptr) : QObject(parent) {}
    ~ISyntaxHighlightService() override = default;

    virtual EditorThemeColors themeColors(const QPalette &fallbackPalette) const = 0;
    virtual QList<HighlightedCodeLine> highlight(const QString &code,
                                                 const QString &language,
                                                 const QPalette &fallbackPalette) const = 0;

signals:
    void themeChanged();
};

ISyntaxHighlightService *createSyntaxHighlightService(QObject *parent = nullptr);

} // namespace qucsse::integrations
