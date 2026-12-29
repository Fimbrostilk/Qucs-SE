#pragma once

#include <QDialog>
#include <QList>
#include <QString>

class QListWidget;

namespace qucsse::app {

enum class UnsavedItemKind {
    Schematic,
    NotebookTab,
    DockNotebook,
};

struct UnsavedSchematicItem {
    int tabIndex = -1;
    QString title;
    QString filePath;
    UnsavedItemKind kind = UnsavedItemKind::Schematic;
};

class SaveModifiedDialog : public QDialog {
    Q_OBJECT

public:
    enum class Decision {
        Cancel,
        SaveSelected,
        DiscardAll,
    };

    explicit SaveModifiedDialog(const QList<UnsavedSchematicItem> &items,
                                QWidget *parent = nullptr);

    Decision decision() const { return m_decision; }
    QList<UnsavedSchematicItem> selectedItems() const;
    QList<int> selectedTabIndices() const;

private:
    QList<UnsavedSchematicItem> m_items;
    QListWidget *m_list = nullptr;
    Decision m_decision = Decision::Cancel;
};

} // namespace qucsse::app
