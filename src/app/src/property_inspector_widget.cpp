#include "property_inspector_widget.h"

#include "code_block_properties_dialog.h"
#include "qucsse/integrations/text_editor_host.h"

#include <QCheckBox>
#include <QComboBox>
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
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace qucsse::app {

namespace {
constexpr int kLiveDebounceMs = 240;
} // namespace

PropertyInspectorWidget::PropertyInspectorWidget(QWidget *parent) : QWidget(parent) {
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);

    m_scrollArea = new QScrollArea(this);
    m_scrollArea->setWidgetResizable(true);
    m_scrollArea->setFrameShape(QFrame::NoFrame);

    m_stack = new QStackedWidget(m_scrollArea);
    m_scrollArea->setWidget(m_stack);
    outer->addWidget(m_scrollArea, 1);

    m_docTimer = new QTimer(this);
    m_docTimer->setSingleShot(true);
    m_docTimer->setInterval(kLiveDebounceMs);
    connect(m_docTimer, &QTimer::timeout, this, &PropertyInspectorWidget::flushDocumentEdit);

    m_compTimer = new QTimer(this);
    m_compTimer->setSingleShot(true);
    m_compTimer->setInterval(kLiveDebounceMs);
    connect(m_compTimer, &QTimer::timeout, this, &PropertyInspectorWidget::flushComponentEdit);

    m_cbTimer = new QTimer(this);
    m_cbTimer->setSingleShot(true);
    m_cbTimer->setInterval(kLiveDebounceMs);
    connect(m_cbTimer, &QTimer::timeout, this, &PropertyInspectorWidget::flushCodeBlockEdit);

    m_labelTimer = new QTimer(this);
    m_labelTimer->setSingleShot(true);
    m_labelTimer->setInterval(kLiveDebounceMs);
    connect(m_labelTimer, &QTimer::timeout, this, &PropertyInspectorWidget::flushLabelEdit);

    setupDocumentPage();
    setupComponentPage();
    setupCodeBlockPage();
    setupLabelPage();

    m_stack->setCurrentIndex(PageDocument);
}

void PropertyInspectorWidget::setScrollBarsVisible(bool visible) {
    m_showScrollBars = visible;
    const Qt::ScrollBarPolicy policy =
        visible ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff;
    if (m_scrollArea) {
        m_scrollArea->setVerticalScrollBarPolicy(policy);
        m_scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    }
    if (m_compAnnotationEdit) {
        m_compAnnotationEdit->setVerticalScrollBarPolicy(policy);
        m_compAnnotationEdit->setHorizontalScrollBarPolicy(policy);
    }
    if (m_compParamsTable) {
        m_compParamsTable->setVerticalScrollBarPolicy(policy);
        m_compParamsTable->setHorizontalScrollBarPolicy(policy);
    }
}

void PropertyInspectorWidget::setKateViMode(bool enabled) {
    if (m_cbCodeEditor) {
        m_cbCodeEditor->setViModeEnabled(enabled);
    }
}

