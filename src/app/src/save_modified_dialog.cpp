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
    : QDialog(parent), m_items(items) {
    setWindowTitle(tr("Save Modified Documents — Qucs-SE"));
    resize(560, 340);

    auto *root = new QVBoxLayout(this);
    root->setSpacing(10);

    auto *header = new QLabel(
        tr("The following documents have unsaved changes.\n"
           "Select the documents you want to save before closing:"),
        this);
    header->setWordWrap(true);
    header->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    root->addWidget(header);

    m_list = new QListWidget(this);
    m_list->setAlternatingRowColors(true);
    ScrollFadeOverlay::attach(m_list);

    for (int i = 0; i < m_items.size(); ++i) {
        const auto &entry = m_items.at(i);
        const QString displayName =
            entry.filePath.isEmpty() ? entry.title : QFileInfo(entry.filePath).fileName();
        const QString kindTag =
            (entry.kind == UnsavedItemKind::Schematic)
                ? tr("Schematic")
                : ((entry.kind == UnsavedItemKind::DockNotebook) ? tr("Notebook Dock")
                                                                 : tr("Notebook"));
        const QString unsavedText =
            (entry.kind == UnsavedItemKind::Schematic) ? tr("(unsaved new schematic)")
                                                       : tr("(unsaved new notebook)");
        const QString subtitle = entry.filePath.isEmpty() ? unsavedText : entry.filePath;
        auto *item = new QListWidgetItem(
            QStringLiteral("[%1] %2  —  %3").arg(kindTag, displayName, subtitle), m_list);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Checked);
        item->setData(Qt::UserRole, i);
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

QList<UnsavedSchematicItem> SaveModifiedDialog::selectedItems() const {
    QList<UnsavedSchematicItem> out;
    for (int i = 0; i < m_list->count(); ++i) {
        const QListWidgetItem *item = m_list->item(i);
        if (item && item->checkState() == Qt::Checked) {
            const int idx = item->data(Qt::UserRole).toInt();
            if (idx >= 0 && idx < m_items.size()) {
                out.push_back(m_items.at(idx));
            }
        }
    }
    return out;
}

QList<int> SaveModifiedDialog::selectedTabIndices() const {
    QList<int> out;
    for (const auto &entry : selectedItems()) {
        if (entry.tabIndex >= 0) {
            out.push_back(entry.tabIndex);
        }
    }
    return out;
}

} // namespace qucsse::app
