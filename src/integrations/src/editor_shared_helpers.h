#pragma once

#include <QColor>
#include <QList>
#include <QObject>
#include <QPalette>
#include <QString>
#include <QStringList>
#include <QSyntaxHighlighter>
#include <QTextBlock>
#include <QTextEdit>

#include <functional>
#include <utility>

class QPlainTextEdit;
class QTextDocument;
class QWidget;

namespace qucsse::integrations {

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

    QString indentUnit() const;
    static PortableEditorConfig load();
    void save() const;
};

class PortableEditorConfigHub final : public QObject {
public:
    static PortableEditorConfigHub &instance();

    void notifyConfigChanged();
    void addListener(const void *key, std::function<void()> cb);
    void removeListener(const void *key);

private:
    QList<std::pair<const void *, std::function<void()>>> m_listeners;
};

class PortableSyntaxHighlighter final : public QSyntaxHighlighter {
public:
    explicit PortableSyntaxHighlighter(QTextDocument *doc, QWidget *paletteSource);

    void setLanguage(const QString &language);
    QString language() const { return m_language; }

protected:
    void highlightBlock(const QString &text) override;

private:
    QWidget *m_paletteSource = nullptr;
    QString m_language = QStringLiteral("SPICE");
};

QStringList completionsForLanguage(const QString &language, bool includeNotebookHelpers = false);

bool isOpenBracket(QChar ch);
bool isCloseBracket(QChar ch);
int findMatchingBracketPos(const QString &docText, int pos);

void appendMatchingBracketSelections(QPlainTextEdit *edit,
                                     const QPalette &pal,
                                     QList<QTextEdit::ExtraSelection> &out);

void toggleLineCommentOnEdit(QPlainTextEdit *edit, const QString &language);
void unindentBlock(const QTextBlock &block, int tabWidth);
void indentSelectionOrTabOnEdit(QPlainTextEdit *edit,
                                bool indent,
                                const PortableEditorConfig &cfg);
void autoIndentReturnOnEdit(QPlainTextEdit *edit,
                            const QString &language,
                            const PortableEditorConfig &cfg);

// Deletes `count` whole lines starting at the cursor block.
// When `intoInsert` is true (`cc` / `2cc`), leaves one empty line for typing.
// When `intoInsert` is false (`dd` / `2dd`), deletes the trailing or preceding newline cleanly
// so deleting the last line of a multi-line buffer does not leave an empty trailing line.
void deleteLinesOnEdit(QPlainTextEdit *edit,
                       int count,
                       bool intoInsert,
                       QString &outYankedText);

} // namespace qucsse::integrations