void PropertyInspectorWidget::setupDocumentPage() {
    auto *page = new QWidget(m_stack);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(10);

    auto *circuitGroup = new QGroupBox(tr("Circuit Properties"), page);
    auto *form = new QFormLayout(circuitGroup);

    m_docTitleEdit = new QLineEdit(circuitGroup);
    connect(m_docTitleEdit, &QLineEdit::textEdited, this,
            [this]() { scheduleDocumentEdit(false); });
    form->addRow(tr("Title:"), m_docTitleEdit);

    m_docSummaryLabel = new QLabel(
        tr("Select a component, net label, or SPICE code block on the canvas to edit its "
           "properties."),
        circuitGroup);
    m_docSummaryLabel->setWordWrap(true);
    form->addRow(m_docSummaryLabel);

    layout->addWidget(circuitGroup);

    auto *blocksGroup = new QGroupBox(tr("SPICE Code Blocks"), page);
    auto *bLayout = new QVBoxLayout(blocksGroup);

    auto *hint = new QLabel(
        tr("SPICE directives live directly on the schematic as selectable code blocks. "
           "Add a new block below or from the Components palette:"),
        blocksGroup);
    hint->setWordWrap(true);
    bLayout->addWidget(hint);

    m_docNewBlockTplCombo = new QComboBox(blocksGroup);
    m_docNewBlockTplCombo->addItem(tr("Blank SPICE Code Block"), -1);
    const auto templates = spiceCodeQuickTemplates();
    for (int i = 0; i < templates.size(); ++i) {
        m_docNewBlockTplCombo->addItem(templates.at(i).label, i);
    }
    bLayout->addWidget(m_docNewBlockTplCombo);

    auto *addBlockBtn = new QPushButton(tr("+ Add SPICE Code Block"), blocksGroup);
    connect(addBlockBtn, &QPushButton::clicked, this, [this, templates]() {
        const int idx = m_docNewBlockTplCombo->currentData().toInt();
        if (idx >= 0 && idx < templates.size()) {
            const auto &tpl = templates.at(idx);
            emit addCodeBlockRequested(tpl.defaultTitle, tpl.snippet, tpl.defaultPlacement);
        } else {
            emit addCodeBlockRequested(QStringLiteral("SPICE Directives"),
                                       QStringLiteral(".tran 5u 2m"),
                                       core::CodeBlockPlacement::Footer);
        }
    });
    bLayout->addWidget(addBlockBtn);

    layout->addWidget(blocksGroup);
    layout->addStretch(1);

    m_stack->addWidget(page);
}

