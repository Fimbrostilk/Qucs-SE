#include "component_palette_widget.h"

#include "app_theme.h"
#include "scroll_fade_overlay.h"

#include "qucsse/core/netlist_generator.h"
#include "qucsse/schematic/symbol_renderer.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QEvent>
#include <QHBoxLayout>
#include <QIcon>
#include <QLineEdit>
#include <QMap>
#include <QMenu>
#include <QPushButton>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace qucsse::app {

namespace {

// Register standard library categories & names for Qt Linguist extraction
[[maybe_unused]] constexpr const char *kSymbolCatalogStrings[] = {
    QT_TRANSLATE_NOOP("SymbolCatalog", "Amplifiers"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "Connections"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "Digital"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "Passives"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "Semiconductors"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "Sources"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "Custom"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "AND Gate (2-in)"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "BJT NPN"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "BJT PNP"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "CCCS (F Source)"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "CCVS (H Source)"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "Capacitor"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "Current Source"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "Diode"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "Ground (0)"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "Inductor"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "LED"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "MOSFET NMOS"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "MOSFET PMOS"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "NAND Gate (2-in)"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "NOR Gate (2-in)"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "NOT Gate (Inverter)"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "OR Gate (2-in)"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "Op-Amp (Ideal 3-pin)"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "Op-Amp (Powered 5-pin)"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "Power Rail (VCC)"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "Power Rail (VDD)"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "Power Rail (VSS)"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "Resistor (American)"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "Resistor (European / IEC)"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "Schottky Diode"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "Subcircuit Port"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "Transformer (Coupled Inductors)"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "VCCS (Controlled Current)"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "VCVS (Controlled Voltage)"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "Voltage Source"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "Voltage-Controlled Switch"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "XOR Gate (2-in)"),
    QT_TRANSLATE_NOOP("SymbolCatalog", "Zener Diode"),
};

QString trSymbolText(const QString &englishText) {
    const QByteArray utf8 = englishText.toUtf8();
    return QCoreApplication::translate("SymbolCatalog", utf8.constData());
}

} // namespace

