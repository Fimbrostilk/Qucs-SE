#pragma once

#include "symbol_editor_canvas.h"

#include "qucsse/core/symbol_definition.h"
#include "qucsse/core/symbol_library.h"

#include <QDialog>
#include <QString>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QTableWidget;

namespace qucsse::app {

class SymbolEditorDialog : public QDialog {
    Q_OBJECT

public:
    SymbolEditorDialog(const core::SymbolLibrary *library,
                       const QString &defaultSaveDir,
                       bool showScrollBars,
                       QWidget *parent = nullptr);

    void setToolPaths(const QString &pythonExecutable, const QString &latexBinDir);
    void loadSymbol(const core::SymbolDefinition &sym);

signals:
    void symbolSaved(const QString &filePath, const QString &symbolId);

private slots:
    void newBlankSymbol();
    void openSymbolFile();
    void cloneFromLibrary();
    void importFromCircuitikz();
    void saveToUserLibrary();
    void saveSymbolAs();
    void syncMetadataToSymbol();
    void refreshListsAndPreviews();

private:
    void syncSymbolToMetadata();
    bool writeSymbolToFile(const QString &filePath);
    QString findExtractorScript() const;

    const core::SymbolLibrary *m_library = nullptr;
    QString m_defaultSaveDir;
    QString m_currentFilePath;
    QString m_pythonExecutable;
    QString m_latexBinDir;
    bool m_syncing = false;

    SymbolEditorCanvas *m_canvas = nullptr;
    QComboBox *m_toolCombo = nullptr;
    QComboBox *m_roleCombo = nullptr;
    QCheckBox *m_filledCheck = nullptr;
    QCheckBox *m_closedCheck = nullptr;
    QDoubleSpinBox *m_strokeSpin = nullptr;
    QComboBox *m_snapCombo = nullptr;
    QLabel *m_canvasStatusLabel = nullptr;

    // Metadata controls
    QLineEdit *m_idEdit = nullptr;
    QLineEdit *m_nameEdit = nullptr;
    QComboBox *m_categoryCombo = nullptr;
    QComboBox *m_styleCombo = nullptr;
    QCheckBox *m_isGroundCheck = nullptr;
    QCheckBox *m_isPowerRailCheck = nullptr;
    QLineEdit *m_defaultNetEdit = nullptr;
    QLineEdit *m_spicePrefixEdit = nullptr;
    QLineEdit *m_spiceTemplateEdit = nullptr;
    QTableWidget *m_paramsTable = nullptr;
    QPlainTextEdit *m_defaultModelsEdit = nullptr;
    QLineEdit *m_ctikzElementEdit = nullptr;
    QLineEdit *m_lcapyPrefixEdit = nullptr;
    QListWidget *m_pinsList = nullptr;
    QListWidget *m_primsList = nullptr;
    QLabel *m_lightPreviewLabel = nullptr;
    QLabel *m_darkPreviewLabel = nullptr;
};

} // namespace qucsse::app
