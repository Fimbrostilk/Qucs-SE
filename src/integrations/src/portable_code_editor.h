#pragma once

#include "editor_shared_helpers.h"

#include <QList>
#include <QPlainTextEdit>
#include <QString>
#include <QTextEdit>

#include <functional>

class QCompleter;
class QStringListModel;

namespace qucsse::integrations {

enum class ViMode {
    Normal,
    Insert,
    Visual,
    VisualLine,
};

// Kate-inspired QPlainTextEdit with line numbers, syntax highlighting, bracket matching,
// auto-indent, contextual autocompletion, and full VI modal editing.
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

    explicit PortableCodeEditor(QWidget *parent = nullptr);

    std::function<void()> onStateChanged;
    std::function<void(QChar)> onViCommandRequested; // ':' or '/'
    std::function<void(bool)> onFindRequested;       // withReplace
    std::function<void()> onGoToLineRequested;
    std::function<void(const QString &)> onStatusMessage;
    std::function<void(bool)> onRepeatSearch;        // forward

    void applyConfig(const PortableEditorConfig &cfg);
    const PortableEditorConfig &config() const { return m_config; }

    void setLanguage(const QString &language);
    QString language() const { return m_language; }

    void setViModeEnabled(bool enabled);
    bool viModeEnabled() const { return m_viEnabled; }
    ViMode viMode() const { return m_viMode; }
    QString viModeBadgeText() const;

    void setSearchHighlights(const QList<QTextEdit::ExtraSelection> &selections);
    void clearSearchHighlights();
    void toggleLineComment();

    int lineNumberAreaWidth() const;
    void paintLineNumberArea(QPaintEvent *event);

protected:
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    void updateLineNumberAreaWidth(int newBlockCount);
    void updateLineNumberArea(const QRect &rect, int dy);
    void updateCursorAppearance();
    void refreshExtraSelections();
    QString completionPrefixUnderCursor() const;
    void triggerCompleter(bool forcePopup);
    void insertCompletion(const QString &completion);

    // VI modal helpers
    int consumeCount();
    void enterInsertMode();
    void enterNormalMode();
    void updateVisualLineSelection();
    void yankText(const QString &txt, bool linewise);
    void deleteLines(int count, bool intoInsert);
    void yankLines(int count);
    void pasteRegister(bool after);
    bool handleViNonInsertKey(QKeyEvent *event);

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

} // namespace qucsse::integrations