ComponentPaletteWidget::ComponentPaletteWidget(QWidget *parent) : QWidget(parent) {
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(6);

    auto *toolsRow = new QHBoxLayout();
    toolsRow->setSpacing(4);

    auto *selectBtn = new QPushButton(AppTheme::icon(QStringLiteral("edit-select")),
                                      tr("Select"), this);
    selectBtn->setToolTip(tr("Select / Move (Esc)"));
    connect(selectBtn, &QPushButton::clicked, this, &ComponentPaletteWidget::selectModeRequested);

    auto *wireBtn = new QPushButton(AppTheme::icon(QStringLiteral("draw-line")),
                                    tr("Wire"), this);
    wireBtn->setToolTip(tr("Draw Wire (W)"));
    connect(wireBtn, &QPushButton::clicked, this, &ComponentPaletteWidget::wireModeRequested);

    auto *labelBtn = new QPushButton(AppTheme::icon(QStringLiteral("tag")),
                                     tr("Label"), this);
    labelBtn->setToolTip(tr("Place Net Label (L)"));
    connect(labelBtn, &QPushButton::clicked, this, &ComponentPaletteWidget::labelModeRequested);

    auto *codeBtn = new QPushButton(AppTheme::icon(QStringLiteral("code-context")),
                                    tr("Code"), this);
    codeBtn->setToolTip(tr("Place SPICE Code / Directives Block on Schematic"));
    connect(codeBtn, &QPushButton::clicked, this, &ComponentPaletteWidget::codeBlockModeRequested);

    toolsRow->addWidget(selectBtn);
    toolsRow->addWidget(wireBtn);
    toolsRow->addWidget(labelBtn);
    toolsRow->addWidget(codeBtn);
    layout->addLayout(toolsRow);

    // Search + Library authoring actions row
    auto *filterRow = new QHBoxLayout();
    filterRow->setSpacing(4);

    m_searchEdit = new QLineEdit(this);
    m_searchEdit->setPlaceholderText(tr("Filter components..."));
    m_searchEdit->setClearButtonEnabled(true);
    connect(m_searchEdit, &QLineEdit::textChanged, this, &ComponentPaletteWidget::populate);

    m_showAllCheck = new QCheckBox(tr("All"), this);
    m_showAllCheck->setToolTip(
        tr("Show all library symbols even if not directly supported by the active simulation engine"));
    connect(m_showAllCheck, &QCheckBox::toggled, this, &ComponentPaletteWidget::populate);

    auto *newSymBtn = new QToolButton(this);
    newSymBtn->setIcon(AppTheme::icon(QStringLiteral("document-new")));
    newSymBtn->setText(tr("+"));
    newSymBtn->setToolTip(tr("Open Symbol Editor (create custom symbol)"));
    connect(newSymBtn, &QToolButton::clicked, this,
            [this]() { emit symbolEditorRequested(QString()); });

    auto *reloadBtn = new QToolButton(this);
    reloadBtn->setIcon(AppTheme::icon(QStringLiteral("view-refresh")));
    reloadBtn->setText(tr("↻"));
    reloadBtn->setToolTip(tr("Reload Standard, User & Project Symbol Libraries"));
    connect(reloadBtn, &QToolButton::clicked, this,
            &ComponentPaletteWidget::reloadLibrariesRequested);

    filterRow->addWidget(m_searchEdit, 1);
    filterRow->addWidget(m_showAllCheck);
    filterRow->addWidget(newSymBtn);
    filterRow->addWidget(reloadBtn);
    layout->addLayout(filterRow);

    m_tree = new QTreeWidget(this);
    m_tree->setHeaderHidden(true);
    m_tree->setIconSize(QSize(38, 38));
    m_tree->setRootIsDecorated(true);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    ScrollFadeOverlay::attach(m_tree);

    connect(m_tree, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *item, int) {
        if (!item) {
            return;
        }
        const QString symbolId = item->data(0, Qt::UserRole).toString();
        if (symbolId == QStringLiteral("__special:spice_code_block__") ||
            symbolId == QStringLiteral("__special:lcapy_code_block__")) {
            emit codeBlockModeRequested();
            return;
        }
        if (symbolId.startsWith(QStringLiteral("__livedisp:"))) {
            const QString mode = item->data(0, Qt::UserRole + 1).toString();
            const QString title = item->data(0, Qt::UserRole + 2).toString();
            emit liveDisplayRequested(mode, title);
            return;
        }
        if (!symbolId.isEmpty()) {
            emit symbolChosen(symbolId);
        }
    });

    connect(m_tree, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QTreeWidgetItem *item = m_tree->itemAt(pos);
        QMenu menu(this);
        if (item) {
            const QString symbolId = item->data(0, Qt::UserRole).toString();
            if (!symbolId.isEmpty()) {
                menu.addAction(tr("Place Symbol"), this,
                               [this, symbolId]() { emit symbolChosen(symbolId); });
                menu.addAction(tr("Open / Edit in Symbol Editor..."), this,
                               [this, symbolId]() { emit symbolEditorRequested(symbolId); });
                menu.addSeparator();
            }
        }
        menu.addAction(tr("New Symbol in Symbol Editor..."), this,
                       [this]() { emit symbolEditorRequested(QString()); });
        menu.addAction(tr("Import SPICE .subckt Symbol..."), this,
                       &ComponentPaletteWidget::subcktWizardRequested);
        menu.addAction(tr("Reload Symbol Libraries"), this,
                       &ComponentPaletteWidget::reloadLibrariesRequested);
        menu.exec(m_tree->viewport()->mapToGlobal(pos));
    });

    layout->addWidget(m_tree, 1);
}

void ComponentPaletteWidget::setSymbolLibrary(const core::SymbolLibrary *library) {
    m_library = library;
    populate();
}

void ComponentPaletteWidget::setActiveEngine(const QString &engineId) {
    const QString key =
        engineId.trimmed().isEmpty() ? QStringLiteral("ngspice") : engineId.trimmed().toLower();
    if (key == m_activeEngineId) {
        return;
    }
    m_activeEngineId = key;
    populate();
}

void ComponentPaletteWidget::setScrollBarsVisible(bool visible) {
    const Qt::ScrollBarPolicy policy =
        visible ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff;
    m_tree->setVerticalScrollBarPolicy(policy);
    m_tree->setHorizontalScrollBarPolicy(policy);
}

void ComponentPaletteWidget::refresh() {
    populate();
}