void PropertyInspectorWidget::setupComponentPage() {
    auto *page = new QWidget(m_stack);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(8);

    // General group
    auto *generalGroup = new QGroupBox(tr("Component"), page);
    auto *genForm = new QFormLayout(generalGroup);

    m_compSymNameLabel = new QLabel(generalGroup);
    QFont boldFont = m_compSymNameLabel->font();
    boldFont.setBold(true);
    m_compSymNameLabel->setFont(boldFont);
    m_compSymNameLabel->setWordWrap(true);
    m_compSymNameLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    genForm->addRow(tr("Symbol:"), m_compSymNameLabel);

    m_compSymMetaLabel = new QLabel(generalGroup);
    m_compSymMetaLabel->setWordWrap(true);
    m_compSymMetaLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    genForm->addRow(tr("Reference ID:"), m_compSymMetaLabel);

    m_compDesignatorEdit = new QLineEdit(generalGroup);
    connect(m_compDesignatorEdit, &QLineEdit::textEdited, this,
            [this]() { scheduleComponentEdit(false); });
    genForm->addRow(tr("Designator:"), m_compDesignatorEdit);

    auto *orientRow = new QHBoxLayout();
    m_compRotationCombo = new QComboBox(generalGroup);
    m_compRotationCombo->addItem(QStringLiteral("0°"), 0);
    m_compRotationCombo->addItem(QStringLiteral("90°"), 90);
    m_compRotationCombo->addItem(QStringLiteral("180°"), 180);
    m_compRotationCombo->addItem(QStringLiteral("270°"), 270);
    connect(m_compRotationCombo, &QComboBox::currentIndexChanged, this,
            [this]() { scheduleComponentEdit(true); });

    m_compMirrorCheck = new QCheckBox(tr("Mirror X"), generalGroup);
    connect(m_compMirrorCheck, &QCheckBox::toggled, this,
            [this]() { scheduleComponentEdit(true); });

    m_compResetLabelBtn = new QPushButton(tr("Reset Pos"), generalGroup);
    m_compResetLabelBtn->setToolTip(tr("Reset component label position to default"));
    connect(m_compResetLabelBtn, &QPushButton::clicked, this, [this]() {
        m_activeComponent.textOffset = QPointF(0.0, 0.0);
        m_compResetLabelBtn->setEnabled(false);
        scheduleComponentEdit(true);
    });

    orientRow->addWidget(m_compRotationCombo);
    orientRow->addWidget(m_compMirrorCheck);
    orientRow->addStretch(1);
    orientRow->addWidget(m_compResetLabelBtn);
    genForm->addRow(tr("Orientation:"), orientRow);

    layout->addWidget(generalGroup);

    // Display & Reference Note
    auto *displayGroup = new QGroupBox(tr("Display && Reference Note"), page);
    auto *dispLayout = new QVBoxLayout(displayGroup);

    m_compShowDesignatorCheck = new QCheckBox(tr("Show Name (Designator)"), displayGroup);
    m_compShowValueCheck = new QCheckBox(tr("Show Value"), displayGroup);
    m_compShowAnnotationCheck = new QCheckBox(tr("Show Reference Note"), displayGroup);
    connect(m_compShowDesignatorCheck, &QCheckBox::toggled, this,
            [this]() { scheduleComponentEdit(true); });
    connect(m_compShowValueCheck, &QCheckBox::toggled, this,
            [this]() { scheduleComponentEdit(true); });
    connect(m_compShowAnnotationCheck, &QCheckBox::toggled, this,
            [this]() { scheduleComponentEdit(true); });

    dispLayout->addWidget(m_compShowDesignatorCheck);
    dispLayout->addWidget(m_compShowValueCheck);
    dispLayout->addWidget(m_compShowAnnotationCheck);

    auto *noteForm = new QFormLayout();
    m_compAnnotationEdit = new QPlainTextEdit(displayGroup);
    m_compAnnotationEdit->setPlaceholderText(
        tr("Optional note on schematic (e.g. 5 Vpp 1 kHz pulse)"));
    m_compAnnotationEdit->setMaximumHeight(58);
    connect(m_compAnnotationEdit, &QPlainTextEdit::textChanged, this,
            [this]() { scheduleComponentEdit(false); });
    noteForm->addRow(tr("Note:"), m_compAnnotationEdit);

    m_compBadgeLabel = new QLabel(tr("Source Badge:"), displayGroup);
    m_compBadgeCombo = new QComboBox(displayGroup);
    m_compBadgeCombo->addItem(tr("Auto-detect from SPICE value"), QStringLiteral("auto"));
    m_compBadgeCombo->addItem(tr("None"), QStringLiteral("none"));
    m_compBadgeCombo->addItem(tr("DC (=)"), QStringLiteral("dc"));
    m_compBadgeCombo->addItem(tr("AC / Sine (~)"), QStringLiteral("sine"));
    m_compBadgeCombo->addItem(tr("Pulse / Square"), QStringLiteral("pulse"));
    m_compBadgeCombo->addItem(tr("PWL / Ramp"), QStringLiteral("pwl"));
    connect(m_compBadgeCombo, &QComboBox::currentIndexChanged, this,
            [this]() { scheduleComponentEdit(true); });
    noteForm->addRow(m_compBadgeLabel, m_compBadgeCombo);

    dispLayout->addLayout(noteForm);
    layout->addWidget(displayGroup);

    // SPICE Parameters table
    auto *paramsGroup = new QGroupBox(tr("SPICE Parameters"), page);
    auto *paramsLayout = new QVBoxLayout(paramsGroup);

    m_compParamsTable = new QTableWidget(0, 2, paramsGroup);
    m_compParamsTable->setHorizontalHeaderLabels({tr("Parameter"), tr("Value")});
    m_compParamsTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_compParamsTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_compParamsTable->verticalHeader()->setVisible(false);
    m_compParamsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_compParamsTable->setMinimumHeight(110);
    m_compParamsTable->setMaximumHeight(180);
    connect(m_compParamsTable, &QTableWidget::cellChanged, this,
            [this]() { scheduleComponentEdit(false); });
    paramsLayout->addWidget(m_compParamsTable);

    auto *paramBtnRow = new QHBoxLayout();
    auto *addBtn = new QPushButton(tr("Add"), paramsGroup);
    auto *remBtn = new QPushButton(tr("Remove"), paramsGroup);
    connect(addBtn, &QPushButton::clicked, this, [this]() {
        m_loadingUi = true;
        const int row = m_compParamsTable->rowCount();
        m_compParamsTable->insertRow(row);
        m_compParamsTable->setItem(row, 0, new QTableWidgetItem(QStringLiteral("param")));
        m_compParamsTable->setItem(row, 1, new QTableWidgetItem(QString()));
        m_loadingUi = false;
        m_compParamsTable->setCurrentCell(row, 0);
        m_compParamsTable->editItem(m_compParamsTable->item(row, 0));
    });
    connect(remBtn, &QPushButton::clicked, this, [this]() {
        const int row = m_compParamsTable->currentRow();
        if (row >= 0) {
            m_compParamsTable->removeRow(row);
            scheduleComponentEdit(true);
        }
    });
    paramBtnRow->addWidget(addBtn);
    paramBtnRow->addWidget(remBtn);
    paramBtnRow->addStretch(1);
    paramsLayout->addLayout(paramBtnRow);

    m_compSpiceTemplateLabel = new QLabel(paramsGroup);
    m_compSpiceTemplateLabel->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_compSpiceTemplateLabel->setWordWrap(true);
    m_compSpiceTemplateLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    paramsLayout->addWidget(m_compSpiceTemplateLabel);

    layout->addWidget(paramsGroup);
    layout->addStretch(1);

    m_stack->addWidget(page);
}

