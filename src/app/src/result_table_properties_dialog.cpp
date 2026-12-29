#include "result_table_properties_dialog.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

namespace qucsse::app {

namespace {

QComboBox *makeRowFormatCombo(core::ComplexFormat current, QWidget *parent) {
    auto *cb = new QComboBox(parent);
    cb->addItem(QObject::tr("Table Default"), static_cast<int>(core::ComplexFormat::Auto));
    cb->addItem(QObject::tr("Polar (|Z| ∠ θ°)"), static_cast<int>(core::ComplexFormat::Polar));
    cb->addItem(QObject::tr("Rect (a + jb)"), static_cast<int>(core::ComplexFormat::Rectangular));
    cb->addItem(QObject::tr("Both"), static_cast<int>(core::ComplexFormat::Both));
    cb->addItem(QObject::tr("dB ∠ θ°"), static_cast<int>(core::ComplexFormat::DbAngle));
    const int idx = cb->findData(static_cast<int>(current));
    if (idx >= 0) {
        cb->setCurrentIndex(idx);
    }
    return cb;
}

} // namespace

ResultTablePropertiesDialog::ResultTablePropertiesDialog(const core::ResultTableInstance &instance,
                                                         QWidget *parent)
    : QDialog(parent), m_original(instance) {
    setWindowTitle(tr("Results Table Properties — %1").arg(instance.title));
    resize(680, 480);

    auto *root = new QVBoxLayout(this);
    root->setSpacing(10);

    auto *metaGroup = new QGroupBox(tr("Table Settings"), this);
    auto *form = new QFormLayout(metaGroup);

    m_titleEdit = new QLineEdit(instance.title, metaGroup);
    form->addRow(tr("Title:"), m_titleEdit);

    m_analysisCombo = new QComboBox(metaGroup);
    m_analysisCombo->setEditable(true);
    m_analysisCombo->addItem(tr("Auto (from expression prefix or first plot)"), QString());
    m_analysisCombo->addItem(QStringLiteral("ac"), QStringLiteral("ac"));
    m_analysisCombo->addItem(QStringLiteral("tran"), QStringLiteral("tran"));
    m_analysisCombo->addItem(QStringLiteral("dc"), QStringLiteral("dc"));
    m_analysisCombo->addItem(QStringLiteral("op"), QStringLiteral("op"));
    if (!instance.defaultAnalysis.isEmpty()) {
        const int idx = m_analysisCombo->findData(instance.defaultAnalysis);
        if (idx >= 0) {
            m_analysisCombo->setCurrentIndex(idx);
        } else {
            m_analysisCombo->setCurrentText(instance.defaultAnalysis);
        }
    }
    form->addRow(tr("Default Analysis:"), m_analysisCombo);

    auto *fmtRow = new QHBoxLayout();
    m_complexCombo = new QComboBox(metaGroup);
    m_complexCombo->addItem(tr("Polar (|Z| ∠ θ°)"), static_cast<int>(core::ComplexFormat::Polar));
    m_complexCombo->addItem(tr("Rectangular (a + jb)"),
                            static_cast<int>(core::ComplexFormat::Rectangular));
    m_complexCombo->addItem(tr("Both (Polar + Rect)"), static_cast<int>(core::ComplexFormat::Both));
    m_complexCombo->addItem(tr("dB ∠ θ°"), static_cast<int>(core::ComplexFormat::DbAngle));
    const int cIdx = m_complexCombo->findData(static_cast<int>(instance.complexFormat));
    if (cIdx >= 0) {
        m_complexCombo->setCurrentIndex(cIdx);
    }

    m_precisionSpin = new QSpinBox(metaGroup);
    m_precisionSpin->setRange(2, 8);
    m_precisionSpin->setValue(instance.precision);

    m_maxRowsSpin = new QSpinBox(metaGroup);
    m_maxRowsSpin->setRange(1, 50);
    m_maxRowsSpin->setValue(instance.maxSweepRows);

    fmtRow->addWidget(m_complexCombo, 1);
    fmtRow->addWidget(new QLabel(tr("Digits:"), metaGroup));
    fmtRow->addWidget(m_precisionSpin);
    fmtRow->addWidget(new QLabel(tr("Max Sweep Rows:"), metaGroup));
    fmtRow->addWidget(m_maxRowsSpin);
    form->addRow(tr("Complex Format:"), fmtRow);

    root->addWidget(metaGroup);

    auto *rowsGroup = new QGroupBox(tr("Displayed Expressions (leave empty to show all Equations && .meas)"), this);
    auto *rowsLay = new QVBoxLayout(rowsGroup);

    auto *hint = new QLabel(
        tr("Examples: <code>z</code>, <code>ac.v(ch1)/(ac.v(ch2)/100)</code>, "
           "<code>rms(tran.v(ch1))</code>, <code>mag(z)</code>, <code>phase(z)</code>, "
           "<code>at(ac.v(out), 5k)</code>"),
        rowsGroup);
    hint->setWordWrap(true);
    rowsLay->addWidget(hint);

    m_rowsTable = new QTableWidget(0, 4, rowsGroup);
    m_rowsTable->setHorizontalHeaderLabels({tr("Label"), tr("Expression"), tr("Unit"), tr("Format")});
    m_rowsTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_rowsTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_rowsTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_rowsTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_rowsTable->verticalHeader()->setVisible(false);
    m_rowsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    for (const auto &r : instance.rows) {
        addRow(r);
    }
    rowsLay->addWidget(m_rowsTable, 1);

    auto *btnRow = new QHBoxLayout();
    auto *addBtn = new QPushButton(tr("+ Add Expression"), rowsGroup);
    auto *remBtn = new QPushButton(tr("- Remove Selected"), rowsGroup);
    connect(addBtn, &QPushButton::clicked, this, [this]() {
        addRow({QStringLiteral("Z"), QStringLiteral("ac.v(ch1)/(ac.v(ch2)/100)"),
                QStringLiteral("Ω"), core::ComplexFormat::Auto});
    });
    connect(remBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_rowsTable->currentRow();
        if (r >= 0) {
            m_rowsTable->removeRow(r);
        }
    });
    btnRow->addWidget(addBtn);
    btnRow->addWidget(remBtn);
    btnRow->addStretch(1);
    rowsLay->addLayout(btnRow);

