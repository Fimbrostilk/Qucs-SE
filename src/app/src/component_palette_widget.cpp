#include "component_palette_widget.h"

#include "qucsse/schematic/symbol_renderer.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QIcon>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace qucsse::app {

ComponentPaletteWidget::ComponentPaletteWidget(QWidget *parent) : QWidget(parent) {
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(6);

    auto *toolsRow = new QHBoxLayout();
    toolsRow->setSpacing(4);

    auto *selectBtn = new QPushButton(QIcon::fromTheme(QStringLiteral("edit-select")),
                                      tr("Select"), this);
    selectBtn->setToolTip(tr("Select / Move (Esc)"));
    connect(selectBtn, &QPushButton::clicked, this, &ComponentPaletteWidget::selectModeRequested);

    auto *wireBtn = new QPushButton(QIcon::fromTheme(QStringLiteral("draw-line")),
                                    tr("Wire"), this);
    wireBtn->setToolTip(tr("Draw Wire (W)"));
    connect(wireBtn, &QPushButton::clicked, this, &ComponentPaletteWidget::wireModeRequested);

    auto *labelBtn = new QPushButton(QIcon::fromTheme(QStringLiteral("tag")),
                                     tr("Label"), this);
    labelBtn->setToolTip(tr("Place Net Label (L)"));
    connect(labelBtn, &QPushButton::clicked, this, &ComponentPaletteWidget::labelModeRequested);

    toolsRow->addWidget(selectBtn);
    toolsRow->addWidget(wireBtn);
    toolsRow->addWidget(labelBtn);
    layout->addLayout(toolsRow);

    m_tree = new QTreeWidget(this);
    m_tree->setHeaderHidden(true);
    m_tree->setIconSize(QSize(32, 32));
    m_tree->setRootIsDecorated(true);

    connect(m_tree, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *item, int) {
        if (!item) {
            return;
        }
        const QString symbolId = item->data(0, Qt::UserRole).toString();
        if (!symbolId.isEmpty()) {
            emit symbolChosen(symbolId);
        }
    });

    layout->addWidget(m_tree, 1);
}

void ComponentPaletteWidget::setSymbolLibrary(const core::SymbolLibrary *library) {
    m_library = library;
    populate();
}

void ComponentPaletteWidget::populate() {
    m_tree->clear();
    if (!m_library) {
        return;
    }

    const QPalette pal = palette();
    for (const QString &cat : m_library->categories()) {
        auto *catItem = new QTreeWidgetItem(m_tree, {cat});
        catItem->setFlags(Qt::ItemIsEnabled);
        QFont f = catItem->font(0);
        f.setBold(true);
        catItem->setFont(0, f);

        for (const auto &sym : m_library->symbolsInCategory(cat)) {
            auto *symItem = new QTreeWidgetItem(catItem, {sym.name});
            symItem->setData(0, Qt::UserRole, sym.id);
            symItem->setToolTip(0, tr("%1 (%2)").arg(sym.name, sym.id));
            symItem->setIcon(0, schematic::SymbolRenderer::renderIcon(sym, pal, 32));
        }
        catItem->setExpanded(true);
    }
}

void ComponentPaletteWidget::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::ApplicationPaletteChange) {
        populate();
    }
}

} // namespace qucsse::app
