#include "qucsse/plotting/result_table_widget.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

namespace qucsse::plotting {

ResultTableTabWidget::ResultTableTabWidget(QWidget *parent) : QWidget(parent) {
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(4, 4, 4, 4);
    root->setSpacing(6);

    auto *bar = new QHBoxLayout();
    bar->setSpacing(6);

    bar->addWidget(new QLabel(tr("Complex:"), this));
    m_formatCombo = new QComboBox(this);
    m_formatCombo->addItem(tr("Polar (|Z| ∠ θ°)"), static_cast<int>(core::ComplexFormat::Polar));
    m_formatCombo->addItem(tr("Rectangular (a + jb)"),
                           static_cast<int>(core::ComplexFormat::Rectangular));
    m_formatCombo->addItem(tr("Both (Polar + Rect)"), static_cast<int>(core::ComplexFormat::Both));
    m_formatCombo->addItem(tr("dB ∠ θ°"), static_cast<int>(core::ComplexFormat::DbAngle));
    connect(m_formatCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this]() {
        m_config.complexFormat =
            static_cast<core::ComplexFormat>(m_formatCombo->currentData().toInt());
        rebuildView();
    });
    bar->addWidget(m_formatCombo);

    bar->addWidget(new QLabel(tr("Digits:"), this));
    m_precisionSpin = new QSpinBox(this);
    m_precisionSpin->setRange(2, 8);
    m_precisionSpin->setValue(4);
    connect(m_precisionSpin, qOverload<int>(&QSpinBox::valueChanged), this, [this](int v) {
        m_config.precision = v;
        rebuildView();
    });
    bar->addWidget(m_precisionSpin);

    m_addExprEdit = new QLineEdit(this);
    m_addExprEdit->setPlaceholderText(
        tr("Add expression (e.g. Z = ac.v(ch1)/(ac.v(ch2)/100), rms(tran.v(ch1)))"));
    connect(m_addExprEdit, &QLineEdit::returnPressed, this, &ResultTableTabWidget::onAddExpression);
    auto *addBtn = new QPushButton(tr("+ Row"), this);
    connect(addBtn, &QPushButton::clicked, this, &ResultTableTabWidget::onAddExpression);
    bar->addWidget(m_addExprEdit, 1);
    bar->addWidget(addBtn);

    auto *csvBtn = new QPushButton(tr("CSV"), this);
    connect(csvBtn, &QPushButton::clicked, this, &ResultTableTabWidget::onExportCsv);
    auto *texBtn = new QPushButton(tr("Copy LaTeX"), this);
    connect(texBtn, &QPushButton::clicked, this, &ResultTableTabWidget::onCopyLatex);
    auto *embedBtn = new QPushButton(tr("Embed"), this);
    embedBtn->setToolTip(tr("Place this results table onto the schematic canvas"));
    connect(embedBtn, &QPushButton::clicked, this,
            [this]() { emit embedTableRequested(m_config); });

    bar->addWidget(csvBtn);
    bar->addWidget(texBtn);
    bar->addWidget(embedBtn);
    root->addLayout(bar);

    m_tableWidget = new QTableWidget(this);
    m_tableWidget->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tableWidget->setAlternatingRowColors(true);
    m_tableWidget->horizontalHeader()->setStretchLastSection(true);
    m_tableWidget->verticalHeader()->setVisible(false);
    root->addWidget(m_tableWidget, 1);
}

void ResultTableTabWidget::setTableConfig(core::ResultTableInstance config) {
    m_config = std::move(config);
    {
        const QSignalBlocker b1(m_formatCombo);
        const QSignalBlocker b2(m_precisionSpin);
        const int idx = m_formatCombo->findData(static_cast<int>(m_config.complexFormat));
        if (idx >= 0) {
            m_formatCombo->setCurrentIndex(idx);
        }
        m_precisionSpin->setValue(m_config.precision);
    }
    rebuildView();
}

void ResultTableTabWidget::refresh(const simulation::SimulationDataset &dataset,
                                   const CalculationContext &context) {
    m_lastDataset = &dataset;
    m_lastContext = context;
    rebuildView();
}

void ResultTableTabWidget::rebuildView() {
    if (!m_lastDataset) {
        return;
    }
    m_evaluated = CalculationEngine::evaluateResultTable(m_config, *m_lastDataset, m_lastContext,
                                                         /*clampSweepRows=*/false);
    m_tableWidget->clear();
    m_tableWidget->setColumnCount(static_cast<int>(m_evaluated.columnHeaders.size()));
    m_tableWidget->setHorizontalHeaderLabels(m_evaluated.columnHeaders);
    m_tableWidget->setRowCount(static_cast<int>(m_evaluated.rows.size()));

    for (int r = 0; r < m_evaluated.rows.size(); ++r) {
        const auto &row = m_evaluated.rows.at(r);
        for (int c = 0; c < row.size(); ++c) {
            auto *item = new QTableWidgetItem(row.at(c));
            if (c > 0) {
                item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            }
            m_tableWidget->setItem(r, c, item);
        }
    }
    m_tableWidget->resizeColumnsToContents();
}

void ResultTableTabWidget::onAddExpression() {
    const QString raw = m_addExprEdit->text().trimmed();
    if (raw.isEmpty()) {
        return;
    }
    core::ResultTableRow row;
    const qsizetype eq = raw.indexOf(QLatin1Char('='));
    if (eq > 0 && !raw.left(eq).contains(QLatin1Char('('))) {
        row.label = raw.left(eq).trimmed();
        row.expression = raw.mid(eq + 1).trimmed();
    } else {
        row.label = raw;
        row.expression = raw;
    }
    m_config.rows.push_back(std::move(row));
    m_addExprEdit->clear();
    rebuildView();
}

void ResultTableTabWidget::onExportCsv() {
    const QString path = QFileDialog::getSaveFileName(this, tr("Export Table as CSV"),
                                                      QStringLiteral("calculations.csv"),
                                                      tr("CSV Files (*.csv);;All Files (*)"));
    if (path.isEmpty()) {
        return;
    }
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        QMessageBox::warning(this, tr("Export Failed"), f.errorString());
        return;
    }
    f.write(CalculationEngine::toCsv(m_evaluated).toUtf8());
}

void ResultTableTabWidget::onCopyLatex() {
    const QString tex = CalculationEngine::toLatexTabular(m_evaluated, m_config.title);
    if (auto *cb = QApplication::clipboard()) {
        cb->setText(tex);
    }
}

} // namespace qucsse::plotting
