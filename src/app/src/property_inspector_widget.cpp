#include "property_inspector_widget.h"

#include "code_block_properties_dialog.h"
#include "scroll_fade_overlay.h"
#include "tex_block_dialog.h"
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
    ScrollFadeOverlay::attach(m_scrollArea);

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

    m_rtTimer = new QTimer(this);
    m_rtTimer->setSingleShot(true);
    m_rtTimer->setInterval(kLiveDebounceMs);
    connect(m_rtTimer, &QTimer::timeout, this, &PropertyInspectorWidget::flushResultTableEdit);

    m_dcTimer = new QTimer(this);
    m_dcTimer->setSingleShot(true);
    m_dcTimer->setInterval(kLiveDebounceMs);
    connect(m_dcTimer, &QTimer::timeout, this, &PropertyInspectorWidget::flushSymbolicCardEdit);

    m_texTimer = new QTimer(this);
    m_texTimer->setSingleShot(true);
    m_texTimer->setInterval(650);
    connect(m_texTimer, &QTimer::timeout, this, &PropertyInspectorWidget::flushTexBlockEdit);

    setupDocumentPage();
    setupComponentPage();
    setupCodeBlockPage();
    setupLabelPage();
    setupResultTablePage();
    setupDisplayCardPage();
    setupTexBlockPage();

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
    if (m_rtRowsTable) {
        m_rtRowsTable->setVerticalScrollBarPolicy(policy);
        m_rtRowsTable->setHorizontalScrollBarPolicy(policy);
    }
    if (m_dcVarsEdit) {
        m_dcVarsEdit->setVerticalScrollBarPolicy(policy);
        m_dcVarsEdit->setHorizontalScrollBarPolicy(policy);
    }
}

