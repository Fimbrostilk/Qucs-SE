#include "save_modified_dialog.h"

#include "app_theme.h"
#include "scroll_fade_overlay.h"

#include <QFileInfo>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

namespace qucsse::app {

SaveModifiedDialog::SaveModifiedDialog(const QList<UnsavedSchematicItem> &items, QWidget *parent)
    : QDialog(parent) {
    setWindowTitle(tr("Save Modified Schematics — Qucs-SE"));
    resize(540, 340);

    auto *root = new QVBoxLayout(this);
    root->setSpacing(10);

    auto *header = new QLabel(
        tr("The following schematics have unsaved changes.\n"
           "Select the schematics you want to save before closing:"),
        this);
    header->setWordWrap(true);
    header->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    root->addWidget(header);

    m_list = new QListWidget(this);
    m_list->setAlternatingRowColors(true);
    ScrollFadeOverlay::attach(m_list);

    for (const auto &entry : items) {
        const QString displayName =
            entry.filePath.isEmpty() ? entry.title : QFileInfo(entry.filePath).fileName();
        const QString subtitle =
            entry.filePath.isEmpty() ? tr("(unsaved new schematic)") : entry.filePath;
        auto *item = new QListWidgetItem(
            QStringLiteral("%1  —  %2").arg(displayName, subtitle), m_list);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Checked);
        item->setData(Qt::UserRole, entry.tabIndex);
        item->setToolTip(entry.filePath.isEmpty() ? entry.title : entry.filePath);
    }
    root->addWidget(m_list, 1);

    auto *selectRow = new QHBoxLayout();
    auto *selectAllBtn = new QPushButton(tr("Select All"), this);
    auto *selectNoneBtn = new QPushButton(tr("Select None"), this);
    connect(selectAllBtn, &QPushButton::clicked, this, [this]() {
        for (int i = 0; i < m_list->count(); ++i) {
            m_list->item(i)->setCheckState(Qt::Checked);
        }
    });
    connect(selectNoneBtn, &QPushButton::clicked, this, [this]() {
        for (int i = 0; i < m_list->count(); ++i) {
            m_list->item(i)->setCheckState(Qt::Unchecked);
        }
    });
    selectRow->addWidget(selectAllBtn);
    selectRow->addWidget(selectNoneBtn);
    selectRow->addStretch(1);
    root->addLayout(selectRow);

    auto *btnRow = new QHBoxLayout();
    auto *discardBtn = new QPushButton(AppTheme::icon(QStringLiteral("edit-delete")),
                                       tr("Discard All"), this);
    auto *cancelBtn = new QPushButton(AppTheme::icon(QStringLiteral("dialog-cancel")),
                                      tr("Cancel"), this);
    auto *saveBtn = new QPushButton(AppTheme::icon(QStringLiteral("document-save")),
                                    tr("Save Selected"), this);
    saveBtn->setDefault(true);

    connect(discardBtn, &QPushButton::clicked, this, [this]() {
        m_decision = Decision::DiscardAll;
        accept();
    });
    connect(cancelBtn, &QPushButton::clicked, this, [this]() {
        m_decision = Decision::Cancel;
        reject();
    });
    connect(saveBtn, &QPushButton::clicked, this, [this]() {
        m_decision = Decision::SaveSelected;
        accept();
    });

    btnRow->addWidget(discardBtn);
    btnRow->addStretch(1);
    btnRow->addWidget(cancelBtn);
    btnRow->addWidget(saveBtn);
    root->addLayout(btnRow);
}

QList<int> SaveModifiedDialog::selectedTabIndices() const {
    QList<int> out;
    for (int i = 0; i < m_list->count(); ++i) {
        const QListWidgetItem *item = m_list->item(i);
        if (item && item->checkState() == Qt::Checked) {
            out.push_back(item->data(Qt::UserRole).toInt());
        }
    }
    return out;
}

} // namespace qucsse::app
