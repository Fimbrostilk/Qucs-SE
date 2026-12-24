#include "component_properties_dialog.h"

#include "scroll_fade_overlay.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QTableWidget>
#include <QVBoxLayout>

namespace qucsse::app {

ComponentPropertiesDialog::ComponentPropertiesDialog(const core::ComponentInstance &instance,
                                                     const core::SymbolDefinition *symbol,
                                                     bool showScrollBars,
                                                     QWidget *parent)
    : QDialog(parent), m_original(instance), m_symbol(symbol) {
    const QString symName = symbol ? symbol->name : instance.symbolId;
    setWindowTitle(tr("Component Properties — %1 (%2)").arg(instance.designator, symName));
    setMinimumWidth(530);
    resize(600, 580);

    const Qt::ScrollBarPolicy sbPolicy =
        showScrollBars ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff;

    auto *outerLayout = new QVBoxLayout(this);
    outerLayout->setContentsMargins(8, 8, 8, 8);
    outerLayout->setSpacing(8);

    auto *scrollArea = new QScrollArea(this);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setVerticalScrollBarPolicy(sbPolicy);
    scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    ScrollFadeOverlay::attach(scrollArea);

    auto *contentWidget = new QWidget(scrollArea);
    auto *rootLayout = new QVBoxLayout(contentWidget);
    rootLayout->setContentsMargins(2, 2, 2, 2);
    rootLayout->setSpacing(10);

    // Header & General properties
    auto *generalGroup = new QGroupBox(tr("General"), contentWidget);
    auto *genForm = new QFormLayout(generalGroup);

    auto *symNameLabel = new QLabel(symName, generalGroup);
    QFont boldFont = symNameLabel->font();
    boldFont.setBold(true);
    symNameLabel->setFont(boldFont);
    symNameLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    genForm->addRow(tr("Symbol:"), symNameLabel);

    const QString metaText = symbol && !symbol->circuitikz.element.isEmpty()
                                 ? tr("%1  •  CircuiTikZ: %2")
                                       .arg(symbol->id, symbol->circuitikz.element)
                                 : instance.symbolId;
    auto *symMetaLabel = new QLabel(metaText, generalGroup);
    symMetaLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    genForm->addRow(tr("Reference ID:"), symMetaLabel);

    m_designatorEdit = new QLineEdit(instance.designator, generalGroup);
    genForm->addRow(tr("Designator:"), m_designatorEdit);

    auto *orientRow = new QHBoxLayout();
    m_rotationCombo = new QComboBox(generalGroup);
    m_rotationCombo->addItem(QStringLiteral("0°"), 0);
    m_rotationCombo->addItem(QStringLiteral("90°"), 90);
    m_rotationCombo->addItem(QStringLiteral("180°"), 180);
    m_rotationCombo->addItem(QStringLiteral("270°"), 270);
    const int rotIdx = m_rotationCombo->findData((instance.rotationDeg % 360 + 360) % 360);
    if (rotIdx >= 0) {
        m_rotationCombo->setCurrentIndex(rotIdx);
    }

    m_mirrorCheck = new QCheckBox(tr("Mirror X"), generalGroup);
    m_mirrorCheck->setChecked(instance.mirrorX);

    auto *resetLabelBtn = new QPushButton(tr("Reset Label Pos"), generalGroup);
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

    // Schematic Display & Reference Note
    auto *displayGroup = new QGroupBox(tr("Display && Reference Note"), contentWidget);
    auto *dispLayout = new QVBoxLayout(displayGroup);

    auto *visRow = new QHBoxLayout();
    m_showDesignatorCheck = new QCheckBox(tr("Show Name (Designator)"), displayGroup);
    m_showDesignatorCheck->setChecked(instance.showDesignator);
    m_showValueCheck = new QCheckBox(tr("Show Value"), displayGroup);
    m_showValueCheck->setChecked(instance.showValue);
    m_showAnnotationCheck = new QCheckBox(tr("Show Reference Note"), displayGroup);
    m_showAnnotationCheck->setChecked(instance.showAnnotation);
    visRow->addWidget(m_showDesignatorCheck);
    visRow->addWidget(m_showValueCheck);
    visRow->addWidget(m_showAnnotationCheck);
    dispLayout->addLayout(visRow);

    auto *noteForm = new QFormLayout();
    m_annotationEdit = new QPlainTextEdit(displayGroup);
    m_annotationEdit->setPlaceholderText(
        tr("Optional reference note shown on schematic (e.g. 5 Vpp 1 kHz pulse, AC 1 V)"));
    m_annotationEdit->setPlainText(instance.annotation);
    m_annotationEdit->setMaximumHeight(64);
    m_annotationEdit->setVerticalScrollBarPolicy(sbPolicy);
    m_annotationEdit->setHorizontalScrollBarPolicy(sbPolicy);
    noteForm->addRow(tr("Reference Note:"), m_annotationEdit);

    const bool isSource = symbol && (symbol->spice.prefix == QStringLiteral("V") ||
                                     symbol->spice.prefix == QStringLiteral("I"));
    if (isSource) {
        m_waveformBadgeCombo = new QComboBox(displayGroup);
        m_waveformBadgeCombo->addItem(tr("Auto-detect from SPICE value"), QStringLiteral("auto"));
        m_waveformBadgeCombo->addItem(tr("None"), QStringLiteral("none"));
        m_waveformBadgeCombo->addItem(tr("DC (=)"), QStringLiteral("dc"));
        m_waveformBadgeCombo->addItem(tr("AC / Sine (~)"), QStringLiteral("sine"));
        m_waveformBadgeCombo->addItem(tr("Pulse / Square"), QStringLiteral("pulse"));
        m_waveformBadgeCombo->addItem(tr("PWL / Ramp"), QStringLiteral("pwl"));
        const int badgeIdx =
            m_waveformBadgeCombo->findData(instance.waveformBadge.trimmed().toLower());
        if (badgeIdx >= 0) {
            m_waveformBadgeCombo->setCurrentIndex(badgeIdx);
        }
        noteForm->addRow(tr("Source Behavior Symbol:"), m_waveformBadgeCombo);
    }

    dispLayout->addLayout(noteForm);
    rootLayout->addWidget(displayGroup);

    // Parameters table (Qucs-S style)
    auto *paramsGroup = new QGroupBox(tr("SPICE Parameters"), contentWidget);
    auto *paramsLayout = new QVBoxLayout(paramsGroup);

    m_paramsTable = new QTableWidget(0, 2, paramsGroup);
    m_paramsTable->setHorizontalHeaderLabels({tr("Parameter"), tr("Value")});
    m_paramsTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_paramsTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_paramsTable->verticalHeader()->setVisible(false);
    m_paramsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_paramsTable->setMinimumHeight(120);
    m_paramsTable->setVerticalScrollBarPolicy(sbPolicy);
    m_paramsTable->setHorizontalScrollBarPolicy(sbPolicy);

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
    auto *addBtn = new QPushButton(tr("Add Parameter"), paramsGroup);
    auto *removeBtn = new QPushButton(tr("Remove Selected"), paramsGroup);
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
            new QLabel(tr("SPICE Template: %1").arg(symbol->spice.lineTemplate), contentWidget);
        m_spiceTemplateLabel->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        m_spiceTemplateLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
        rootLayout->addWidget(m_spiceTemplateLabel);
    }

    rootLayout->addStretch(1);

    scrollArea->setWidget(contentWidget);
    outerLayout->addWidget(scrollArea, 1);

    auto *buttons =
        new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    outerLayout->addWidget(buttons);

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

    out.showDesignator = m_showDesignatorCheck->isChecked();
    out.showValue = m_showValueCheck->isChecked();
    out.showAnnotation = m_showAnnotationCheck->isChecked();
    out.annotation = m_annotationEdit->toPlainText().trimmed();
    if (m_waveformBadgeCombo) {
        out.waveformBadge = m_waveformBadgeCombo->currentData().toString();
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