void PropertyInspectorWidget::setupCodeBlockPage() {
    auto *page = new QWidget(m_stack);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(8);

    auto *metaGroup = new QGroupBox(tr("SPICE Code Block"), page);
    auto *form = new QFormLayout(metaGroup);

    m_cbTitleEdit = new QLineEdit(metaGroup);
    connect(m_cbTitleEdit, &QLineEdit::textEdited, this,
            [this]() { scheduleCodeBlockEdit(false); });
    form->addRow(tr("Title:"), m_cbTitleEdit);

    m_cbShowCodeCheck = new QCheckBox(tr("Show SPICE directives on schematic"), metaGroup);
    connect(m_cbShowCodeCheck, &QCheckBox::toggled, this,
            [this]() { scheduleCodeBlockEdit(true); });
    form->addRow(QString(), m_cbShowCodeCheck);

    m_cbEnabledCheck = new QCheckBox(tr("Enabled (include in netlist)"), metaGroup);
    connect(m_cbEnabledCheck, &QCheckBox::toggled, this,
            [this]() { scheduleCodeBlockEdit(true); });
    form->addRow(QString(), m_cbEnabledCheck);

    auto *emitRow = new QHBoxLayout();
    m_cbPlacementCombo = new QComboBox(metaGroup);
    m_cbPlacementCombo->addItem(tr("Footer (after circuit)"),
                                static_cast<int>(core::CodeBlockPlacement::Footer));
    m_cbPlacementCombo->addItem(tr("Header (before circuit)"),
                                static_cast<int>(core::CodeBlockPlacement::Header));
    connect(m_cbPlacementCombo, &QComboBox::currentIndexChanged, this,
            [this]() { scheduleCodeBlockEdit(true); });

    m_cbOrderSpin = new QSpinBox(metaGroup);
    m_cbOrderSpin->setRange(-999, 999);
    m_cbOrderSpin->setToolTip(tr("Order within Header or Footer (smaller first)."));
    connect(m_cbOrderSpin, QOverload<int>::of(&QSpinBox::valueChanged), this,
            [this]() { scheduleCodeBlockEdit(true); });

    emitRow->addWidget(m_cbPlacementCombo, 1);
    emitRow->addWidget(new QLabel(tr("#:"), metaGroup));
    emitRow->addWidget(m_cbOrderSpin);
    form->addRow(tr("Position:"), emitRow);

    layout->addWidget(metaGroup);

    auto *codeGroup = new QGroupBox(tr("SPICE Code (Kate)"), page);
    auto *codeLayout = new QVBoxLayout(codeGroup);

    auto *tplRow = new QHBoxLayout();
    m_cbTemplateCombo = new QComboBox(codeGroup);
    const auto templates = spiceCodeQuickTemplates();
    for (int i = 0; i < templates.size(); ++i) {
        m_cbTemplateCombo->addItem(templates.at(i).label, i);
    }
    auto *insertBtn = new QPushButton(tr("Insert"), codeGroup);
    connect(insertBtn, &QPushButton::clicked, this, [this, templates]() {
        const int idx = m_cbTemplateCombo->currentData().toInt();
        if (idx < 0 || idx >= templates.size() || !m_cbCodeEditor) {
            return;
        }
        const auto &tpl = templates.at(idx);
        QString cur = m_cbCodeEditor->text();
        if (!cur.trimmed().isEmpty()) {
            if (!cur.endsWith(QLatin1Char('\n'))) {
                cur += QLatin1Char('\n');
            }
            cur += tpl.snippet;
        } else {
            cur = tpl.snippet;
        }
        m_cbCodeEditor->setText(cur);
        scheduleCodeBlockEdit(true);
    });
    tplRow->addWidget(m_cbTemplateCombo, 1);
    tplRow->addWidget(insertBtn);
    codeLayout->addLayout(tplRow);

    m_cbCodeEditor = integrations::createTextEditorHost(codeGroup, this);
    m_cbCodeEditor->setHighlightingMode(QStringLiteral("SPICE"));
    m_cbCodeEditor->widget()->setMinimumHeight(180);
    connect(m_cbCodeEditor, &integrations::ITextEditorHost::textChanged, this,
            [this]() { scheduleCodeBlockEdit(false); });
    codeLayout->addWidget(m_cbCodeEditor->widget(), 1);

    layout->addWidget(codeGroup, 1);

    m_stack->addWidget(page);
}

