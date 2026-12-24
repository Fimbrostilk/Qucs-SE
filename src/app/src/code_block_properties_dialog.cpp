#include "code_block_properties_dialog.h"

#include "qucsse/integrations/text_editor_host.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

namespace qucsse::app {

QList<SpiceQuickTemplate> spiceCodeQuickTemplates() {
    return {
        {QStringLiteral("Transient Analysis (.tran)"), QStringLiteral("Transient"),
         QStringLiteral(".tran 5u 2m"), core::CodeBlockPlacement::Footer},
        {QStringLiteral("AC Frequency Sweep (.ac)"), QStringLiteral("AC Sweep"),
         QStringLiteral(".ac dec 20 10 1Meg"), core::CodeBlockPlacement::Footer},
        {QStringLiteral("DC Sweep (.dc)"), QStringLiteral("DC Sweep"),
         QStringLiteral(".dc V1 0 5 0.1"), core::CodeBlockPlacement::Footer},
        {QStringLiteral("Operating Point (.op)"), QStringLiteral("Operating Point"),
         QStringLiteral(".op"), core::CodeBlockPlacement::Footer},
        {QStringLiteral("Parameters (.param)"), QStringLiteral("Parameters"),
         QStringLiteral(".param Rval=1k Cval=100n"), core::CodeBlockPlacement::Header},
        {QStringLiteral("Include Model Library (.include)"), QStringLiteral("Includes"),
         QStringLiteral(".include \"models.lib\""), core::CodeBlockPlacement::Header},
        {QStringLiteral("NGSpice Control Script (.control)"), QStringLiteral("Control Script"),
         QStringLiteral(".control\nrun\nwrite out.raw\n.endc"), core::CodeBlockPlacement::Footer},
    };
}

CodeBlockPropertiesDialog::CodeBlockPropertiesDialog(const core::CodeBlockInstance &instance,
                                                     bool kateViMode,
                                                     QWidget *parent)
    : QDialog(parent), m_original(instance) {
    setWindowTitle(tr("Code Block Properties — %1").arg(instance.title));
    resize(680, 520);

    auto *root = new QVBoxLayout(this);
    root->setSpacing(10);

    // General & Display settings
    auto *metaGroup = new QGroupBox(tr("Block Settings"), this);
    auto *form = new QFormLayout(metaGroup);

    m_titleEdit = new QLineEdit(instance.title, metaGroup);
    m_titleEdit->setPlaceholderText(tr("e.g. Simulation, Equations, Parameters, Models"));
    form->addRow(tr("Title:"), m_titleEdit);

    m_kindCombo = new QComboBox(metaGroup);
    m_kindCombo->addItem(tr("SPICE Directives (NGSpice / Xyce / SpiceOpus)"),
                         QStringLiteral("spice_code"));
    m_kindCombo->addItem(tr("Lcapy Symbolic Box (Python / Lcapy)"), QStringLiteral("lcapy_code"));
    m_kindCombo->addItem(tr("Equations Block (post-simulation math — Qucs-S style)"),
                         QStringLiteral("equations"));
    const int kIdx = m_kindCombo->findData(instance.kind);
    if (kIdx >= 0) {
        m_kindCombo->setCurrentIndex(kIdx);
    }
    form->addRow(tr("Block Type:"), m_kindCombo);

    auto *flagsRow = new QHBoxLayout();
    m_showCodeCheck = new QCheckBox(tr("Show code on schematic"), metaGroup);
    m_showCodeCheck->setChecked(instance.showCode);
    m_enabledCheck = new QCheckBox(tr("Enabled (include in netlist)"), metaGroup);
    m_enabledCheck->setChecked(instance.enabled);
    flagsRow->addWidget(m_showCodeCheck);
    flagsRow->addWidget(m_enabledCheck);
    flagsRow->addStretch(1);
    form->addRow(tr("Display && State:"), flagsRow);

    auto *emitRow = new QHBoxLayout();
    m_placementCombo = new QComboBox(metaGroup);
    m_placementCombo->addItem(tr("Footer (after components — .tran, .ac, .dc, .control)"),
                              static_cast<int>(core::CodeBlockPlacement::Footer));
    m_placementCombo->addItem(tr("Header (before components — .param, .include, .model)"),
                              static_cast<int>(core::CodeBlockPlacement::Header));
    const int pIdx = m_placementCombo->findData(static_cast<int>(instance.placement));
    if (pIdx >= 0) {
        m_placementCombo->setCurrentIndex(pIdx);
    }

    m_orderSpin = new QSpinBox(metaGroup);
    m_orderSpin->setRange(-999, 999);
    m_orderSpin->setValue(instance.order);
    m_orderSpin->setToolTip(tr("Lower numbers are emitted earlier within Header or Footer."));

    emitRow->addWidget(m_placementCombo, 1);
    emitRow->addWidget(new QLabel(tr("Order:"), metaGroup));
    emitRow->addWidget(m_orderSpin);
    form->addRow(tr("Netlist Position:"), emitRow);

    root->addWidget(metaGroup);

    // Embedded Kate SPICE code editor
    auto *codeGroup = new QGroupBox(tr("SPICE Directives / Code"), this);
    auto *codeLayout = new QVBoxLayout(codeGroup);

    auto *tplRow = new QHBoxLayout();
    tplRow->addWidget(new QLabel(tr("Quick Template:"), codeGroup));
    m_templateCombo = new QComboBox(codeGroup);
    const auto templates = spiceCodeQuickTemplates();
    for (int i = 0; i < templates.size(); ++i) {
        m_templateCombo->addItem(templates.at(i).label, i);
    }
    auto *insertTplBtn = new QPushButton(tr("Insert"), codeGroup);
    connect(insertTplBtn, &QPushButton::clicked, this, [this, templates]() {
        const int idx = m_templateCombo->currentData().toInt();
        if (idx < 0 || idx >= templates.size() || !m_codeEditor) {
            return;
        }
        const auto &tpl = templates.at(idx);
        QString existing = m_codeEditor->text();
        if (!existing.trimmed().isEmpty()) {
            if (!existing.endsWith(QLatin1Char('\n'))) {
                existing += QLatin1Char('\n');
            }
            existing += tpl.snippet;
        } else {
            existing = tpl.snippet;
            if (m_titleEdit->text().trimmed().isEmpty() ||
                m_titleEdit->text().trimmed() == QStringLiteral("SPICE Directives")) {
                m_titleEdit->setText(tpl.defaultTitle);
            }
            const int targetP = m_placementCombo->findData(static_cast<int>(tpl.defaultPlacement));
            if (targetP >= 0) {
                m_placementCombo->setCurrentIndex(targetP);
            }
        }
        m_codeEditor->setText(existing);
    });
    tplRow->addWidget(m_templateCombo, 1);
    tplRow->addWidget(insertTplBtn);
    codeLayout->addLayout(tplRow);

    m_codeEditor = integrations::createTextEditorHost(codeGroup, this);
    m_codeEditor->setText(instance.code);
    m_codeEditor->setHighlightingMode(instance.isLcapyBlock() ? QStringLiteral("Python")
                                                              : QStringLiteral("SPICE"));
    m_codeEditor->setViModeEnabled(kateViMode);
    m_codeEditor->widget()->setMinimumHeight(220);
    codeLayout->addWidget(m_codeEditor->widget(), 1);

    connect(m_kindCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this]() {
        if (!m_codeEditor) return;
        const bool isLcapy = (m_kindCombo->currentData().toString() == QStringLiteral("lcapy_code"));
        m_codeEditor->setHighlightingMode(isLcapy ? QStringLiteral("Python")
                                                  : QStringLiteral("SPICE"));
    });

    root->addWidget(codeGroup, 1);

    auto *buttons =
        new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);
}

core::CodeBlockInstance CodeBlockPropertiesDialog::resultInstance() const {
    core::CodeBlockInstance out = m_original;
    const QString title = m_titleEdit->text().trimmed();
    out.title = title.isEmpty() ? QStringLiteral("SPICE Directives") : title;
    out.kind = m_kindCombo ? m_kindCombo->currentData().toString() : out.kind;
    out.showCode = m_showCodeCheck->isChecked();
    out.enabled = m_enabledCheck->isChecked();
    out.placement =
        static_cast<core::CodeBlockPlacement>(m_placementCombo->currentData().toInt());
    out.order = m_orderSpin->value();
    if (m_codeEditor) {
        out.code = m_codeEditor->text();
    }
    return out;
}

} // namespace qucsse::app
