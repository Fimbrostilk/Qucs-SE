#include "component_properties_dialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace qucsse::app {

ComponentPropertiesDialog::ComponentPropertiesDialog(const core::ComponentInstance &instance,
                                                     const core::SymbolDefinition *symbol,
                                                     QWidget *parent)
    : QDialog(parent), m_original(instance), m_symbol(symbol) {
    const QString symName = symbol ? symbol->name : instance.symbolId;
    setWindowTitle(tr("Component Properties — %1 (%2)").arg(instance.designator, symName));
    setMinimumWidth(460);

    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setSpacing(10);

    // Header & General properties
    auto *generalGroup = new QGroupBox(tr("General"), this);
    auto *genForm = new QFormLayout(generalGroup);

    auto *symInfoLabel = new QLabel(
        symbol ? tr("%1  [%2 | CircuiTikZ: %3]")
                     .arg(symbol->name, symbol->id, symbol->circuitikz.element)
               : instance.symbolId,
        this);
    symInfoLabel->setWordWrap(true);
    genForm->addRow(tr("Symbol:"), symInfoLabel);

    m_designatorEdit = new QLineEdit(instance.designator, this);
    genForm->addRow(tr("Designator:"), m_designatorEdit);

    auto *orientRow = new QHBoxLayout();
    m_rotationCombo = new QComboBox(this);
    m_rotationCombo->addItem(QStringLiteral("0°"), 0);
    m_rotationCombo->addItem(QStringLiteral("90°"), 90);
    m_rotationCombo->addItem(QStringLiteral("180°"), 180);
    m_rotationCombo->addItem(QStringLiteral("270°"), 270);
    const int rotIdx = m_rotationCombo->findData((instance.rotationDeg % 360 + 360) % 360);
    if (rotIdx >= 0) {
        m_rotationCombo->setCurrentIndex(rotIdx);
    }

    m_mirrorCheck = new QCheckBox(tr("Mirror X"), this);
    m_mirrorCheck->setChecked(instance.mirrorX);

    auto *resetLabelBtn = new QPushButton(tr("Reset Label Pos"), this);
    resetLabelBtn->setEnabled(!instance.textOffset.isNull());
    connect(resetLabelBtn, &QPushButton::clicked, this, [this, resetLabelBtn]() {
        resetLabelOffset();
        resetLabelBtn->setEnabled(false);
    });

    orientRow->addWidget(m_rotationCombo);
    orientRow->addWidget(m_mirrorCheck);
    orientRow->addStretch(1);
    orientRow->addWidget(resetLabelBtn);
    genForm->addRow(tr("Orientation:"), orientRow);

    rootLayout->addWidget(generalGroup);

    // Parameters table (Qucs-S style)
    auto *paramsGroup = new QGroupBox(tr("Parameters"), this);
    auto *paramsLayout = new QVBoxLayout(paramsGroup);

    m_paramsTable = new QTableWidget(0, 2, this);
    m_paramsTable->setHorizontalHeaderLabels({tr("Parameter"), tr("Value")});
    m_paramsTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_paramsTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_paramsTable->verticalHeader()->setVisible(false);
    m_paramsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_paramsTable->setMinimumHeight(140);

    // Populate existing parameters (ensure 'value' appears first if present or default)
    QMap<QString, QString> mergedParams = instance.parameters;
    if (symbol) {
        for (auto it = symbol->spice.defaultParams.cbegin();
             it != symbol->spice.defaultParams.cend(); ++it) {
            if (!mergedParams.contains(it.key())) {
                mergedParams.insert(it.key(), it.value());
            }
        }
    }

    auto insertRow = [this](const QString &key, const QString &val) {
        const int row = m_paramsTable->rowCount();
        m_paramsTable->insertRow(row);
        m_paramsTable->setItem(row, 0, new QTableWidgetItem(key));
        m_paramsTable->setItem(row, 1, new QTableWidgetItem(val));
    };

    if (mergedParams.contains(QStringLiteral("value"))) {
        insertRow(QStringLiteral("value"), mergedParams.value(QStringLiteral("value")));
    }
    for (auto it = mergedParams.cbegin(); it != mergedParams.cend(); ++it) {
        if (it.key() != QStringLiteral("value")) {
            insertRow(it.key(), it.value());
        }
    }

    paramsLayout->addWidget(m_paramsTable);

    auto *paramBtnRow = new QHBoxLayout();
    auto *addBtn = new QPushButton(tr("Add Parameter"), this);
    auto *removeBtn = new QPushButton(tr("Remove Selected"), this);
    connect(addBtn, &QPushButton::clicked, this, &ComponentPropertiesDialog::addParameterRow);
    connect(removeBtn, &QPushButton::clicked, this,
            &ComponentPropertiesDialog::removeSelectedParameterRow);
    paramBtnRow->addWidget(addBtn);
    paramBtnRow->addWidget(removeBtn);
    paramBtnRow->addStretch(1);
    paramsLayout->addLayout(paramBtnRow);

    rootLayout->addWidget(paramsGroup);

    if (symbol && !symbol->spice.lineTemplate.isEmpty()) {
        m_spiceTemplateLabel =
            new QLabel(tr("SPICE Template: %1").arg(symbol->spice.lineTemplate), this);
        m_spiceTemplateLabel->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        m_spiceTemplateLabel->setWordWrap(true);
        rootLayout->addWidget(m_spiceTemplateLabel);
    }

    auto *buttons =
        new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    rootLayout->addWidget(buttons);

    // Focus the value cell directly if present for super fast editing
    if (m_paramsTable->rowCount() > 0) {
        m_paramsTable->setCurrentCell(0, 1);
    }
}

void ComponentPropertiesDialog::addParameterRow() {
    const int row = m_paramsTable->rowCount();
    m_paramsTable->insertRow(row);
    m_paramsTable->setItem(row, 0, new QTableWidgetItem(QStringLiteral("param")));
    m_paramsTable->setItem(row, 1, new QTableWidgetItem(QString()));
    m_paramsTable->setCurrentCell(row, 0);
    m_paramsTable->editItem(m_paramsTable->item(row, 0));
}

void ComponentPropertiesDialog::removeSelectedParameterRow() {
    const int row = m_paramsTable->currentRow();
    if (row >= 0) {
        m_paramsTable->removeRow(row);
    }
}

void ComponentPropertiesDialog::resetLabelOffset() {
    m_resetTextOffset = true;
}

core::ComponentInstance ComponentPropertiesDialog::resultInstance() const {
    core::ComponentInstance out = m_original;
    const QString des = m_designatorEdit->text().trimmed();
    if (!des.isEmpty()) {
        out.designator = des;
    }
    out.rotationDeg = m_rotationCombo->currentData().toInt();
    out.mirrorX = m_mirrorCheck->isChecked();
    if (m_resetTextOffset) {
        out.textOffset = QPointF(0.0, 0.0);
    }

    out.parameters.clear();
    for (int row = 0; row < m_paramsTable->rowCount(); ++row) {
        const auto *kItem = m_paramsTable->item(row, 0);
        const auto *vItem = m_paramsTable->item(row, 1);
        const QString key = kItem ? kItem->text().trimmed() : QString();
        const QString val = vItem ? vItem->text().trimmed() : QString();
        if (!key.isEmpty()) {
            out.parameters.insert(key, val);
        }
    }
    return out;
}

} // namespace qucsse::app