void PropertyInspectorWidget::setupLabelPage() {
    auto *page = new QWidget(m_stack);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(8);

    auto *lblGroup = new QGroupBox(tr("Net Label"), page);
    auto *form = new QFormLayout(lblGroup);

    m_labelNameEdit = new QLineEdit(lblGroup);
    connect(m_labelNameEdit, &QLineEdit::textEdited, this,
            [this]() { scheduleLabelEdit(false); });
    form->addRow(tr("Net Name:"), m_labelNameEdit);

    layout->addWidget(lblGroup);
    layout->addStretch(1);

    m_stack->addWidget(page);
}

void PropertyInspectorWidget::showDocument(const QString &title, int codeBlockCount) {
    if (m_selfUpdating) {
        return;
    }
    m_compTimer->stop();
    m_cbTimer->stop();
    m_labelTimer->stop();

    m_loadingUi = true;
    m_docTitleEdit->setText(title);
    m_docSummaryLabel->setText(
        tr("SPICE code blocks in schematic: %1.\n"
           "Select any component, net label, or code block to inspect and edit all properties.")
            .arg(codeBlockCount));
    m_stack->setCurrentIndex(PageDocument);
    m_loadingUi = false;
}

void PropertyInspectorWidget::showComponent(const core::ComponentInstance &comp,
                                            const core::SymbolDefinition *symbol) {
    if (m_selfUpdating) {
        return;
    }
    m_docTimer->stop();
    m_cbTimer->stop();
    m_labelTimer->stop();
    m_compTimer->stop();

    m_loadingUi = true;
    m_activeComponent = comp;
    m_activeSymbol = symbol;

    const QString symName = symbol ? symbol->name : comp.symbolId;
    m_compSymNameLabel->setText(symName);
    const QString metaText = symbol && !symbol->circuitikz.element.isEmpty()
                                 ? tr("%1  •  CircuiTikZ: %2")
                                       .arg(symbol->id, symbol->circuitikz.element)
                                 : comp.symbolId;
    m_compSymMetaLabel->setText(metaText);

    m_compDesignatorEdit->setText(comp.designator);

    const int rotIdx = m_compRotationCombo->findData((comp.rotationDeg % 360 + 360) % 360);
    if (rotIdx >= 0) {
        m_compRotationCombo->setCurrentIndex(rotIdx);
    }
    m_compMirrorCheck->setChecked(comp.mirrorX);
    m_compResetLabelBtn->setEnabled(!comp.textOffset.isNull());

    m_compShowDesignatorCheck->setChecked(comp.showDesignator);
    m_compShowValueCheck->setChecked(comp.showValue);
    m_compShowAnnotationCheck->setChecked(comp.showAnnotation);
    if (m_compAnnotationEdit->toPlainText() != comp.annotation) {
        m_compAnnotationEdit->setPlainText(comp.annotation);
    }

    const bool isSource = symbol && (symbol->spice.prefix == QStringLiteral("V") ||
                                     symbol->spice.prefix == QStringLiteral("I"));
    m_compBadgeLabel->setVisible(isSource);
    m_compBadgeCombo->setVisible(isSource);
    if (isSource) {
        const int bIdx = m_compBadgeCombo->findData(comp.waveformBadge.trimmed().toLower());
        if (bIdx >= 0) {
            m_compBadgeCombo->setCurrentIndex(bIdx);
        }
    }

    QMap<QString, QString> mergedParams = comp.parameters;
    if (symbol) {
        for (auto it = symbol->spice.defaultParams.cbegin();
             it != symbol->spice.defaultParams.cend(); ++it) {
            if (!mergedParams.contains(it.key())) {
                mergedParams.insert(it.key(), it.value());
            }
        }
    }

    m_compParamsTable->setRowCount(0);
    auto insertRow = [this](const QString &key, const QString &val) {
        const int row = m_compParamsTable->rowCount();
        m_compParamsTable->insertRow(row);
        m_compParamsTable->setItem(row, 0, new QTableWidgetItem(key));
        m_compParamsTable->setItem(row, 1, new QTableWidgetItem(val));
    };
    if (mergedParams.contains(QStringLiteral("value"))) {
        insertRow(QStringLiteral("value"), mergedParams.value(QStringLiteral("value")));
    }
    for (auto it = mergedParams.cbegin(); it != mergedParams.cend(); ++it) {
        if (it.key() != QStringLiteral("value")) {
            insertRow(it.key(), it.value());
        }
    }

    if (symbol && !symbol->spice.lineTemplate.isEmpty()) {
        m_compSpiceTemplateLabel->setText(tr("Template: %1").arg(symbol->spice.lineTemplate));
        m_compSpiceTemplateLabel->setVisible(true);
    } else {
        m_compSpiceTemplateLabel->setVisible(false);
    }

    m_stack->setCurrentIndex(PageComponent);
    m_loadingUi = false;
}