void PropertyInspectorWidget::setKateViMode(bool enabled) {
    if (m_cbCodeEditor) {
        m_cbCodeEditor->setViModeEnabled(enabled);
    }
    if (m_texPreambleEditor) {
        m_texPreambleEditor->setViModeEnabled(enabled);
    }
    if (m_texEditor) {
        m_texEditor->setViModeEnabled(enabled);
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

    m_cbKindCombo = new QComboBox(metaGroup);
    m_cbKindCombo->addItem(tr("SPICE Directives"), QStringLiteral("spice_code"));
    m_cbKindCombo->addItem(tr("Lcapy Symbolic Box (Python)"), QStringLiteral("lcapy_code"));
    m_cbKindCombo->addItem(tr("Equations (Post-Sim)"), QStringLiteral("equations"));
    connect(m_cbKindCombo, &QComboBox::currentIndexChanged, this,
            [this]() { scheduleCodeBlockEdit(true); });
    form->addRow(tr("Type:"), m_cbKindCombo);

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

void PropertyInspectorWidget::setupResultTablePage() {
    auto *page = new QWidget(m_stack);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(8);

    auto *metaGroup = new QGroupBox(tr("Results Table"), page);
    auto *form = new QFormLayout(metaGroup);

    m_rtTitleEdit = new QLineEdit(metaGroup);
    connect(m_rtTitleEdit, &QLineEdit::textEdited, this,
            [this]() { scheduleResultTableEdit(false); });
    form->addRow(tr("Title:"), m_rtTitleEdit);

    m_rtAnalysisCombo = new QComboBox(metaGroup);
    m_rtAnalysisCombo->setEditable(true);
    m_rtAnalysisCombo->addItem(tr("Auto"), QString());
    m_rtAnalysisCombo->addItem(QStringLiteral("ac"), QStringLiteral("ac"));
    m_rtAnalysisCombo->addItem(QStringLiteral("tran"), QStringLiteral("tran"));
    m_rtAnalysisCombo->addItem(QStringLiteral("dc"), QStringLiteral("dc"));
    m_rtAnalysisCombo->addItem(QStringLiteral("op"), QStringLiteral("op"));
    connect(m_rtAnalysisCombo, &QComboBox::currentTextChanged, this,
            [this]() { scheduleResultTableEdit(true); });
    form->addRow(tr("Analysis:"), m_rtAnalysisCombo);

    m_rtComplexCombo = new QComboBox(metaGroup);
    m_rtComplexCombo->addItem(tr("Polar (|Z| ∠ θ°)"), static_cast<int>(core::ComplexFormat::Polar));
    m_rtComplexCombo->addItem(tr("Rectangular (a + jb)"),
                              static_cast<int>(core::ComplexFormat::Rectangular));
    m_rtComplexCombo->addItem(tr("Both (Polar + Rect)"), static_cast<int>(core::ComplexFormat::Both));
    m_rtComplexCombo->addItem(tr("dB ∠ θ°"), static_cast<int>(core::ComplexFormat::DbAngle));
    connect(m_rtComplexCombo, &QComboBox::currentIndexChanged, this,
            [this]() { scheduleResultTableEdit(true); });
    form->addRow(tr("Complex:"), m_rtComplexCombo);

    auto *numRow = new QHBoxLayout();
    m_rtPrecisionSpin = new QSpinBox(metaGroup);
    m_rtPrecisionSpin->setRange(2, 8);
    connect(m_rtPrecisionSpin, QOverload<int>::of(&QSpinBox::valueChanged), this,
            [this]() { scheduleResultTableEdit(true); });
    m_rtMaxRowsSpin = new QSpinBox(metaGroup);
    m_rtMaxRowsSpin->setRange(1, 50);
    connect(m_rtMaxRowsSpin, QOverload<int>::of(&QSpinBox::valueChanged), this,
            [this]() { scheduleResultTableEdit(true); });
    numRow->addWidget(new QLabel(tr("Digits:"), metaGroup));
    numRow->addWidget(m_rtPrecisionSpin);
    numRow->addWidget(new QLabel(tr("Rows:"), metaGroup));
    numRow->addWidget(m_rtMaxRowsSpin);
    form->addRow(tr("Format:"), numRow);

    layout->addWidget(metaGroup);

    auto *rowsGroup = new QGroupBox(tr("Expressions (empty = auto Equations/.meas)"), page);
    auto *rowsLay = new QVBoxLayout(rowsGroup);

    m_rtRowsTable = new QTableWidget(0, 3, rowsGroup);
    m_rtRowsTable->setHorizontalHeaderLabels({tr("Label"), tr("Expression"), tr("Unit")});
    m_rtRowsTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_rtRowsTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_rtRowsTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_rtRowsTable->verticalHeader()->setVisible(false);
    m_rtRowsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_rtRowsTable->setMinimumHeight(120);
    connect(m_rtRowsTable, &QTableWidget::cellChanged, this,
            [this]() { scheduleResultTableEdit(false); });
    rowsLay->addWidget(m_rtRowsTable);

    auto *btnRow = new QHBoxLayout();
    auto *addBtn = new QPushButton(tr("+ Row"), rowsGroup);
    auto *remBtn = new QPushButton(tr("- Row"), rowsGroup);
    connect(addBtn, &QPushButton::clicked, this, [this]() {
        m_loadingUi = true;
        const int r = m_rtRowsTable->rowCount();
        m_rtRowsTable->insertRow(r);
        m_rtRowsTable->setItem(r, 0, new QTableWidgetItem(QStringLiteral("Z")));
        m_rtRowsTable->setItem(r, 1, new QTableWidgetItem(QStringLiteral("ac.v(ch1)/(ac.v(ch2)/100)")));
        m_rtRowsTable->setItem(r, 2, new QTableWidgetItem(QStringLiteral("Ω")));
        m_loadingUi = false;
        scheduleResultTableEdit(true);
    });
    connect(remBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_rtRowsTable->currentRow();
        if (r >= 0) {
            m_rtRowsTable->removeRow(r);
            scheduleResultTableEdit(true);
        }
    });
    btnRow->addWidget(addBtn);
    btnRow->addWidget(remBtn);
    btnRow->addStretch(1);
    rowsLay->addLayout(btnRow);

    layout->addWidget(rowsGroup, 1);
    m_stack->addWidget(page);
}

void PropertyInspectorWidget::setupDisplayCardPage() {
    auto *page = new QWidget(m_stack);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(8);

    auto *metaGroup = new QGroupBox(tr("Live Display Block"), page);
    auto *form = new QFormLayout(metaGroup);

    m_dcTitleEdit = new QLineEdit(metaGroup);
    connect(m_dcTitleEdit, &QLineEdit::textEdited, this,
            [this]() { scheduleDisplayCardEdit(false); });
    form->addRow(tr("Title:"), m_dcTitleEdit);

    m_dcModeCombo = new QComboBox(metaGroup);
    m_dcModeCombo->addItem(tr("Variables (All Simulators)"), QStringLiteral("live_vars"));
    m_dcModeCombo->addItem(tr("Lcapy show() Output"), QStringLiteral("live_show"));
    m_dcModeCombo->addItem(tr("Lcapy draw() Diagram"), QStringLiteral("live_draw"));
    connect(m_dcModeCombo, &QComboBox::currentIndexChanged, this, [this]() {
        const QString mode = m_dcModeCombo->currentData().toString();
        const bool showFilter =
            (mode == QStringLiteral("live_show") || mode == QStringLiteral("live_draw"));
        const bool showVars = (mode == QStringLiteral("live_vars"));
        if (m_dcFilterLabel) m_dcFilterLabel->setVisible(showFilter);
        if (m_dcFilterEdit) m_dcFilterEdit->setVisible(showFilter);
        if (m_dcVarsLabel) m_dcVarsLabel->setVisible(showVars);
        if (m_dcVarsEdit) m_dcVarsEdit->setVisible(showVars);
        if (m_dcSpiceRowWidget) m_dcSpiceRowWidget->setVisible(showVars);
        scheduleDisplayCardEdit(true);
    });
    form->addRow(tr("Mode:"), m_dcModeCombo);

    m_dcShowFrameCheck = new QCheckBox(tr("Show frame && title"), metaGroup);
    connect(m_dcShowFrameCheck, &QCheckBox::toggled, this,
            [this]() { scheduleDisplayCardEdit(true); });
    form->addRow(QString(), m_dcShowFrameCheck);

    m_dcFilterLabel = new QLabel(tr("Target / Filter:"), metaGroup);
    m_dcFilterEdit = new QLineEdit(metaGroup);
    m_dcFilterEdit->setPlaceholderText(tr("Optional title, label, index, or variable"));
    connect(m_dcFilterEdit, &QLineEdit::textEdited, this,
            [this]() { scheduleDisplayCardEdit(false); });
    form->addRow(m_dcFilterLabel, m_dcFilterEdit);

    layout->addWidget(metaGroup);

    m_dcVarsLabel = new QLabel(tr("Variables / Expressions (empty = auto all):"), page);
    m_dcVarsLabel->setWordWrap(true);
    layout->addWidget(m_dcVarsLabel);

    m_dcVarsEdit = new QPlainTextEdit(page);
    m_dcVarsEdit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_dcVarsEdit->setMinimumHeight(110);
    m_dcVarsEdit->setPlaceholderText(tr("Z\nH\nV_out"));
    connect(m_dcVarsEdit, &QPlainTextEdit::textChanged, this,
            [this]() { scheduleDisplayCardEdit(false); });
    layout->addWidget(m_dcVarsEdit, 1);

    m_dcSpiceRowWidget = new QWidget(page);
    auto *spiceRow = new QHBoxLayout(m_dcSpiceRowWidget);
    spiceRow->setContentsMargins(0, 0, 0, 0);
    m_dcComplexCombo = new QComboBox(m_dcSpiceRowWidget);
    m_dcComplexCombo->addItem(tr("Both"), static_cast<int>(core::ComplexFormat::Both));
    m_dcComplexCombo->addItem(tr("Polar"), static_cast<int>(core::ComplexFormat::Polar));
    m_dcComplexCombo->addItem(tr("Rect"), static_cast<int>(core::ComplexFormat::Rectangular));
    m_dcComplexCombo->addItem(tr("dB∠"), static_cast<int>(core::ComplexFormat::DbAngle));
    connect(m_dcComplexCombo, &QComboBox::currentIndexChanged, this,
            [this]() { scheduleDisplayCardEdit(true); });
    m_dcPrecisionSpin = new QSpinBox(m_dcSpiceRowWidget);
    m_dcPrecisionSpin->setRange(2, 8);
    connect(m_dcPrecisionSpin, QOverload<int>::of(&QSpinBox::valueChanged), this,
            [this]() { scheduleDisplayCardEdit(true); });
    spiceRow->addWidget(new QLabel(tr("SPICE:"), m_dcSpiceRowWidget));
    spiceRow->addWidget(m_dcComplexCombo, 1);
    spiceRow->addWidget(new QLabel(tr("Digits:"), m_dcSpiceRowWidget));
    spiceRow->addWidget(m_dcPrecisionSpin);
    layout->addWidget(m_dcSpiceRowWidget);

    layout->addStretch(1);
    m_stack->addWidget(page);
}

void PropertyInspectorWidget::setupTexBlockPage() {
    auto *page = new QWidget(m_stack);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(8);

    auto *metaGroup = new QGroupBox(tr("TeX"), page);
    auto *form = new QFormLayout(metaGroup);

    m_texTitleEdit = new QLineEdit(metaGroup);
    m_texTitleEdit->setPlaceholderText(tr("Optional title"));
    connect(m_texTitleEdit, &QLineEdit::textEdited, this,
            [this]() { scheduleTexBlockEdit(false); });
    form->addRow(tr("Title:"), m_texTitleEdit);

    m_texShowFrameCheck = new QCheckBox(tr("Show frame && title"), metaGroup);
    connect(m_texShowFrameCheck, &QCheckBox::toggled, this,
            [this]() { scheduleTexBlockEdit(true); });
    form->addRow(QString(), m_texShowFrameCheck);

    m_texAdvancedCheck = new QCheckBox(tr("Advanced Mode (custom preamble)"), metaGroup);
    connect(m_texAdvancedCheck, &QCheckBox::toggled, this, [this](bool checked) {
        if (m_texPreambleGroup) {
            m_texPreambleGroup->setVisible(checked);
        }
        if (checked && m_texPreambleEditor &&
            m_texPreambleEditor->text().trimmed().isEmpty()) {
            m_texPreambleEditor->setText(TexBlockDialog::defaultTexPreamble());
        }
        scheduleTexBlockEdit(true);
    });
    form->addRow(QString(), m_texAdvancedCheck);

    layout->addWidget(metaGroup);

    auto *preGroup = new QGroupBox(tr("LaTeX Preamble (Kate)"), page);
    m_texPreambleGroup = preGroup;
    auto *pLay = new QVBoxLayout(preGroup);
    m_texPreambleEditor = integrations::createTextEditorHost(preGroup, this);
    m_texPreambleEditor->setHighlightingMode(QStringLiteral("LaTeX"));
    m_texPreambleEditor->widget()->setMinimumHeight(110);
    connect(m_texPreambleEditor, &integrations::ITextEditorHost::textChanged, this,
            [this]() { scheduleTexBlockEdit(false); });
    pLay->addWidget(m_texPreambleEditor->widget(), 1);
    preGroup->setVisible(false);
    layout->addWidget(preGroup);

    auto *texGroup = new QGroupBox(tr("TeX (Kate)"), page);
    auto *tLay = new QVBoxLayout(texGroup);
    m_texEditor = integrations::createTextEditorHost(texGroup, this);
    m_texEditor->setHighlightingMode(QStringLiteral("LaTeX"));
    m_texEditor->widget()->setMinimumHeight(200);
    connect(m_texEditor, &integrations::ITextEditorHost::textChanged, this,
            [this]() { scheduleTexBlockEdit(false); });
    tLay->addWidget(m_texEditor->widget(), 1);

    auto *renderBtn = new QPushButton(tr("Render TeX Now"), texGroup);
    connect(renderBtn, &QPushButton::clicked, this, [this]() { scheduleTexBlockEdit(true); });
    tLay->addWidget(renderBtn);

    layout->addWidget(texGroup, 1);
    m_stack->addWidget(page);
}

void PropertyInspectorWidget::showDocument(const QString &title, int codeBlockCount) {
    if (m_selfUpdating) {
        return;
    }
    m_compTimer->stop();
    m_cbTimer->stop();
    m_labelTimer->stop();
    m_rtTimer->stop();
    m_dcTimer->stop();
    m_texTimer->stop();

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
    m_rtTimer->stop();
    m_dcTimer->stop();
    m_texTimer->stop();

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
    m_rtTimer->stop();
    m_dcTimer->stop();
    m_texTimer->stop();

    m_loadingUi = true;
    m_activeCodeBlock = block;

    m_cbTitleEdit->setText(block.title);
    const int kIdx = m_cbKindCombo->findData(block.kind);
    if (kIdx >= 0) {
        m_cbKindCombo->setCurrentIndex(kIdx);
    }
    m_cbShowCodeCheck->setChecked(block.showCode);
    m_cbEnabledCheck->setChecked(block.enabled);
    const int pIdx = m_cbPlacementCombo->findData(static_cast<int>(block.placement));
    if (pIdx >= 0) {
        m_cbPlacementCombo->setCurrentIndex(pIdx);
    }
    m_cbOrderSpin->setValue(block.order);
    if (m_cbCodeEditor) {
        m_cbCodeEditor->setText(block.code);
        m_cbCodeEditor->setHighlightingMode(block.isLcapyBlock() ? QStringLiteral("Python")
                                                                 : QStringLiteral("SPICE"));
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
    m_rtTimer->stop();
    m_dcTimer->stop();
    m_texTimer->stop();

    m_loadingUi = true;
    m_activeLabelId = label.id;
    m_labelNameEdit->setText(label.name);
    m_stack->setCurrentIndex(PageLabel);
    m_loadingUi = false;
}

void PropertyInspectorWidget::showResultTable(const core::ResultTableInstance &table) {
    if (m_selfUpdating) {
        return;
    }
    m_docTimer->stop();
    m_compTimer->stop();
    m_cbTimer->stop();
    m_labelTimer->stop();
    m_rtTimer->stop();
    m_dcTimer->stop();
    m_texTimer->stop();

    m_loadingUi = true;
    m_activeResultTable = table;

    m_rtTitleEdit->setText(table.title);
    if (table.defaultAnalysis.isEmpty()) {
        m_rtAnalysisCombo->setCurrentIndex(0);
    } else {
        const int aIdx = m_rtAnalysisCombo->findData(table.defaultAnalysis);
        if (aIdx >= 0) m_rtAnalysisCombo->setCurrentIndex(aIdx);
        else m_rtAnalysisCombo->setCurrentText(table.defaultAnalysis);
    }
    const int cIdx = m_rtComplexCombo->findData(static_cast<int>(table.complexFormat));
    if (cIdx >= 0) {
        m_rtComplexCombo->setCurrentIndex(cIdx);
    }
    m_rtPrecisionSpin->setValue(table.precision);
    m_rtMaxRowsSpin->setValue(table.maxSweepRows);

    m_rtRowsTable->setRowCount(0);
    for (const auto &row : table.rows) {
        const int r = m_rtRowsTable->rowCount();
        m_rtRowsTable->insertRow(r);
        m_rtRowsTable->setItem(r, 0, new QTableWidgetItem(row.label));
        m_rtRowsTable->setItem(r, 1, new QTableWidgetItem(row.expression));
        m_rtRowsTable->setItem(r, 2, new QTableWidgetItem(row.unit));
    }

    m_stack->setCurrentIndex(PageResultTable);
    m_loadingUi = false;
}

void PropertyInspectorWidget::showSymbolicCard(const core::SymbolicCardInstance &card) {
    if (m_selfUpdating) {
        return;
    }
    m_docTimer->stop();
    m_compTimer->stop();
    m_cbTimer->stop();
    m_labelTimer->stop();
    m_rtTimer->stop();
    m_dcTimer->stop();
    m_texTimer->stop();

    m_loadingUi = true;
    m_activeCard = card;

    if (card.isTexBlock()) {
        m_texTitleEdit->setText(card.title);
        m_texShowFrameCheck->setChecked(card.showFrame);
        m_texAdvancedCheck->setChecked(card.texAdvancedMode);
        if (m_texPreambleGroup) {
            m_texPreambleGroup->setVisible(card.texAdvancedMode);
        }
        if (m_texPreambleEditor) {
            m_texPreambleEditor->setText(
                card.texPreamble.isEmpty() ? TexBlockDialog::defaultTexPreamble()
                                           : card.texPreamble);
            m_texPreambleEditor->setHighlightingMode(QStringLiteral("LaTeX"));
        }
        if (m_texEditor) {
            m_texEditor->setText(card.texCode);
            m_texEditor->setHighlightingMode(QStringLiteral("LaTeX"));
        }
        m_stack->setCurrentIndex(PageTexBlock);
        m_loadingUi = false;
        return;
    }

    m_dcTitleEdit->setText(card.title);
    // Ensure static snapshot types are selectable if present
    while (m_dcModeCombo->count() > 3) {
        m_dcModeCombo->removeItem(3);
    }
    if (!card.isLiveDisplay()) {
        m_dcModeCombo->addItem(tr("Static Embedded Snapshot"), card.analysisType);
    }
    const int mIdx = m_dcModeCombo->findData(card.analysisType);
    if (mIdx >= 0) {
        m_dcModeCombo->setCurrentIndex(mIdx);
    }
    m_dcShowFrameCheck->setChecked(card.showFrame);
    m_dcFilterEdit->setText(card.targetFilter);
    if (m_dcVarsEdit->toPlainText() != card.variablesText) {
        m_dcVarsEdit->setPlainText(card.variablesText);
    }
    const int cIdx = m_dcComplexCombo->findData(static_cast<int>(card.complexFormat));
    if (cIdx >= 0) {
        m_dcComplexCombo->setCurrentIndex(cIdx);
    }
    m_dcPrecisionSpin->setValue(card.precision);

    const bool showFilter = (card.analysisType == QStringLiteral("live_show") ||
                             card.analysisType == QStringLiteral("live_draw"));
    const bool showVars = (card.analysisType == QStringLiteral("live_vars"));
    m_dcFilterLabel->setVisible(showFilter);
    m_dcFilterEdit->setVisible(showFilter);
    m_dcVarsLabel->setVisible(showVars);
    m_dcVarsEdit->setVisible(showVars);
    m_dcSpiceRowWidget->setVisible(showVars);

    m_stack->setCurrentIndex(PageDisplayCard);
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

void PropertyInspectorWidget::scheduleResultTableEdit(bool immediate) {
    if (m_loadingUi || m_stack->currentIndex() != PageResultTable ||
        m_activeResultTable.id.isEmpty()) {
        return;
    }
    if (immediate) {
        m_rtTimer->stop();
        flushResultTableEdit();
    } else {
        m_rtTimer->start();
    }
}

void PropertyInspectorWidget::scheduleDisplayCardEdit(bool immediate) {
    if (m_loadingUi || m_stack->currentIndex() != PageDisplayCard || m_activeCard.id.isEmpty()) {
        return;
    }
    if (immediate) {
        m_dcTimer->stop();
        flushSymbolicCardEdit();
    } else {
        m_dcTimer->start();
    }
}

void PropertyInspectorWidget::scheduleTexBlockEdit(bool immediate) {
    if (m_loadingUi || m_stack->currentIndex() != PageTexBlock || m_activeCard.id.isEmpty()) {
        return;
    }
    if (immediate) {
        m_texTimer->stop();
        flushTexBlockEdit();
    } else {
        m_texTimer->start();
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
    out.kind = m_cbKindCombo ? m_cbKindCombo->currentData().toString() : out.kind;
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

core::ResultTableInstance PropertyInspectorWidget::collectResultTableState() const {
    core::ResultTableInstance out = m_activeResultTable;
    const QString title = m_rtTitleEdit->text().trimmed();
    out.title = title.isEmpty() ? QStringLiteral("Calculations") : title;
    if (m_rtAnalysisCombo->currentIndex() == 0) {
        out.defaultAnalysis.clear();
    } else if (!m_rtAnalysisCombo->currentData().toString().isEmpty()) {
        out.defaultAnalysis = m_rtAnalysisCombo->currentData().toString();
    } else {
        out.defaultAnalysis = m_rtAnalysisCombo->currentText().trimmed();
    }
    out.complexFormat =
        static_cast<core::ComplexFormat>(m_rtComplexCombo->currentData().toInt());
    out.precision = m_rtPrecisionSpin->value();
    out.maxSweepRows = m_rtMaxRowsSpin->value();

    out.rows.clear();
    for (int r = 0; r < m_rtRowsTable->rowCount(); ++r) {
        const auto *lItem = m_rtRowsTable->item(r, 0);
        const auto *eItem = m_rtRowsTable->item(r, 1);
        const auto *uItem = m_rtRowsTable->item(r, 2);
        const QString expr = eItem ? eItem->text().trimmed() : QString();
        if (expr.isEmpty()) {
            continue;
        }
        core::ResultTableRow row;
        row.label = lItem ? lItem->text().trimmed() : QString();
        row.expression = expr;
        row.unit = uItem ? uItem->text().trimmed() : QString();
        row.complexFormat = core::ComplexFormat::Auto;
        out.rows.push_back(std::move(row));
    }
    return out;
}

core::SymbolicCardInstance PropertyInspectorWidget::collectDisplayCardState() const {
    core::SymbolicCardInstance out = m_activeCard;
    out.title = m_dcTitleEdit->text().trimmed();
    out.analysisType = m_dcModeCombo->currentData().toString();
    out.showFrame = m_dcShowFrameCheck->isChecked();
    out.targetFilter = m_dcFilterEdit->text().trimmed();
    out.variablesText = m_dcVarsEdit->toPlainText();
    out.complexFormat =
        static_cast<core::ComplexFormat>(m_dcComplexCombo->currentData().toInt());
    out.precision = m_dcPrecisionSpin->value();
    return out;
}

core::SymbolicCardInstance PropertyInspectorWidget::collectTexBlockState() const {
    core::SymbolicCardInstance out = m_activeCard;
    out.analysisType = QStringLiteral("tex_block");
    out.title = m_texTitleEdit->text().trimmed();
    out.showFrame = m_texShowFrameCheck->isChecked();
    out.texAdvancedMode = m_texAdvancedCheck->isChecked();
    if (m_texPreambleEditor && out.texAdvancedMode) {
        out.texPreamble = m_texPreambleEditor->text();
    }
    if (m_texEditor) {
        out.texCode = m_texEditor->text();
    }
    if (out.texCode != m_activeCard.texCode ||
        out.texAdvancedMode != m_activeCard.texAdvancedMode ||
        out.texPreamble != m_activeCard.texPreamble) {
        out.cachedSvg.clear();
        out.cachedSvgHash.clear();
        out.runtimeStatus.clear();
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

void PropertyInspectorWidget::flushResultTableEdit() {
    if (m_loadingUi || m_activeResultTable.id.isEmpty()) {
        return;
    }
    m_activeResultTable = collectResultTableState();
    m_selfUpdating = true;
    emit resultTableEdited(m_activeResultTable, true);
    m_selfUpdating = false;
}

void PropertyInspectorWidget::flushSymbolicCardEdit() {
    if (m_loadingUi || m_activeCard.id.isEmpty()) {
        return;
    }
    m_activeCard = collectDisplayCardState();
    m_selfUpdating = true;
    emit symbolicCardEdited(m_activeCard, true);
    m_selfUpdating = false;
}

void PropertyInspectorWidget::flushTexBlockEdit() {
    if (m_loadingUi || m_activeCard.id.isEmpty()) {
        return;
    }
    m_activeCard = collectTexBlockState();
    m_selfUpdating = true;
    emit symbolicCardEdited(m_activeCard, true);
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
