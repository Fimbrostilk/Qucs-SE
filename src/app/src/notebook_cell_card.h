#pragma once

#include "qucsse/core/notebook_document.h"

#include <QFrame>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include <functional>

class QLabel;
class QPlainTextEdit;
class QTextBrowser;
class QToolButton;
class QVBoxLayout;

namespace qucsse::integrations {
class CodeCellEditor;
} // namespace qucsse::integrations

namespace qucsse::app {

class SvgPreviewCanvas;

class NotebookCellCard final : public QFrame {
    Q_OBJECT

public:
    explicit NotebookCellCard(const core::NotebookCell &cell,
                              bool viMode,
                              QWidget *parent = nullptr);

    static QStringList extractDisplayLatexBlocks(const QString &markdown);
    static QString stripDisplayLatexForMarkdown(const QString &markdown);

    std::function<void()> onSelected;
    std::function<void()> onContentChanged;
    std::function<void(bool, bool)> onRunRequested;
    std::function<void(int)> onMoveRequested;
    std::function<void()> onDeleteRequested;
    std::function<void()> onToggleTypeRequested;
    std::function<void()> onFullEditorRequested;

    const QString &cellId() const { return m_cellId; }
    core::NotebookCellType cellType() const { return m_cellType; }
    integrations::CodeCellEditor *editor() const { return m_editor; }
    QString source() const;
    void setSource(const QString &src);

    void setSelected(bool sel);
    void setRunning(bool running);
    void setViModeEnabled(bool enabled);
    void setCellType(core::NotebookCellType type);

    bool isMarkdownRendered() const;
    void setMarkdownRendered(bool rendered);
    void setMarkdownMathSvg(int index, const QString &svgText);

    void beginStreamingExecution();
    void appendLiveStream(const QString &streamName, const QString &text);
    void setExecutionResult(int executionCount, const QList<core::NotebookOutput> &outputs);
    void clearOutputs();

    core::NotebookCell toModel() const;

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void updateHeaderVisuals();
    void updateBorderStyle();
    void updateMarkdownBrowserHeight();
    void rebuildOutputsUi();

    QString m_cellId;
    core::NotebookCellType m_cellType = core::NotebookCellType::Code;
    int m_executionCount = -1;
    QList<core::NotebookOutput> m_outputs;
    QJsonObject m_metadata;
    bool m_selected = false;
    bool m_running = false;

    QLabel *m_execLabel = nullptr;
    QLabel *m_viStatusLabel = nullptr;
    QToolButton *m_runBtn = nullptr;
    QToolButton *m_upBtn = nullptr;
    QToolButton *m_downBtn = nullptr;
    QToolButton *m_fullEditBtn = nullptr;
    QToolButton *m_typeToggleBtn = nullptr;
    QToolButton *m_deleteBtn = nullptr;
    integrations::CodeCellEditor *m_editor = nullptr;
    QWidget *m_mdPreviewContainer = nullptr;
    QTextBrowser *m_mdBrowser = nullptr;
    QWidget *m_mdMathContainer = nullptr;
    QVBoxLayout *m_mdMathLayout = nullptr;
    QList<SvgPreviewCanvas *> m_mdMathSvgs;
    QWidget *m_outputContainer = nullptr;
    QVBoxLayout *m_outputLayout = nullptr;
    QPlainTextEdit *m_liveStreamLabel = nullptr;
};

} // namespace qucsse::app