void ComponentPaletteWidget::populate() {
    m_tree->clear();
    if (!m_library) {
        return;
    }

    const QPalette pal = m_tree ? m_tree->palette() : palette();
    const QString query = m_searchEdit ? m_searchEdit->text().trimmed() : QString();
    const QList<core::SymbolDefinition> allSyms = m_library->allSymbols();

    const bool showAll = m_showAllCheck && m_showAllCheck->isChecked();
    QMap<QString, QList<core::SymbolDefinition>> byCat;
    for (const auto &sym : allSyms) {
        if (!showAll && !core::NetlistGenerator::isSymbolCompatibleWithEngine(sym, m_activeEngineId)) {
            continue;
        }
        const QString dispCat = trSymbolText(sym.category);
        const QString dispName = trSymbolText(sym.name);
        if (!query.isEmpty() &&
            !sym.name.contains(query, Qt::CaseInsensitive) &&
            !dispName.contains(query, Qt::CaseInsensitive) &&
            !sym.category.contains(query, Qt::CaseInsensitive) &&
            !dispCat.contains(query, Qt::CaseInsensitive) &&
            !sym.id.contains(query, Qt::CaseInsensitive)) {
            continue;
        }
        byCat[dispCat].push_back(sym);
    }

    for (auto it = byCat.cbegin(); it != byCat.cend(); ++it) {
        auto *catItem = new QTreeWidgetItem(
            m_tree, {QStringLiteral("%1 (%2)").arg(it.key()).arg(it.value().size())});
        catItem->setFlags(Qt::ItemIsEnabled);
        QFont f = catItem->font(0);
        f.setBold(true);
        catItem->setFont(0, f);

        for (const auto &sym : it.value()) {
            const QString dispName = trSymbolText(sym.name);
            auto *symItem = new QTreeWidgetItem(catItem, {dispName});
            symItem->setData(0, Qt::UserRole, sym.id);
            symItem->setToolTip(
                0, tr("%1\nID: %2\nSPICE: %3")
                       .arg(dispName, sym.id,
                            sym.spice.lineTemplate.isEmpty() ? tr("(net/ground)") : sym.spice.lineTemplate));
            symItem->setIcon(0, schematic::SymbolRenderer::renderIcon(sym, pal, 38));
        }
        catItem->setExpanded(true);
    }

    // Minimal KISS Simulation blocks: one code block + one Results Display block per engine
    struct SpecialItem {
        QString label;
        QString id;
        QString keywords;
        QString tip;
        QString icon;
        QString mode;
        QString defaultTitle;
    };

    QList<SpecialItem> specials;
    const bool isLcapy = (m_activeEngineId == QStringLiteral("lcapy"));
    if (isLcapy) {
        specials = {
            {tr("Lcapy Script"), QStringLiteral("__special:lcapy_code_block__"),
             QStringLiteral("lcapy python script symbolic code"),
             tr("Editable Python/Lcapy script block (cct, cct_sym, s, j, omega, show(), draw())."),
             QStringLiteral("code-context"), QString(), QString()},
            {tr("Results Display"), QStringLiteral("__livedisp:show__"),
             QStringLiteral("lcapy results display show draw variables raw output latex"),
             tr("On-canvas Results Display block (show(), draw(), variables, or raw stdout; auto-updates on F5)."),
             QStringLiteral("view-preview"), QStringLiteral("live_show"),
             tr("Results Display")},
        };
    } else {
        specials = {
            {tr("SPICE Code Block"), QStringLiteral("__special:spice_code_block__"),
             QStringLiteral("simulation directives spice tran ac dc op param control meas model include"),
             tr("Editable SPICE directives / .control block emitted directly to the simulator netlist."),
             QStringLiteral("code-context"), QString(), QString()},
            {tr("Results Display"), QStringLiteral("__livedisp:raw__"),
             QStringLiteral("simulation results display raw output stdout log variables meas"),
             tr("On-canvas Results Display block (raw simulator stdout/log or formatted variables/.meas on F5)."),
             QStringLiteral("view-preview"), QStringLiteral("live_raw"),
             tr("Results Display")},
        };
    }

    QList<SpecialItem> matchedSpecials;
    for (const auto &s : specials) {
        if (query.isEmpty() || s.label.contains(query, Qt::CaseInsensitive) ||
            s.keywords.contains(query, Qt::CaseInsensitive)) {
            matchedSpecials.push_back(s);
        }
    }
    if (!matchedSpecials.isEmpty()) {
        const QString simCatTitle =
            isLcapy ? tr("Simulation — Lcapy (%1)").arg(matchedSpecials.size())
                    : tr("Simulation (%1)").arg(matchedSpecials.size());
        auto *simCat = new QTreeWidgetItem(m_tree, {simCatTitle});
        simCat->setFlags(Qt::ItemIsEnabled);
        QFont f = simCat->font(0);
        f.setBold(true);
        simCat->setFont(0, f);

        for (const auto &s : matchedSpecials) {
            auto *item = new QTreeWidgetItem(simCat, {s.label});
            item->setData(0, Qt::UserRole, s.id);
            if (s.id.startsWith(QStringLiteral("__livedisp:"))) {
                item->setData(0, Qt::UserRole + 1, s.mode);
                item->setData(0, Qt::UserRole + 2, s.defaultTitle);
            }
            item->setToolTip(0, s.tip);
            item->setIcon(0, AppTheme::icon(s.icon, QStringLiteral("text-x-script")));
        }
        simCat->setExpanded(true);
    }
}

void ComponentPaletteWidget::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange ||
        event->type() == QEvent::ApplicationPaletteChange ||
        event->type() == QEvent::FontChange ||
        event->type() == QEvent::ApplicationFontChange) {
        populate();
    }
}

} // namespace qucsse::app
