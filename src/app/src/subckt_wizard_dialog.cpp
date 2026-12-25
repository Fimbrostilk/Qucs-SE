#include "subckt_wizard_dialog.h"

#include "qucsse/schematic/symbol_renderer.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSplitter>
#include <QVBoxLayout>

#include <algorithm>

namespace qucsse::app {

namespace {

QString sanitizeFileName(const QString &id) {
    QString out = id;
    out.replace(QLatin1Char(':'), QLatin1Char('_'));
    out.replace(QLatin1Char('/'), QLatin1Char('_'));
    out.replace(QLatin1Char('\\'), QLatin1Char('_'));
    out.replace(QLatin1Char(' '), QLatin1Char('_'));
    if (out.isEmpty()) {
        out = QStringLiteral("custom_subckt");
    }
    if (!out.endsWith(QStringLiteral(".sym.json"), Qt::CaseInsensitive)) {
        out += QStringLiteral(".sym.json");
    }
    return out;
}

} // namespace

SubcktWizardDialog::SubcktWizardDialog(const QString &defaultSaveDir, QWidget *parent)
    : QDialog(parent), m_defaultSaveDir(defaultSaveDir) {
    setWindowTitle(tr("Import SPICE .subckt Symbol Wizard — Qucs-SE"));
    resize(860, 620);

    auto *root = new QVBoxLayout(this);
    root->setSpacing(10);

    // Top bar
    auto *topRow = new QHBoxLayout();
    auto *loadFileBtn = new QPushButton(tr("Load .lib / .sub / .cir File..."), this);
    connect(loadFileBtn, &QPushButton::clicked, this, &SubcktWizardDialog::loadFromFile);
    auto *exampleBtn = new QPushButton(tr("Insert Example .subckt"), this);
    connect(exampleBtn, &QPushButton::clicked, this, &SubcktWizardDialog::insertExampleSubckt);
    topRow->addWidget(loadFileBtn);
    topRow->addWidget(exampleBtn);
    topRow->addStretch(1);
    root->addLayout(topRow);

    auto *splitter = new QSplitter(Qt::Horizontal, this);

    // Left: SPICE text input
    auto *leftWidget = new QWidget(splitter);
    auto *leftLayout = new QVBoxLayout(leftWidget);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->addWidget(new QLabel(tr("Paste SPICE .subckt definition or load a library file:"), leftWidget));

    m_sourceEdit = new QPlainTextEdit(leftWidget);
    m_sourceEdit->setPlaceholderText(
        tr(".subckt MY_AMP inp inm out params: gain=10\n"
           "E1 out 0 inp inm {gain}\n"
           ".ends MY_AMP"));
    QFont mono(QStringLiteral("Monospace"));
    mono.setStyleHint(QFont::TypeWriter);
    m_sourceEdit->setFont(mono);
    connect(m_sourceEdit, &QPlainTextEdit::textChanged, this, &SubcktWizardDialog::parseSubcktInput);
    leftLayout->addWidget(m_sourceEdit, 1);

    m_statusLabel = new QLabel(tr("Paste a .subckt block to detect pins automatically."), leftWidget);
    m_statusLabel->setWordWrap(true);
    leftLayout->addWidget(m_statusLabel);

    // Right: Configuration & Preview
    auto *rightWidget = new QWidget(splitter);
    auto *rightLayout = new QVBoxLayout(rightWidget);
    rightLayout->setContentsMargins(6, 0, 0, 0);

    auto *cfgGroup = new QGroupBox(tr("Generated Symbol Settings"), rightWidget);
    auto *form = new QFormLayout(cfgGroup);

    m_subcktCombo = new QComboBox(cfgGroup);
    connect(m_subcktCombo, &QComboBox::currentIndexChanged, this, [this](int idx) {
        if (idx >= 0 && idx < m_parsedDefs.size()) {
            const auto &def = m_parsedDefs.at(idx);
            m_idEdit->setText(QStringLiteral("custom:%1").arg(def.name));
            m_nameEdit->setText(def.name);
        }
        updatePreview();
    });
    form->addRow(tr("Detected .subckt:"), m_subcktCombo);

    m_idEdit = new QLineEdit(cfgGroup);
    connect(m_idEdit, &QLineEdit::textChanged, this, &SubcktWizardDialog::updatePreview);
    form->addRow(tr("Symbol ID:"), m_idEdit);

    m_nameEdit = new QLineEdit(cfgGroup);
    connect(m_nameEdit, &QLineEdit::textChanged, this, &SubcktWizardDialog::updatePreview);
    form->addRow(tr("Display Name:"), m_nameEdit);

    m_categoryCombo = new QComboBox(cfgGroup);
    m_categoryCombo->setEditable(true);
    m_categoryCombo->addItems({QStringLiteral("Custom"), QStringLiteral("Amplifiers"),
                               QStringLiteral("Semiconductors"), QStringLiteral("Digital"),
                               QStringLiteral("Passives"), QStringLiteral("Sources")});
    connect(m_categoryCombo, &QComboBox::currentTextChanged, this, &SubcktWizardDialog::updatePreview);
    form->addRow(tr("Category:"), m_categoryCombo);

    m_splitPinsCheck = new QCheckBox(tr("Arrange pins on Left && Right sides (DIP style)"), cfgGroup);
    m_splitPinsCheck->setChecked(true);
    connect(m_splitPinsCheck, &QCheckBox::toggled, this, &SubcktWizardDialog::updatePreview);
    form->addRow(QString(), m_splitPinsCheck);

    rightLayout->addWidget(cfgGroup);

    // Linkage options
    auto *linkGroup = new QGroupBox(tr("SPICE Model Linkage"), rightWidget);
    auto *linkLayout = new QVBoxLayout(linkGroup);
    m_embedRadio = new QRadioButton(tr("Embed .subckt block inside symbol (self-contained)"), linkGroup);
    m_includeRadio = new QRadioButton(tr("Emit .include directive for library file:"), linkGroup);
    m_externalRadio = new QRadioButton(tr("None (user provides .include / .lib manually)"), linkGroup);
    m_embedRadio->setChecked(true);
    m_includePathEdit = new QLineEdit(linkGroup);
    m_includePathEdit->setPlaceholderText(tr("/path/to/model.lib"));

    connect(m_embedRadio, &QRadioButton::toggled, this, &SubcktWizardDialog::updatePreview);
    connect(m_includeRadio, &QRadioButton::toggled, this, &SubcktWizardDialog::updatePreview);
    connect(m_externalRadio, &QRadioButton::toggled, this, &SubcktWizardDialog::updatePreview);
    connect(m_includePathEdit, &QLineEdit::textChanged, this, &SubcktWizardDialog::updatePreview);

    linkLayout->addWidget(m_embedRadio);
    linkLayout->addWidget(m_includeRadio);
    linkLayout->addWidget(m_includePathEdit);
    linkLayout->addWidget(m_externalRadio);
    rightLayout->addWidget(linkGroup);

    // Preview box
    auto *prevGroup = new QGroupBox(tr("Live Symbol Preview"), rightWidget);
    auto *prevLayout = new QVBoxLayout(prevGroup);
    m_previewLabel = new QLabel(prevGroup);
    m_previewLabel->setAlignment(Qt::AlignCenter);
    m_previewLabel->setMinimumHeight(150);
    m_previewLabel->setFrameShape(QFrame::StyledPanel);
    prevLayout->addWidget(m_previewLabel);

    m_templateLabel = new QLabel(prevGroup);
    m_templateLabel->setWordWrap(true);
    m_templateLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_templateLabel->setFont(mono);
    prevLayout->addWidget(m_templateLabel);
    rightLayout->addWidget(prevGroup, 1);

    splitter->addWidget(leftWidget);
    splitter->addWidget(rightWidget);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 1);
    root->addWidget(splitter, 1);

