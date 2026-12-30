#include "display_card_properties_dialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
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
                                                         const QString &activeEngineId,
                                                         QWidget *parent)
    : QDialog(parent), m_original(instance) {
    setWindowTitle(tr("Results Display — %1")
                       .arg(instance.title.isEmpty() ? tr("Results Display") : instance.title));
    resize(560, 420);

    const bool isLcapy =
        (activeEngineId.trimmed().compare(QStringLiteral("lcapy"), Qt::CaseInsensitive) == 0);

    auto *root = new QVBoxLayout(this);
    root->setSpacing(10);

    auto *metaGroup = new QGroupBox(tr("Display Settings"), this);
    auto *form = new QFormLayout(metaGroup);

    m_titleEdit = new QLineEdit(instance.title, metaGroup);
    m_titleEdit->setPlaceholderText(tr("e.g. Simulator Output, Measurements, Symbolic Result"));
    form->addRow(tr("Title:"), m_titleEdit);

    m_modeCombo = new QComboBox(metaGroup);
    if (isLcapy) {
        m_modeCombo->addItem(tr("Lcapy show() Output (LaTeX, auto-updates on F5)"),
                             QStringLiteral("live_show"));
        m_modeCombo->addItem(tr("Lcapy draw() Diagram (CircuiTikZ, auto-updates on F5)"),
                             QStringLiteral("live_draw"));
        m_modeCombo->addItem(tr("Variables (LaTeX, auto-updates on F5)"),
                             QStringLiteral("live_vars"));
        m_modeCombo->addItem(tr("Raw Simulator Output (verbatim stdout)"),
                             QStringLiteral("live_raw"));
    } else {
        m_modeCombo->addItem(tr("Raw Simulator Output (verbatim stdout / log)"),
                             QStringLiteral("live_raw"));
        m_modeCombo->addItem(tr("Variables && .meas (formatted numeric / complex)"),
                             QStringLiteral("live_vars"));
    }

    if (m_modeCombo->findData(instance.analysisType) < 0 && !instance.isTexBlock()) {
        if (instance.analysisType == QStringLiteral("live_show")) {
            m_modeCombo->addItem(tr("Lcapy show() Output"), QStringLiteral("live_show"));
        } else if (instance.analysisType == QStringLiteral("live_draw")) {
            m_modeCombo->addItem(tr("Lcapy draw() Diagram"), QStringLiteral("live_draw"));
        } else {
            m_modeCombo->addItem(tr("Static Embedded Snapshot (no auto-update)"),
                                 instance.analysisType);
        }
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

    // Filter group (for live_raw, live_show, and live_draw)
    m_filterGroup = new QGroupBox(tr("Filter / Target"), this);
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
        tr("List one variable, .meas name, or <code>Label = expr</code> per line. Leave empty to "
           "display all simulator measurements automatically.\n"
           "In <b>SPICE</b>, values format numerically (Polar/Rect/dB∠). In <b>Lcapy</b>, "
           "expressions render in LaTeX."),
        m_varsGroup);
    vHint->setWordWrap(true);
    vLay->addWidget(vHint);

    m_varsEdit = new QPlainTextEdit(instance.variablesText, m_varsGroup);
    m_varsEdit->setPlaceholderText(
        tr("Examples:\n# SPICE .meas or vector expressions:\nz_eq\nv_out = ac.v(out)\n# Or Lcapy:\nZ\nH"));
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
    const bool isRaw = (mode == QStringLiteral("live_raw"));
    const bool isShow = (mode == QStringLiteral("live_show"));
    const bool isDraw = (mode == QStringLiteral("live_draw"));
    const bool isVars = (mode == QStringLiteral("live_vars"));

    m_filterGroup->setVisible(isRaw || isShow || isDraw);
    m_varsGroup->setVisible(isVars);

    if (isRaw) {
        m_filterGroup->setTitle(tr("Output Filter (Optional)"));
        m_filterHint->setText(
            tr("Leave empty to show the complete raw simulator stdout/log verbatim, or enter a "
               "substring to keep only matching lines (e.g. <code>z_eq</code> or <code>v(out)</code>)."));
        m_filterEdit->setPlaceholderText(tr("Empty = full verbatim simulator output"));
    } else if (isShow) {
        m_filterGroup->setTitle(tr("Target Filter"));
        m_filterHint->setText(
            tr("Optional: enter comma-separated <code>show()</code> labels or 1-based indices "
               "(e.g. <code>Z(s), Z(jω)</code> or <code>1</code>). Leave empty to show all."));
        m_filterEdit->setPlaceholderText(tr("All show() results (optional filter)"));
    } else if (isDraw) {
        m_filterGroup->setTitle(tr("Target Filter"));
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
