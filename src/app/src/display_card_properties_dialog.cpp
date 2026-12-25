#include "display_card_properties_dialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QSpinBox>
#include <QVBoxLayout>

namespace qucsse::app {

DisplayCardPropertiesDialog::DisplayCardPropertiesDialog(const core::SymbolicCardInstance &instance,
                                                         QWidget *parent)
    : QDialog(parent), m_original(instance) {
    setWindowTitle(tr("Live Display Block — %1")
                       .arg(instance.title.isEmpty() ? tr("Display") : instance.title));
    resize(560, 420);

    auto *root = new QVBoxLayout(this);
    root->setSpacing(10);

    auto *metaGroup = new QGroupBox(tr("Display Settings"), this);
    auto *form = new QFormLayout(metaGroup);

    m_titleEdit = new QLineEdit(instance.title, metaGroup);
    m_titleEdit->setPlaceholderText(tr("e.g. s-Domain Model, Symbolic Output, Variables"));
    form->addRow(tr("Title:"), m_titleEdit);

    m_modeCombo = new QComboBox(metaGroup);
    m_modeCombo->addItem(tr("Variables — Any Simulator (LaTeX in Lcapy / Numeric in SPICE)"),
                         QStringLiteral("live_vars"));
    m_modeCombo->addItem(tr("Lcapy show() Output (LaTeX, auto-updates on F5)"),
                         QStringLiteral("live_show"));
    m_modeCombo->addItem(tr("Lcapy draw() Diagram (CircuiTikZ, auto-updates on F5)"),
                         QStringLiteral("live_draw"));
    if (!instance.isLiveDisplay() && !instance.isTexBlock()) {
        m_modeCombo->addItem(tr("Static Embedded Snapshot (no auto-update)"),
                             instance.analysisType);
    }
    const int modeIdx = m_modeCombo->findData(instance.analysisType);
    if (modeIdx >= 0) {
        m_modeCombo->setCurrentIndex(modeIdx);
    }
    connect(m_modeCombo, qOverload<int>(&QComboBox::currentIndexChanged), this,
            &DisplayCardPropertiesDialog::updateModeVisibility);
    form->addRow(tr("Mode:"), m_modeCombo);

    m_showFrameCheck = new QCheckBox(tr("Show frame && title bar on schematic"), metaGroup);
    m_showFrameCheck->setChecked(instance.showFrame);
    form->addRow(QString(), m_showFrameCheck);

    root->addWidget(metaGroup);

    // Filter group (for live_show and live_draw)
    m_filterGroup = new QGroupBox(tr("Target Filter"), this);
    auto *fLay = new QVBoxLayout(m_filterGroup);
    m_filterHint = new QLabel(m_filterGroup);
    m_filterHint->setWordWrap(true);
    fLay->addWidget(m_filterHint);
    m_filterEdit = new QLineEdit(instance.targetFilter, m_filterGroup);
    fLay->addWidget(m_filterEdit);
    root->addWidget(m_filterGroup);

    // Variables group (for live_vars)
    m_varsGroup = new QGroupBox(tr("Variables / Expressions"), this);
    auto *vLay = new QVBoxLayout(m_varsGroup);

    auto *vHint = new QLabel(
        tr("List one variable or <code>Label = expr</code> per line. Leave empty to display all "
           "computed variables automatically.\n"
           "In <b>Lcapy</b>, expressions render in LaTeX (and a single circuit/model variable renders "
           "as a diagram). In <b>SPICE</b>, values format numerically."),
        m_varsGroup);
    vHint->setWordWrap(true);
    vLay->addWidget(vHint);

    m_varsEdit = new QPlainTextEdit(instance.variablesText, m_varsGroup);
    m_varsEdit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_varsEdit->setPlaceholderText(
        tr("Examples:\nZ\nH\nV_out = cct_sym['out'].V(s)\n# Or SPICE:\nZ = ac.v(ch1)/(ac.v(ch2)/100)"));
    m_varsEdit->setMinimumHeight(110);
    vLay->addWidget(m_varsEdit, 1);

    auto *spiceRow = new QHBoxLayout();
    spiceRow->addWidget(new QLabel(tr("SPICE Complex Format:"), m_varsGroup));
    m_complexCombo = new QComboBox(m_varsGroup);
    m_complexCombo->addItem(tr("Both (Polar + Rect)"), static_cast<int>(core::ComplexFormat::Both));
    m_complexCombo->addItem(tr("Polar (|Z| ∠ θ°)"), static_cast<int>(core::ComplexFormat::Polar));
    m_complexCombo->addItem(tr("Rectangular (a + jb)"),
                            static_cast<int>(core::ComplexFormat::Rectangular));
    m_complexCombo->addItem(tr("dB ∠ θ°"), static_cast<int>(core::ComplexFormat::DbAngle));
    const int cIdx = m_complexCombo->findData(static_cast<int>(instance.complexFormat));
    if (cIdx >= 0) {
        m_complexCombo->setCurrentIndex(cIdx);
    }
    spiceRow->addWidget(m_complexCombo, 1);

    spiceRow->addWidget(new QLabel(tr("Digits:"), m_varsGroup));
    m_precisionSpin = new QSpinBox(m_varsGroup);
    m_precisionSpin->setRange(2, 8);
    m_precisionSpin->setValue(instance.precision);
    spiceRow->addWidget(m_precisionSpin);
    vLay->addLayout(spiceRow);

    root->addWidget(m_varsGroup, 1);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);

    updateModeVisibility();
}

void DisplayCardPropertiesDialog::updateModeVisibility() {
    const QString mode = m_modeCombo->currentData().toString();
    const bool isShow = (mode == QStringLiteral("live_show"));
    const bool isDraw = (mode == QStringLiteral("live_draw"));
    const bool isVars = (mode == QStringLiteral("live_vars"));

    m_filterGroup->setVisible(isShow || isDraw);
    m_varsGroup->setVisible(isVars);

    if (isShow) {
        m_filterHint->setText(
            tr("Optional: enter comma-separated <code>show()</code> labels or 1-based indices "
               "(e.g. <code>Z(s), Z(jω)</code> or <code>1</code>). Leave empty to show all."));
        m_filterEdit->setPlaceholderText(tr("All show() results (optional filter)"));
    } else if (isDraw) {
        m_filterHint->setText(
            tr("Optional: enter a <code>draw()</code> title, 1-based diagram index, or Python "
               "variable/expression (e.g. <code>s-Domain Model</code>, <code>1</code>, or "
               "<code>cct_sym.s_model()</code>). Leave empty for the first diagram."));
        m_filterEdit->setPlaceholderText(tr("First draw() diagram (optional title / index / var)"));
    }
}

core::SymbolicCardInstance DisplayCardPropertiesDialog::resultInstance() const {
    core::SymbolicCardInstance out = m_original;
    out.title = m_titleEdit->text().trimmed();
    out.analysisType = m_modeCombo->currentData().toString();
    out.showFrame = m_showFrameCheck->isChecked();
    out.targetFilter = m_filterEdit->text().trimmed();
    out.variablesText = m_varsEdit->toPlainText();
    out.complexFormat =
        static_cast<core::ComplexFormat>(m_complexCombo->currentData().toInt());
    out.precision = m_precisionSpin->value();
    if (out.analysisType != m_original.analysisType ||
        out.targetFilter != m_original.targetFilter ||
        out.variablesText != m_original.variablesText) {
        out.runtimeStatus.clear();
    }
    return out;
}

} // namespace qucsse::app
