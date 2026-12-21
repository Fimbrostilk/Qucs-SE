#include "property_inspector_widget.h"

#include <QFontDatabase>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace qucsse::app {

PropertyInspectorWidget::PropertyInspectorWidget(QWidget *parent) : QWidget(parent) {
    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(6, 6, 6, 6);
    rootLayout->setSpacing(8);

    // Selection group
    m_selectionGroup = new QGroupBox(tr("Selected Item"), this);
    auto *selForm = new QFormLayout(m_selectionGroup);

    m_selectionInfoLabel = new QLabel(tr("Select a component or net label on the canvas."), this);
    m_selectionInfoLabel->setWordWrap(true);
    selForm->addRow(m_selectionInfoLabel);

    m_designatorEdit = new QLineEdit(this);
    m_valueEdit = new QLineEdit(this);
    m_applySelectionBtn = new QPushButton(tr("Apply Changes"), this);

    selForm->addRow(tr("Name / Designator:"), m_designatorEdit);
    selForm->addRow(tr("Value / Model:"), m_valueEdit);
    selForm->addRow(m_applySelectionBtn);

    connect(m_applySelectionBtn, &QPushButton::clicked, this,
            &PropertyInspectorWidget::onApplySelection);
    connect(m_designatorEdit, &QLineEdit::returnPressed, this,
            &PropertyInspectorWidget::onApplySelection);
    connect(m_valueEdit, &QLineEdit::returnPressed, this,
            &PropertyInspectorWidget::onApplySelection);

    rootLayout->addWidget(m_selectionGroup);

    // Circuit & SPICE directives group
    auto *circuitGroup = new QGroupBox(tr("Circuit & SPICE Directives"), this);
    auto *circLayout = new QVBoxLayout(circuitGroup);

    auto *titleRow = new QFormLayout();
    m_titleEdit = new QLineEdit(this);
    titleRow->addRow(tr("Title:"), m_titleEdit);
    circLayout->addLayout(titleRow);

    auto *dirLabel = new QLabel(tr("SPICE Directives (one per line):"), this);
    circLayout->addWidget(dirLabel);

    m_directivesEdit = new QPlainTextEdit(this);
    m_directivesEdit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_directivesEdit->setPlaceholderText(QStringLiteral(".ac dec 20 10 1Meg\n.tran 5u 2m"));
    m_directivesEdit->setMaximumHeight(110);
    circLayout->addWidget(m_directivesEdit);

    auto *applyDirBtn = new QPushButton(tr("Apply Circuit & Directives"), this);
    connect(applyDirBtn, &QPushButton::clicked, this, &PropertyInspectorWidget::onApplyDirectives);
    circLayout->addWidget(applyDirBtn);

    rootLayout->addWidget(circuitGroup);
    rootLayout->addStretch(1);

    clearSelection();
}

void PropertyInspectorWidget::showComponent(const core::ComponentInstance &comp) {
    m_selectionKind = SelectionKind::Component;
    m_activeId = comp.id;
    m_activeParams = comp.parameters;

    m_selectionInfoLabel->setText(tr("Component: %1").arg(comp.symbolId));
    m_designatorEdit->setEnabled(true);
    m_designatorEdit->setText(comp.designator);
    m_valueEdit->setEnabled(true);
    m_valueEdit->setText(comp.value());
    m_applySelectionBtn->setEnabled(true);
}

void PropertyInspectorWidget::showLabel(const core::NetLabel &label) {
    m_selectionKind = SelectionKind::Label;
    m_activeId = label.id;
    m_activeParams.clear();

    m_selectionInfoLabel->setText(tr("Net Label"));
    m_designatorEdit->setEnabled(true);
    m_designatorEdit->setText(label.name);
    m_valueEdit->setEnabled(false);
    m_valueEdit->clear();
    m_applySelectionBtn->setEnabled(true);
}

void PropertyInspectorWidget::clearSelection() {
    m_selectionKind = SelectionKind::None;
    m_activeId.clear();
    m_activeParams.clear();

    m_selectionInfoLabel->setText(tr("Select a component or net label on the canvas."));
    m_designatorEdit->setEnabled(false);
    m_designatorEdit->clear();
    m_valueEdit->setEnabled(false);
    m_valueEdit->clear();
    m_applySelectionBtn->setEnabled(false);
}

void PropertyInspectorWidget::setDocumentMetadata(const QString &title,
                                                  const QStringList &directives) {
    m_titleEdit->setText(title);
    m_directivesEdit->setPlainText(directives.join(QLatin1Char('\n')));
}

void PropertyInspectorWidget::onApplySelection() {
    if (m_selectionKind == SelectionKind::Component && !m_activeId.isEmpty()) {
        QMap<QString, QString> updated = m_activeParams;
        updated.insert(QStringLiteral("value"), m_valueEdit->text().trimmed());
        emit componentEdited(m_activeId, m_designatorEdit->text().trimmed(), updated);
    } else if (m_selectionKind == SelectionKind::Label && !m_activeId.isEmpty()) {
        emit labelEdited(m_activeId, m_designatorEdit->text().trimmed());
    }
}

void PropertyInspectorWidget::onApplyDirectives() {
    const QString title = m_titleEdit->text().trimmed();
    QStringList dirs;
    for (const QString &line : m_directivesEdit->toPlainText().split(QLatin1Char('\n'))) {
        if (!line.trimmed().isEmpty()) {
            dirs << line.trimmed();
        }
    }
    emit documentMetadataEdited(title.isEmpty() ? QStringLiteral("Untitled Circuit") : title, dirs);
}

} // namespace qucsse::app
