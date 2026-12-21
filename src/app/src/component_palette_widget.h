#pragma once

#include "qucsse/core/symbol_library.h"

#include <QString>
#include <QWidget>

class QTreeWidget;

namespace qucsse::app {

class ComponentPaletteWidget : public QWidget {
    Q_OBJECT

public:
    explicit ComponentPaletteWidget(QWidget *parent = nullptr);

    void setSymbolLibrary(const core::SymbolLibrary *library);

signals:
    void symbolChosen(const QString &symbolId);
    void selectModeRequested();
    void wireModeRequested();
    void labelModeRequested();

protected:
    void changeEvent(QEvent *event) override;

private:
    void populate();

    const core::SymbolLibrary *m_library = nullptr;
    QTreeWidget *m_tree = nullptr;
};

} // namespace qucsse::app
