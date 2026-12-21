#pragma once

#include "qucsse/core/subckt_parser.h"
#include "qucsse/core/symbol_definition.h"

#include <QDialog>
#include <QList>
#include <QString>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QRadioButton;

namespace qucsse::app {

class SubcktWizardDialog : public QDialog {
    Q_OBJECT

public:
    explicit SubcktWizardDialog(const QString &defaultSaveDir, QWidget *parent = nullptr);

    core::SymbolDefinition generatedSymbol() const { return m_previewSymbol; }
    bool openInEditorRequested() const { return m_openInEditor; }
    QString savedFilePath() const { return m_savedPath; }

signals:
    void symbolSaved(const QString &filePath, const QString &symbolId);

private slots:
    void loadFromFile();
    void insertExampleSubckt();
    void parseSubcktInput();
    void updatePreview();
    void saveToUserLibrary();
    void saveAsFile();
    void openInSymbolEditor();

private:
    bool saveSymbolToPath(const QString &filePath);

    QString m_defaultSaveDir;
    QString m_loadedSourceFile;
    QList<core::SubcktDefinition> m_parsedDefs;
    core::SymbolDefinition m_previewSymbol;
    bool m_openInEditor = false;
    QString m_savedPath;

    QPlainTextEdit *m_sourceEdit = nullptr;
    QComboBox *m_subcktCombo = nullptr;
    QLineEdit *m_idEdit = nullptr;
    QLineEdit *m_nameEdit = nullptr;
    QComboBox *m_categoryCombo = nullptr;
    QCheckBox *m_splitPinsCheck = nullptr;
    QRadioButton *m_embedRadio = nullptr;
    QRadioButton *m_includeRadio = nullptr;
    QRadioButton *m_externalRadio = nullptr;
    QLineEdit *m_includePathEdit = nullptr;
    QLabel *m_previewLabel = nullptr;
    QLabel *m_templateLabel = nullptr;
    QLabel *m_statusLabel = nullptr;
    QPushButton *m_saveUserBtn = nullptr;
    QPushButton *m_saveAsBtn = nullptr;
    QPushButton *m_editBtn = nullptr;
};

} // namespace qucsse::app
