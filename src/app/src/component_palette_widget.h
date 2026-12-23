#pragma once

#include "qucsse/core/symbol_library.h"

#include <QString>
#include <QWidget>

class QLineEdit;
class QTreeWidget;

namespace qucsse::app {

class ComponentPaletteWidget : public QWidget {
    Q_OBJECT

public:
    explicit ComponentPaletteWidget(QWidget *parent = nullptr);

    void setSymbolLibrary(const core::SymbolLibrary *library);
    void setScrollBarsVisible(bool visible);
    void refresh();

signals:
    void symbolChosen(const QString &symbolId);
    void selectModeRequested();
    void wireModeRequested();
    void labelModeRequested();
    void codeBlockModeRequested();
    void equationsBlockModeRequested();
    void resultTableModeRequested();
    void symbolEditorRequested(const QString &symbolIdToEdit);
    void subcktWizardRequested();
    void reloadLibrariesRequested();

protected:
    void changeEvent(QEvent *event) override;

private:
    void populate();

    const core::SymbolLibrary *m_library = nullptr;
    QLineEdit *m_searchEdit = nullptr;
    QTreeWidget *m_tree = nullptr;
};

} // namespace qucsse::app
