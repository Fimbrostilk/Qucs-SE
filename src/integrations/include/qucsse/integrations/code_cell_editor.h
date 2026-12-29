#pragma once

#include <QPlainTextEdit>
#include <QString>

class QCompleter;
class QStringListModel;
class QSyntaxHighlighter;

namespace qucsse::integrations {

// Lightweight auto-sizing code editor tailored for Jupyter Notebook cells.
// Shares multi-language syntax highlighting, PortableEditorConfig settings, line numbers,
// bracket matching, auto-indent, contextual autocompletion, Ctrl+/ comments, and VI mode.
class CodeCellEditor : public QPlainTextEdit {
    Q_OBJECT

public:
    explicit CodeCellEditor(QWidget *parent = nullptr);
    ~CodeCellEditor() override;

    void setLanguage(const QString &language);
    QString language() const { return m_language; }

    void setViModeEnabled(bool enabled);
    bool viModeEnabled() const { return m_viEnabled; }
    QString viModeStatusText() const;

    void setLineNumbersVisible(bool visible);
    void toggleLineComment();
    void updateAutoHeight();

    QSize sizeHint() const override;

signals:
    void runCellRequested(bool advanceToNext, bool insertBelow);
    void escapeToCommandModeRequested();
    void viModeStatusChanged(const QString &status);
    void cellFocused();

protected:
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    class Gutter;
    friend class Gutter;

    void applyStoredConfig();
    int gutterWidth() const;
    void paintGutter(QPaintEvent *event);
    void updateGutterWidth();
    void updateGutter(const QRect &rect, int dy);
    void updateCursorAppearance();
    void refreshCurrentLineHighlight();
    QString completionPrefix() const;
    void triggerCompleter(bool forcePopup);
    void insertCompletion(const QString &completion);
    bool handleViNonInsertKey(QKeyEvent *event);

    Gutter *m_gutter = nullptr;
    QSyntaxHighlighter *m_highlighter = nullptr;
    QStringListModel *m_completionModel = nullptr;
    QCompleter *m_completer = nullptr;

    QString m_language = QStringLiteral("Python");
    bool m_showLineNumbers = true;
    bool m_lineNumbersExplicit = false;
    bool m_highlightCurrentLine = true;
    bool m_highlightMatchingBrackets = true;
    bool m_autoIndent = true;
    bool m_useSpacesForTabs = true;
    bool m_autoComplete = true;
    int m_tabWidth = 4;

    bool m_viEnabled = false;
    bool m_viInsert = false;
    QChar m_viPendingOp;
    QString m_viRegister;
    bool m_viRegisterLinewise = false;
};

} // namespace qucsse::integrations
