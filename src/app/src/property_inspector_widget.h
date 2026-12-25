#pragma once

#include "qucsse/core/schematic_document.h"
#include "qucsse/core/symbol_definition.h"

#include <QString>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QScrollArea;
class QSpinBox;
class QStackedWidget;
class QTableWidget;
class QTimer;

namespace qucsse::integrations {
class ITextEditorHost;
} // namespace qucsse::integrations

namespace qucsse::app {

class PropertyInspectorWidget : public QWidget {
    Q_OBJECT

public:
    explicit PropertyInspectorWidget(QWidget *parent = nullptr);

    void setScrollBarsVisible(bool visible);
    void setKateViMode(bool enabled);

    void showComponent(const core::ComponentInstance &comp, const core::SymbolDefinition *symbol);
    void showCodeBlock(const core::CodeBlockInstance &block);
    void showResultTable(const core::ResultTableInstance &table);
    void showSymbolicCard(const core::SymbolicCardInstance &card);
    void showLabel(const core::NetLabel &label);
    void showDocument(const QString &title, int codeBlockCount);

    bool isSelfUpdating() const { return m_selfUpdating; }

signals:
    void componentInstanceEdited(const core::ComponentInstance &updated, bool mergeable);
    void codeBlockEdited(const core::CodeBlockInstance &updated, bool mergeable);
    void resultTableEdited(const core::ResultTableInstance &updated, bool mergeable);
    void symbolicCardEdited(const core::SymbolicCardInstance &updated, bool mergeable);
    void labelEdited(const QString &labelId, const QString &name, bool mergeable);
    void documentTitleEdited(const QString &title, bool mergeable);
    void addCodeBlockRequested(const QString &title,
                               const QString &initialCode,
                               core::CodeBlockPlacement placement);

private slots:
    void flushComponentEdit();
    void flushCodeBlockEdit();
    void flushResultTableEdit();
    void flushSymbolicCardEdit();
    void flushTexBlockEdit();
    void flushLabelEdit();
    void flushDocumentEdit();

private:
    enum PageIndex {
        PageDocument = 0,
        PageComponent = 1,
        PageCodeBlock = 2,
        PageLabel = 3,
        PageResultTable = 4,
        PageDisplayCard = 5,
        PageTexBlock = 6,
    };

    void setupDocumentPage();
    void setupComponentPage();
    void setupCodeBlockPage();
    void setupLabelPage();
    void setupResultTablePage();
    void setupDisplayCardPage();
    void setupTexBlockPage();

    void scheduleComponentEdit(bool immediate = false);
    void scheduleCodeBlockEdit(bool immediate = false);
    void scheduleResultTableEdit(bool immediate = false);
    void scheduleDisplayCardEdit(bool immediate = false);
    void scheduleTexBlockEdit(bool immediate = false);
    void scheduleLabelEdit(bool immediate = false);
    void scheduleDocumentEdit(bool immediate = false);

    core::ComponentInstance collectComponentState() const;
    core::CodeBlockInstance collectCodeBlockState() const;
    core::ResultTableInstance collectResultTableState() const;
    core::SymbolicCardInstance collectDisplayCardState() const;
    core::SymbolicCardInstance collectTexBlockState() const;

    bool m_loadingUi = false;
    bool m_selfUpdating = false;
    bool m_showScrollBars = true;

    QScrollArea *m_scrollArea = nullptr;
    QStackedWidget *m_stack = nullptr;

    // Document page
    QLineEdit *m_docTitleEdit = nullptr;
    QLabel *m_docSummaryLabel = nullptr;
    QComboBox *m_docNewBlockTplCombo = nullptr;
    QTimer *m_docTimer = nullptr;

    // Component page (full parity with ComponentPropertiesDialog)
    core::ComponentInstance m_activeComponent;
    const core::SymbolDefinition *m_activeSymbol = nullptr;
    QLabel *m_compSymNameLabel = nullptr;
    QLabel *m_compSymMetaLabel = nullptr;
    QLineEdit *m_compDesignatorEdit = nullptr;
    QComboBox *m_compRotationCombo = nullptr;
    QCheckBox *m_compMirrorCheck = nullptr;
    QPushButton *m_compResetLabelBtn = nullptr;
    QCheckBox *m_compShowDesignatorCheck = nullptr;
    QCheckBox *m_compShowValueCheck = nullptr;
    QCheckBox *m_compShowAnnotationCheck = nullptr;
    QPlainTextEdit *m_compAnnotationEdit = nullptr;
    QLabel *m_compBadgeLabel = nullptr;
    QComboBox *m_compBadgeCombo = nullptr;
    QTableWidget *m_compParamsTable = nullptr;
    QLabel *m_compSpiceTemplateLabel = nullptr;
    QTimer *m_compTimer = nullptr;

    // Code block page (full parity with CodeBlockPropertiesDialog + embedded Kate)
    core::CodeBlockInstance m_activeCodeBlock;
    QLineEdit *m_cbTitleEdit = nullptr;
    QComboBox *m_cbKindCombo = nullptr;
    QCheckBox *m_cbShowCodeCheck = nullptr;
    QCheckBox *m_cbEnabledCheck = nullptr;
    QComboBox *m_cbPlacementCombo = nullptr;
    QSpinBox *m_cbOrderSpin = nullptr;
    QComboBox *m_cbTemplateCombo = nullptr;
    integrations::ITextEditorHost *m_cbCodeEditor = nullptr;
    QTimer *m_cbTimer = nullptr;

    // Net label page
    QString m_activeLabelId;
    QLineEdit *m_labelNameEdit = nullptr;
    QTimer *m_labelTimer = nullptr;

    // Results Table page (full live parity with ResultTablePropertiesDialog)
    core::ResultTableInstance m_activeResultTable;
    QLineEdit *m_rtTitleEdit = nullptr;
    QComboBox *m_rtAnalysisCombo = nullptr;
    QComboBox *m_rtComplexCombo = nullptr;
    QSpinBox *m_rtPrecisionSpin = nullptr;
    QSpinBox *m_rtMaxRowsSpin = nullptr;
    QTableWidget *m_rtRowsTable = nullptr;
    QTimer *m_rtTimer = nullptr;

    // Live Display Card page
    core::SymbolicCardInstance m_activeCard;
    QLineEdit *m_dcTitleEdit = nullptr;
    QComboBox *m_dcModeCombo = nullptr;
    QCheckBox *m_dcShowFrameCheck = nullptr;
    QLabel *m_dcFilterLabel = nullptr;
    QLineEdit *m_dcFilterEdit = nullptr;
    QLabel *m_dcVarsLabel = nullptr;
    QPlainTextEdit *m_dcVarsEdit = nullptr;
    QComboBox *m_dcComplexCombo = nullptr;
    QSpinBox *m_dcPrecisionSpin = nullptr;
    QWidget *m_dcSpiceRowWidget = nullptr;
    QTimer *m_dcTimer = nullptr;

    // TeX Equation Block page (embedded Kate)
    QLineEdit *m_texTitleEdit = nullptr;
    QCheckBox *m_texShowFrameCheck = nullptr;
    QCheckBox *m_texAdvancedCheck = nullptr;
    QWidget *m_texPreambleGroup = nullptr;
    integrations::ITextEditorHost *m_texPreambleEditor = nullptr;
    integrations::ITextEditorHost *m_texEditor = nullptr;
    QTimer *m_texTimer = nullptr;
};

} // namespace qucsse::app
