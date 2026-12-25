#pragma once

#include "qucsse/core/symbol_library.h"

#include <QString>
#include <QWidget>

class QCheckBox;
class QLineEdit;
class QTreeWidget;

namespace qucsse::app {

class ComponentPaletteWidget : public QWidget {
    Q_OBJECT

public:
    explicit ComponentPaletteWidget(QWidget *parent = nullptr);

    void setSymbolLibrary(const core::SymbolLibrary *library);
    void setActiveEngine(const QString &engineId);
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
    void liveDisplayRequested(const QString &mode, const QString &title);
    void simulationBoxRequested(const QString &title,
                                const QString &initialCode,
                                const QString &kind);
    void symbolEditorRequested(const QString &symbolIdToEdit);
    void subcktWizardRequested();
    void reloadLibrariesRequested();

protected:
    void changeEvent(QEvent *event) override;

private:
    void populate();

    const core::SymbolLibrary *m_library = nullptr;
    QString m_activeEngineId = QStringLiteral("ngspice");
    QLineEdit *m_searchEdit = nullptr;
    QCheckBox *m_showAllCheck = nullptr;
    QTreeWidget *m_tree = nullptr;
};

} // namespace qucsse::app