void PropertyInspectorWidget::showCodeBlock(const core::CodeBlockInstance &block) {
    if (m_selfUpdating) {
        return;
    }
    m_docTimer->stop();
    m_compTimer->stop();
    m_labelTimer->stop();
    m_cbTimer->stop();

    m_loadingUi = true;
    m_activeCodeBlock = block;

    m_cbTitleEdit->setText(block.title);
    m_cbShowCodeCheck->setChecked(block.showCode);
    m_cbEnabledCheck->setChecked(block.enabled);
    const int pIdx = m_cbPlacementCombo->findData(static_cast<int>(block.placement));
    if (pIdx >= 0) {
        m_cbPlacementCombo->setCurrentIndex(pIdx);
    }
    m_cbOrderSpin->setValue(block.order);
    if (m_cbCodeEditor) {
        m_cbCodeEditor->setText(block.code);
        m_cbCodeEditor->setHighlightingMode(QStringLiteral("SPICE"));
    }

    m_stack->setCurrentIndex(PageCodeBlock);
    m_loadingUi = false;
}

void PropertyInspectorWidget::showLabel(const core::NetLabel &label) {
    if (m_selfUpdating) {
        return;
    }
    m_docTimer->stop();
    m_compTimer->stop();
    m_cbTimer->stop();
    m_labelTimer->stop();

    m_loadingUi = true;
    m_activeLabelId = label.id;
    m_labelNameEdit->setText(label.name);
    m_stack->setCurrentIndex(PageLabel);
    m_loadingUi = false;
}

void PropertyInspectorWidget::scheduleComponentEdit(bool immediate) {
    if (m_loadingUi || m_stack->currentIndex() != PageComponent || m_activeComponent.id.isEmpty()) {
        return;
    }
    if (immediate) {
        m_compTimer->stop();
        flushComponentEdit();
    } else {
        m_compTimer->start();
    }
}

void PropertyInspectorWidget::scheduleCodeBlockEdit(bool immediate) {
    if (m_loadingUi || m_stack->currentIndex() != PageCodeBlock || m_activeCodeBlock.id.isEmpty()) {
        return;
    }
    if (immediate) {
        m_cbTimer->stop();
        flushCodeBlockEdit();
    } else {
        m_cbTimer->start();
    }
}