    // Bottom buttons
    auto *btnRow = new QHBoxLayout();
    m_editBtn = new QPushButton(tr("Customize in Symbol Editor..."), this);
    connect(m_editBtn, &QPushButton::clicked, this, &SubcktWizardDialog::openInSymbolEditor);
    m_saveUserBtn = new QPushButton(tr("Save to User Library"), this);
    m_saveUserBtn->setDefault(true);
    connect(m_saveUserBtn, &QPushButton::clicked, this, &SubcktWizardDialog::saveToUserLibrary);
    m_saveAsBtn = new QPushButton(tr("Save As..."), this);
    connect(m_saveAsBtn, &QPushButton::clicked, this, &SubcktWizardDialog::saveAsFile);
    auto *closeBtn = new QPushButton(tr("Close"), this);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::reject);

    btnRow->addWidget(m_editBtn);
    btnRow->addStretch(1);
    btnRow->addWidget(m_saveUserBtn);
    btnRow->addWidget(m_saveAsBtn);
    btnRow->addWidget(closeBtn);
    root->addLayout(btnRow);

    updatePreview();
}

void SubcktWizardDialog::loadFromFile() {
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Open SPICE Model / Subcircuit File"), QString(),
        tr("SPICE Files (*.lib *.sub *.cir *.sp *.spi *.mod *.txt);;All Files (*)"));
    if (path.isEmpty()) {
        return;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QMessageBox::warning(this, tr("Read Failed"),
                             tr("Could not read file: %1").arg(file.errorString()));
        return;
    }
    m_loadedSourceFile = QFileInfo(path).absoluteFilePath();
    m_includePathEdit->setText(m_loadedSourceFile);
    m_includeRadio->setChecked(true);
    m_sourceEdit->setPlainText(QString::fromUtf8(file.readAll()));
}

void SubcktWizardDialog::insertExampleSubckt() {
    m_loadedSourceFile.clear();
    m_embedRadio->setChecked(true);
    m_sourceEdit->setPlainText(
        QStringLiteral("* Example Differential Gain Stage Subcircuit\n"
                       ".subckt DIFF_AMP inp inm outp outm params: GAIN=20 ROUT=100\n"
                       "Rin inp inm 1Meg\n"
                       "E1 midp 0 inp inm {GAIN/2}\n"
                       "E2 midm 0 inm inp {GAIN/2}\n"
                       "Rop midp outp {ROUT}\n"
                       "Rom midm outm {ROUT}\n"
                       ".ends DIFF_AMP\n"));
}

