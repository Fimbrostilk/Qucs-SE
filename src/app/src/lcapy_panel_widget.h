#pragma once

#include "qucsse/core/schematic_document.h"
#include "qucsse/core/symbol_library.h"
#include "qucsse/integrations/python_bridge.h"

#include <QJsonObject>
#include <QMap>
#include <QStringList>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QScrollArea;
class QTabWidget;

namespace qucsse::app {

class SvgPreviewCanvas;

class LcapyPanelWidget : public QWidget {
    Q_OBJECT

public:
    explicit LcapyPanelWidget(integrations::PythonBridge *bridge, QWidget *parent = nullptr);

    void setSchematicContext(const core::SchematicDocument &doc,
                             const core::SymbolLibrary &library,
                             const QStringList &symbolSearchPaths);
    void setScrollBarsVisible(bool visible);

    void refreshExports();
    void showCircuiTikzTab();
    void loadSymbolicCardForEdit(const core::SymbolicCardInstance &card);
    void rehydrateCardSvgs(const QList<core::SymbolicCardInstance> &cards);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

signals:
    void openTextInEditorRequested(const QString &text, const QString &highlightingMode);
    void embedSymbolicCardRequested(const qucsse::core::SymbolicCardInstance &card);
    void updateSymbolicCardRequested(const qucsse::core::SymbolicCardInstance &card);
    void symbolicCardSvgRendered(const QString &cardId, const QString &svg);
    void configurePythonRequested();
    void statusMessageRequested(const QString &message);

private slots:
    void onEnvironmentReady(const qucsse::integrations::PythonEnvironmentInfo &info);
    void onBridgeResponse(quint64 requestId, const QJsonObject &result, const QString &error);
    void onAnalysisTypeChanged();
    void runSymbolicAnalysis();
    void requestLcapyExport();
    void requestCircuiTikzExport();
    void renderCircuiTikzSvg();
    void exportCircuiTikzToFile();
    void saveLcapyScriptToFile();
    void emitEmbedSymbolicCard(bool updateExisting);

private:
    core::SymbolicCardInstance buildCurrentSymbolicCard(const QString &existingId = QString()) const;
    QJsonObject baseRequestParams() const;
    QString currentThemeForegroundHex() const;
    void updateNodeSelectors(const QStringList &nets);
    void updateLcapyTextDisplay();

    integrations::PythonBridge *m_bridge = nullptr;
    QJsonObject m_cachedSchematicJson;
    QStringList m_symbolPaths;
    QString m_documentTitle;
    QString m_lastLcapyNetlist;
    QString m_lastLcapyScript;
    QString m_lastSymbolicLatex;
    QString m_lastSymbolicText;
    QString m_lastSymbolicSvg;
    QString m_editingCardId;
    QPointF m_editingCardPos;
    bool m_hasLatexSvgSupport = false;

    quint64 m_pendingAnalysisId = 0;
    quint64 m_pendingLcapyId = 0;
    quint64 m_pendingCircuitikzId = 0;
    quint64 m_pendingSvgId = 0;
    QMap<quint64, QString> m_pendingCardSvgIds;

    QComboBox *m_valueModeCombo = nullptr;
    QLabel *m_envStatusLabel = nullptr;
    QTabWidget *m_tabs = nullptr;

    // Tab 1: Symbolic Analysis
    QComboBox *m_analysisTypeCombo = nullptr;
    QLabel *m_nodePosLabel = nullptr;
    QComboBox *m_nodePosCombo = nullptr;
    QLabel *m_nodeNegLabel = nullptr;
    QComboBox *m_nodeNegCombo = nullptr;
    QLabel *m_inPosLabel = nullptr;
    QComboBox *m_inPosCombo = nullptr;
    QLabel *m_inNegLabel = nullptr;
    QComboBox *m_inNegCombo = nullptr;
    QCheckBox *m_removePortSourcesCheck = nullptr;
    QComboBox *m_omegaUnitCombo = nullptr;
    QLineEdit *m_omegaEdit = nullptr;
    QCheckBox *m_renderMathSvgCheck = nullptr;
    QPushButton *m_computeBtn = nullptr;
    QPushButton *m_embedCardBtn = nullptr;
    QPushButton *m_updateCardBtn = nullptr;
    QScrollArea *m_mathSvgScroll = nullptr;
    SvgPreviewCanvas *m_mathSvgView = nullptr;
    QPlainTextEdit *m_symbolicOutputEdit = nullptr;

    // Tab 2: Lcapy Netlist / Script
    QCheckBox *m_fullScriptCheck = nullptr;
    QPlainTextEdit *m_lcapyEdit = nullptr;

    // Tab 3: LaTeX / CircuiTikZ
    QCheckBox *m_standaloneTexCheck = nullptr;
    QPlainTextEdit *m_circuitikzEdit = nullptr;
    QScrollArea *m_circuitikzSvgScroll = nullptr;
    SvgPreviewCanvas *m_circuitikzSvgView = nullptr;
    QLabel *m_circuitikzStatusLabel = nullptr;
};

} // namespace qucsse::app
