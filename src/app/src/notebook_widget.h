#pragma once

#include "qucsse/core/notebook_document.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QPair>
#include <QQueue>
#include <QString>
#include <QStringList>
#include <QWidget>

#include <functional>

class QAction;
class QComboBox;
class QLabel;
class QScrollArea;
class QToolBar;
class QToolButton;
class QVBoxLayout;

namespace qucsse::integrations {
class PythonBridge;
} // namespace qucsse::integrations

namespace qucsse::app {

class NotebookCellCard;

struct NotebookCircuitContext {
    QString circuitTitle;
    QJsonObject schematicJson;
    QStringList symbolPaths;
    QString lastRawPath;
    QString ngspiceExecutable;
};

class NotebookWidget : public QWidget {
    Q_OBJECT

public:
    explicit NotebookWidget(integrations::PythonBridge *pythonBridge, QWidget *parent = nullptr);

    using ContextProvider = std::function<NotebookCircuitContext()>;
    void setContextProvider(ContextProvider provider);
    void setLinkedCircuitTitle(const QString &title);
    void setViModeEnabled(bool enabled);
    void setScrollBarsVisible(bool visible);
    void syncExternalKernelId(const QString &kernelId);

    void newNotebook(const QString &circuitTitle = QString());
    bool loadFromFile(const QString &filePath, QString *errorMessage = nullptr);
    bool saveToFile(const QString &filePath = QString(), QString *errorMessage = nullptr);
    bool saveAsInteractive();
    bool confirmDiscardIfModified();
    void clearFilePath();

    QString filePath() const { return m_filePath; }
    QString displayTitle() const;
    bool isModified() const { return m_modified; }
    core::NotebookDocument collectDocument() const;

    void setStripOutputsOnSave(bool strip);
    bool stripOutputsOnSave() const { return m_stripOutputsOnSave; }

public slots:
    void insertCellAt(int index,
                      core::NotebookCellType type,
                      const QString &source = QString(),
                      bool focusEditor = true);
    void runSelectedCell(bool advanceToNext = false, bool insertBelow = false);
    void runAllCells();
    void interruptExecution();
    void restartKernel();
    void clearAllOutputs();
    void exportToPythonScript();
    void refreshAvailableKernels();

signals:
    void modifiedChanged(bool modified);
    void filePathChanged(const QString &filePath);
    void titleChanged(const QString &title);
    void statusMessageRequested(const QString &message);
    void canvasActionsRequested(const QJsonArray &actions);
    void kernelChanged(const QString &kernelId);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void loadDocument(const core::NotebookDocument &doc);
    void rebuildCellCards();
    NotebookCellCard *createCellCard(const core::NotebookCell &cell);
    void selectCellIndex(int index, bool focusEditor = false);
    int indexOfCard(const NotebookCellCard *card) const;
    void moveCell(int fromIndex, int toIndex);
    void deleteCell(int index);
    void toggleCellType(int index);
    void openCellInFullEditor(int index);
    void runCellIndex(int index, bool advanceToNext, bool insertBelow);
    void enqueueCellExecution(int index);
    void startNextQueuedCell();
    void onStreamEvent(quint64 requestId, const QString &eventType, const QJsonObject &payload);
    void onBridgeResponse(quint64 requestId, const QJsonObject &result, const QString &error);
    void onKernelSelectionChanged(int comboIndex);
    void renderMarkdownLatexAsync(NotebookCellCard *card);
    void markModified(bool modified = true);
    void updateKernelBadge();
    void updateLinkedBadge();

    integrations::PythonBridge *m_pythonBridge = nullptr;
    ContextProvider m_contextProvider;

    QToolBar *m_toolbar = nullptr;
    QToolButton *m_stripToggleBtn = nullptr;
    QComboBox *m_kernelCombo = nullptr;
    QLabel *m_kernelStatusLabel = nullptr;
    QLabel *m_linkedCircuitLabel = nullptr;

    QScrollArea *m_scrollArea = nullptr;
    QWidget *m_cellsContainer = nullptr;
    QVBoxLayout *m_cellsLayout = nullptr;
    QList<NotebookCellCard *> m_cards;

    core::NotebookDocument m_document;
    QString m_filePath;
    QString m_linkedCircuitTitle;
    bool m_modified = false;
    bool m_viMode = false;
    bool m_stripOutputsOnSave = false;
    bool m_showScrollBars = true;
    int m_selectedIndex = -1;
    qint64 m_lastDPressMs = 0;
    QString m_lastDPressCellId;

    // Async execution tracking
    QString m_activeKernelId = QStringLiteral("builtin");
    quint64 m_activeExecReqId = 0;
    QString m_activeExecCellId;
    QQueue<QString> m_execQueue;
    QMap<quint64, QPair<QString, int>> m_pendingMdSvgReqs;
    quint64 m_pendingResetReqId = 0;
    quint64 m_pendingListKernelsReqId = 0;
    quint64 m_pendingSetKernelReqId = 0;
};

} // namespace qucsse::app
