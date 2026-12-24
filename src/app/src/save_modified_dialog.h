#pragma once

#include <QDialog>
#include <QList>
#include <QString>

class QListWidget;

namespace qucsse::app {

struct UnsavedSchematicItem {
    int tabIndex = -1;
    QString title;
    QString filePath;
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
    QList<int> selectedTabIndices() const;

private:
    QListWidget *m_list = nullptr;
    Decision m_decision = Decision::Cancel;
};

} // namespace qucsse::app
