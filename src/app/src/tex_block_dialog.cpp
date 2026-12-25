#include "tex_block_dialog.h"

#include "qucsse/integrations/text_editor_host.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QShortcut>
#include <QSplitter>
#include <QVBoxLayout>

namespace qucsse::app {

QString TexBlockDialog::defaultTexPreamble() {
    return QStringLiteral(
        "\\usepackage{amsmath,amssymb}\n"
        "% Add extra packages or custom macros here, e.g.:\n"
        "% \\usepackage{siunitx}\n"
        "% \\newcommand{\\jw}{\\mathrm{j}\\omega}\n");
}

TexBlockDialog::TexBlockDialog(const core::SymbolicCardInstance &instance,
                               bool kateViMode,
                               QWidget *parent)
    : QDialog(parent), m_original(instance) {
    setWindowTitle(tr("TeX"));
    resize(700, instance.texAdvancedMode ? 580 : 430);

    auto *root = new QVBoxLayout(this);
    root->setSpacing(8);

    auto *topRow = new QHBoxLayout();
    topRow->addWidget(new QLabel(tr("Title:"), this));
    m_titleEdit = new QLineEdit(instance.title, this);
    m_titleEdit->setPlaceholderText(tr("Optional title (e.g. Impedance, Transfer Function)"));
    topRow->addWidget(m_titleEdit, 1);

    m_showFrameCheck = new QCheckBox(tr("Show frame && title"), this);
    m_showFrameCheck->setChecked(instance.showFrame);
    topRow->addWidget(m_showFrameCheck);

    m_advancedCheck = new QCheckBox(tr("Advanced Mode"), this);
    m_advancedCheck->setToolTip(tr("Show and edit a custom LaTeX preamble (packages, macros, or \\documentclass)."));
    m_advancedCheck->setChecked(instance.texAdvancedMode);
    topRow->addWidget(m_advancedCheck);
    root->addLayout(topRow);

    m_splitter = new QSplitter(Qt::Vertical, this);

    // Collapsible Preamble editor (Kate in LaTeX mode)
    m_preambleGroup = new QGroupBox(tr("LaTeX Preamble (packages, macros, or \\documentclass)"), m_splitter);
    auto *preLay = new QVBoxLayout(m_preambleGroup);
    preLay->setContentsMargins(6, 6, 6, 6);
    m_preambleEditor = integrations::createTextEditorHost(m_preambleGroup, this);
    m_preambleEditor->setText(
        instance.texPreamble.isEmpty() ? defaultTexPreamble() : instance.texPreamble);
    m_preambleEditor->setHighlightingMode(QStringLiteral("LaTeX"));
    m_preambleEditor->setViModeEnabled(kateViMode);
    m_preambleEditor->widget()->setMinimumHeight(110);
    preLay->addWidget(m_preambleEditor->widget(), 1);
    m_splitter->addWidget(m_preambleGroup);

    // Body TeX editor (Kate in LaTeX mode)
    auto *bodyGroup = new QGroupBox(tr("TeX"), m_splitter);
    auto *bodyLay = new QVBoxLayout(bodyGroup);
    bodyLay->setContentsMargins(6, 6, 6, 6);
    m_texEditor = integrations::createTextEditorHost(bodyGroup, this);
    m_texEditor->setText(instance.texCode);
    m_texEditor->setHighlightingMode(QStringLiteral("LaTeX"));
    m_texEditor->setViModeEnabled(kateViMode);
    m_texEditor->widget()->setMinimumHeight(200);
    bodyLay->addWidget(m_texEditor->widget(), 1);
    m_splitter->addWidget(bodyGroup);

    m_splitter->setStretchFactor(0, 1);
    m_splitter->setStretchFactor(1, 2);
    root->addWidget(m_splitter, 1);

    auto *hint = new QLabel(
        tr("Write LaTeX math (e.g. <code>Z(j\\omega) = R + \\frac{1}{j\\omega C}</code>), "
           "multiline <code>\\\\</code>, <code>\\begin{aligned}...\\end{aligned}</code>, or "
           "<code>\\begin{circuitikz}...\\end{circuitikz}</code>. Press <b>Ctrl+Enter</b> to apply."),
        this);
    hint->setWordWrap(true);
    root->addWidget(hint);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(buttons);

    auto *applyShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Return), this);
    connect(applyShortcut, &QShortcut::activated, this, &QDialog::accept);
    auto *applyEnterShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Enter), this);
    connect(applyEnterShortcut, &QShortcut::activated, this, &QDialog::accept);

    connect(m_advancedCheck, &QCheckBox::toggled, this,
            &TexBlockDialog::updateAdvancedVisibility);
    updateAdvancedVisibility(instance.texAdvancedMode);

    m_texEditor->widget()->setFocus();
}

void TexBlockDialog::updateAdvancedVisibility(bool advanced) {
    if (m_preambleGroup) {
        m_preambleGroup->setVisible(advanced);
    }
    if (advanced && m_preambleEditor && m_preambleEditor->text().trimmed().isEmpty()) {
        m_preambleEditor->setText(defaultTexPreamble());
    }
    if (advanced && height() < 540) {
        resize(width(), 580);
    }
}

core::SymbolicCardInstance TexBlockDialog::resultInstance() const {
    core::SymbolicCardInstance out = m_original;
    out.analysisType = QStringLiteral("tex_block");
    out.title = m_titleEdit->text().trimmed();
    out.showFrame = m_showFrameCheck->isChecked();
    out.texAdvancedMode = m_advancedCheck->isChecked();
    if (m_preambleEditor && out.texAdvancedMode) {
        out.texPreamble = m_preambleEditor->text();
    }
    if (m_texEditor) {
        out.texCode = m_texEditor->text();
    }
    if (out.texCode != m_original.texCode ||
        out.texAdvancedMode != m_original.texAdvancedMode ||
        out.texPreamble != m_original.texPreamble) {
        out.cachedSvg.clear();
        out.cachedSvgHash.clear();
        out.runtimeStatus.clear();
    }
    return out;
}

} // namespace qucsse::app