void SubcktWizardDialog::parseSubcktInput() {
    m_parsedDefs = core::SubcktParser::parseText(m_sourceEdit->toPlainText());
    m_subcktCombo->blockSignals(true);
    m_subcktCombo->clear();
    for (const auto &def : m_parsedDefs) {
        m_subcktCombo->addItem(
            tr("%1 (%2 pins)").arg(def.name).arg(def.pins.size()));
    }
    m_subcktCombo->blockSignals(false);

    if (m_parsedDefs.isEmpty()) {
        m_statusLabel->setText(tr("No .subckt definitions detected yet."));
    } else {
        m_statusLabel->setText(
            tr("Detected %1 subcircuit(s). Select one on the right.").arg(m_parsedDefs.size()));
        const auto &first = m_parsedDefs.first();
        m_idEdit->setText(QStringLiteral("custom:%1").arg(first.name));
        m_nameEdit->setText(first.name);
    }
    updatePreview();
}

void SubcktWizardDialog::updatePreview() {
    const int idx = m_subcktCombo->currentIndex();
    const bool valid = (idx >= 0 && idx < m_parsedDefs.size());
    m_saveUserBtn->setEnabled(valid);
    m_saveAsBtn->setEnabled(valid);
    m_editBtn->setEnabled(valid);
    m_includePathEdit->setEnabled(m_includeRadio->isChecked());

    if (!valid) {
        m_previewLabel->setPixmap(QPixmap());
        m_previewLabel->setText(tr("No subcircuit selected"));
        m_templateLabel->clear();
        return;
    }

    core::SubcktSymbolOptions opts;
    opts.symbolId = m_idEdit->text().trimmed();
    opts.displayName = m_nameEdit->text().trimmed();
    opts.category = m_categoryCombo->currentText().trimmed();
    opts.splitLeftRight = m_splitPinsCheck->isChecked();
    opts.embedDefinition = m_embedRadio->isChecked();
    if (m_includeRadio->isChecked()) {
        opts.includeFilePath = m_includePathEdit->text().trimmed();
    }

    m_previewSymbol = core::SubcktParser::generateSymbol(m_parsedDefs.at(idx), opts);
    m_templateLabel->setText(tr("SPICE: %1").arg(m_previewSymbol.spice.lineTemplate));

    // Render preview pixmap
    const int pw = 280;
    const int ph = 150;
    QPixmap pm(pw, ph);
    pm.fill(palette().color(QPalette::Base));
    QPainter painter(&pm);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF bounds = m_previewSymbol.boundingRect().adjusted(-12, -12, 12, 12);
    const double sx = (pw - 16.0) / std::max(bounds.width(), 1.0);
    const double sy = (ph - 16.0) / std::max(bounds.height(), 1.0);
    const double scale = std::min({sx, sy, 1.5});

    painter.translate(pw / 2.0, ph / 2.0);
    painter.scale(scale, scale);
    painter.translate(-bounds.center());
    schematic::SymbolRenderer::paintSymbol(&painter, m_previewSymbol, palette(), false, false);

    m_previewLabel->setText(QString());
    m_previewLabel->setPixmap(pm);
}

bool SubcktWizardDialog::saveSymbolToPath(const QString &filePath) {
    QString err;
    if (!m_previewSymbol.saveToFile(filePath, &err)) {
        QMessageBox::warning(this, tr("Save Symbol Failed"), err);
        return false;
    }
    m_savedPath = filePath;
    emit symbolSaved(filePath, m_previewSymbol.id);
    QMessageBox::information(this, tr("Symbol Saved"),
                             tr("Saved symbol '%1' to:\n%2").arg(m_previewSymbol.name, filePath));
    return true;
}

void SubcktWizardDialog::saveToUserLibrary() {
    QDir().mkpath(m_defaultSaveDir);
    const QString path = QDir(m_defaultSaveDir).filePath(sanitizeFileName(m_previewSymbol.id));
    if (saveSymbolToPath(path)) {
        accept();
    }
}

void SubcktWizardDialog::saveAsFile() {
    QDir().mkpath(m_defaultSaveDir);
    const QString suggested = QDir(m_defaultSaveDir).filePath(sanitizeFileName(m_previewSymbol.id));
    QString path = QFileDialog::getSaveFileName(
        this, tr("Save Symbol As"), suggested,
        tr("Qucs-SE Symbol (*.sym.json);;All Files (*)"));
    if (path.isEmpty()) {
        return;
    }
    if (!path.endsWith(QStringLiteral(".sym.json"), Qt::CaseInsensitive)) {
        path += QStringLiteral(".sym.json");
    }
    if (saveSymbolToPath(path)) {
        accept();
    }
}

void SubcktWizardDialog::openInSymbolEditor() {
    m_openInEditor = true;
    accept();
}

} // namespace qucsse::app