void PropertyInspectorWidget::scheduleLabelEdit(bool immediate) {
    if (m_loadingUi || m_stack->currentIndex() != PageLabel || m_activeLabelId.isEmpty()) {
        return;
    }
    if (immediate) {
        m_labelTimer->stop();
        flushLabelEdit();
    } else {
        m_labelTimer->start();
    }
}

void PropertyInspectorWidget::scheduleDocumentEdit(bool immediate) {
    if (m_loadingUi || m_stack->currentIndex() != PageDocument) {
        return;
    }
    if (immediate) {
        m_docTimer->stop();
        flushDocumentEdit();
    } else {
        m_docTimer->start();
    }
}

core::ComponentInstance PropertyInspectorWidget::collectComponentState() const {
    core::ComponentInstance out = m_activeComponent;
    const QString des = m_compDesignatorEdit->text().trimmed();
    if (!des.isEmpty()) {
        out.designator = des;
    }
    out.rotationDeg = m_compRotationCombo->currentData().toInt();
    out.mirrorX = m_compMirrorCheck->isChecked();
    out.showDesignator = m_compShowDesignatorCheck->isChecked();
    out.showValue = m_compShowValueCheck->isChecked();
    out.showAnnotation = m_compShowAnnotationCheck->isChecked();
    out.annotation = m_compAnnotationEdit->toPlainText().trimmed();
    if (m_compBadgeCombo->isVisible()) {
        out.waveformBadge = m_compBadgeCombo->currentData().toString();
    }

    out.parameters.clear();
    for (int row = 0; row < m_compParamsTable->rowCount(); ++row) {
        const auto *kItem = m_compParamsTable->item(row, 0);
        const auto *vItem = m_compParamsTable->item(row, 1);
        const QString key = kItem ? kItem->text().trimmed() : QString();
        const QString val = vItem ? vItem->text().trimmed() : QString();
        if (!key.isEmpty()) {
            out.parameters.insert(key, val);
        }
    }
    return out;
}

core::CodeBlockInstance PropertyInspectorWidget::collectCodeBlockState() const {
    core::CodeBlockInstance out = m_activeCodeBlock;
    const QString title = m_cbTitleEdit->text().trimmed();
    out.title = title.isEmpty() ? QStringLiteral("SPICE Directives") : title;
    out.showCode = m_cbShowCodeCheck->isChecked();
    out.enabled = m_cbEnabledCheck->isChecked();
    out.placement =
        static_cast<core::CodeBlockPlacement>(m_cbPlacementCombo->currentData().toInt());
    out.order = m_cbOrderSpin->value();
    if (m_cbCodeEditor) {
        out.code = m_cbCodeEditor->text();
    }
    return out;
}

void PropertyInspectorWidget::flushComponentEdit() {
    if (m_loadingUi || m_activeComponent.id.isEmpty()) {
        return;
    }
    m_activeComponent = collectComponentState();
    m_selfUpdating = true;
    emit componentInstanceEdited(m_activeComponent, true);
    m_selfUpdating = false;
}

void PropertyInspectorWidget::flushCodeBlockEdit() {
    if (m_loadingUi || m_activeCodeBlock.id.isEmpty()) {
        return;
    }
    m_activeCodeBlock = collectCodeBlockState();
    m_selfUpdating = true;
    emit codeBlockEdited(m_activeCodeBlock, true);
    m_selfUpdating = false;
}

void PropertyInspectorWidget::flushLabelEdit() {
    if (m_loadingUi || m_activeLabelId.isEmpty()) {
        return;
    }
    const QString name = m_labelNameEdit->text().trimmed();
    if (name.isEmpty()) {
        return;
    }
    m_selfUpdating = true;
    emit labelEdited(m_activeLabelId, name, true);
    m_selfUpdating = false;
}

void PropertyInspectorWidget::flushDocumentEdit() {
    if (m_loadingUi) {
        return;
    }
    const QString title = m_docTitleEdit->text().trimmed();
    m_selfUpdating = true;
    emit documentTitleEdited(title.isEmpty() ? QStringLiteral("Untitled Circuit") : title, true);
    m_selfUpdating = false;
}

} // namespace qucsse::app