    root->addWidget(rowsGroup, 1);

    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(bb);
}

void ResultTablePropertiesDialog::addRow(const core::ResultTableRow &row) {
    const int r = m_rowsTable->rowCount();
    m_rowsTable->insertRow(r);
    m_rowsTable->setItem(r, 0, new QTableWidgetItem(row.label));
    m_rowsTable->setItem(r, 1, new QTableWidgetItem(row.expression));
    m_rowsTable->setItem(r, 2, new QTableWidgetItem(row.unit));
    m_rowsTable->setCellWidget(r, 3, makeRowFormatCombo(row.complexFormat, m_rowsTable));
}

core::ResultTableInstance ResultTablePropertiesDialog::resultInstance() const {
    core::ResultTableInstance out = m_original;
    const QString t = m_titleEdit->text().trimmed();
    out.title = t.isEmpty() ? QStringLiteral("Calculations") : t;
    const QString typedAnalysis = m_analysisCombo->currentText().trimmed();
    const int idx = m_analysisCombo->currentIndex();
    if (idx >= 0 && m_analysisCombo->itemText(idx) == typedAnalysis) {
        out.defaultAnalysis = m_analysisCombo->itemData(idx).toString();
    } else {
        out.defaultAnalysis = typedAnalysis;
    }
    out.complexFormat =
        static_cast<core::ComplexFormat>(m_complexCombo->currentData().toInt());
    out.precision = m_precisionSpin->value();
    out.maxSweepRows = m_maxRowsSpin->value();

    out.rows.clear();
    for (int r = 0; r < m_rowsTable->rowCount(); ++r) {
        const auto *lItem = m_rowsTable->item(r, 0);
        const auto *eItem = m_rowsTable->item(r, 1);
        const auto *uItem = m_rowsTable->item(r, 2);
        const auto *fCombo = qobject_cast<QComboBox *>(m_rowsTable->cellWidget(r, 3));
        const QString expr = eItem ? eItem->text().trimmed() : QString();
        if (expr.isEmpty()) {
            continue;
        }
        core::ResultTableRow row;
        row.label = lItem ? lItem->text().trimmed() : QString();
        row.expression = expr;
        row.unit = uItem ? uItem->text().trimmed() : QString();
        row.complexFormat = fCombo ? static_cast<core::ComplexFormat>(fCombo->currentData().toInt())
                                   : core::ComplexFormat::Auto;
        out.rows.push_back(std::move(row));
    }
    return out;
}

} // namespace qucsse::app
