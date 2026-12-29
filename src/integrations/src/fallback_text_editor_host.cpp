#include "fallback_text_editor_host.h"

#include "editor_shared_helpers.h"
#include "fallback_syntax_highlight_service.h"
#include "portable_code_editor.h"

#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QShortcut>
#include <QSpinBox>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextStream>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace qucsse::integrations {

FallbackTextEditorHost::FallbackTextEditorHost(QWidget *parentWidget, QObject *parent)
    : ITextEditorHost(parent), m_container(new QWidget(parentWidget)) {
    auto *root = new QVBoxLayout(m_container);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // -------------------------------------------------------------------------
    // Collapsible Inline Find & Replace Bar (Ctrl+F / Ctrl+H)
    // -------------------------------------------------------------------------
    m_findBar = new QWidget(m_container);
    m_findBar->setVisible(false);
    auto *findOuter = new QVBoxLayout(m_findBar);
    findOuter->setContentsMargins(4, 3, 4, 3);
    findOuter->setSpacing(3);

    auto *findRow = new QHBoxLayout();
    findRow->setSpacing(4);
    m_findEdit = new QLineEdit(m_findBar);
    m_findEdit->setPlaceholderText(tr("Find..."));
    connect(m_findEdit, &QLineEdit::textChanged, this, [this]() {
        m_lastSearchPattern = m_findEdit->text();
        updateFindHighlights();
    });
    connect(m_findEdit, &QLineEdit::returnPressed, this, [this]() { findMatch(true); });

    m_matchCountLabel = new QLabel(QStringLiteral("0/0"), m_findBar);
    m_matchCountLabel->setMinimumWidth(42);
    m_matchCountLabel->setAlignment(Qt::AlignCenter);

    auto *prevBtn = new QToolButton(m_findBar);
    prevBtn->setIcon(QIcon::fromTheme(QStringLiteral("go-up")));
    prevBtn->setProperty("qucsse_icon_name", QStringLiteral("go-up"));
    prevBtn->setToolTip(tr("Previous match"));
    connect(prevBtn, &QToolButton::clicked, this, [this]() { findMatch(false); });

    auto *nextBtn = new QToolButton(m_findBar);
    nextBtn->setIcon(QIcon::fromTheme(QStringLiteral("go-down")));
    nextBtn->setProperty("qucsse_icon_name", QStringLiteral("go-down"));
    nextBtn->setToolTip(tr("Next match"));
    connect(nextBtn, &QToolButton::clicked, this, [this]() { findMatch(true); });

    m_caseBtn = new QToolButton(m_findBar);
    m_caseBtn->setText(QStringLiteral("Aa"));
    m_caseBtn->setCheckable(true);
    m_caseBtn->setToolTip(tr("Match case"));
    connect(m_caseBtn, &QToolButton::toggled, this,
            [this](bool) { updateFindHighlights(); });

    m_regexBtn = new QToolButton(m_findBar);
    m_regexBtn->setText(QStringLiteral(".*"));
    m_regexBtn->setCheckable(true);
    m_regexBtn->setToolTip(tr("Regular expression"));
    connect(m_regexBtn, &QToolButton::toggled, this,
            [this](bool) { updateFindHighlights(); });

    auto *closeFindBtn = new QToolButton(m_findBar);
    closeFindBtn->setIcon(QIcon::fromTheme(QStringLiteral("window-close")));
    closeFindBtn->setProperty("qucsse_icon_name", QStringLiteral("window-close"));
    closeFindBtn->setToolTip(tr("Close (Esc)"));
    connect(closeFindBtn, &QToolButton::clicked, this, &FallbackTextEditorHost::closeFindBar);

    findRow->addWidget(m_findEdit, 1);
    findRow->addWidget(m_matchCountLabel);
    findRow->addWidget(prevBtn);
    findRow->addWidget(nextBtn);
    findRow->addWidget(m_caseBtn);
    findRow->addWidget(m_regexBtn);
    findRow->addWidget(closeFindBtn);
    findOuter->addLayout(findRow);

    m_replaceRow = new QWidget(m_findBar);
    auto *repLay = new QHBoxLayout(m_replaceRow);
    repLay->setContentsMargins(0, 0, 0, 0);
    repLay->setSpacing(4);
    m_replaceEdit = new QLineEdit(m_replaceRow);
    m_replaceEdit->setPlaceholderText(tr("Replace with..."));
    connect(m_replaceEdit, &QLineEdit::returnPressed, this,
            &FallbackTextEditorHost::replaceCurrentMatch);
    auto *repOneBtn = new QPushButton(tr("Replace"), m_replaceRow);
    connect(repOneBtn, &QPushButton::clicked, this, &FallbackTextEditorHost::replaceCurrentMatch);
    auto *repAllBtn = new QPushButton(tr("All"), m_replaceRow);
    connect(repAllBtn, &QPushButton::clicked, this, &FallbackTextEditorHost::replaceAllMatches);
    repLay->addWidget(m_replaceEdit, 1);
    repLay->addWidget(repOneBtn);
    repLay->addWidget(repAllBtn);
    findOuter->addWidget(m_replaceRow);

    auto *escFind = new QShortcut(QKeySequence(Qt::Key_Escape), m_findBar);
    escFind->setContext(Qt::WidgetWithChildrenShortcut);
    connect(escFind, &QShortcut::activated, this, &FallbackTextEditorHost::closeFindBar);

    root->addWidget(m_findBar);

    // -------------------------------------------------------------------------
    // Core Code Editor Widget
    // -------------------------------------------------------------------------
    m_editor = new PortableCodeEditor(m_container);
    m_editor->onStateChanged = [this]() { updateStatusBar(); };
    m_editor->onFindRequested = [this](bool withReplace) { openFindBar(withReplace); };
    m_editor->onGoToLineRequested = [this]() { openGoToLineDialog(); };
    m_editor->onStatusMessage = [this](const QString &msg) {
        if (m_statusMsgLabel) {
            m_statusMsgLabel->setText(msg);
        }
    };
    m_editor->onRepeatSearch = [this](bool forward) {
        if (!m_lastSearchPattern.isEmpty()) {
            m_findEdit->setText(m_lastSearchPattern);
            findMatch(forward);
        }
    };
    m_editor->onViCommandRequested = [this](QChar prefix) {
        m_viCmdEdit->setVisible(true);
        m_viCmdEdit->setText(QString(prefix));
        m_viCmdEdit->setFocus();
        m_viCmdEdit->setCursorPosition(1);
    };
    root->addWidget(m_editor, 1);

    // -------------------------------------------------------------------------
    // Compact Kate-Style Status Bar
    // -------------------------------------------------------------------------
    m_statusBar = new QWidget(m_container);
    auto *sbLay = new QHBoxLayout(m_statusBar);
    sbLay->setContentsMargins(6, 2, 6, 2);
    sbLay->setSpacing(8);

    m_viBadge = new QLabel(m_statusBar);
    m_viBadge->setVisible(false);
    QFont bf = m_viBadge->font();
    bf.setBold(true);
    m_viBadge->setFont(bf);

    m_viCmdEdit = new QLineEdit(m_statusBar);
    m_viCmdEdit->setVisible(false);
    m_viCmdEdit->setMaximumHeight(20);
    connect(m_viCmdEdit, &QLineEdit::returnPressed, this, [this]() {
        const QString cmd = m_viCmdEdit->text();
        m_viCmdEdit->setVisible(false);
        m_editor->setFocus();
        executeViCommand(cmd);
    });
    auto *escViCmd = new QShortcut(QKeySequence(Qt::Key_Escape), m_viCmdEdit);
    escViCmd->setContext(Qt::WidgetShortcut);
    connect(escViCmd, &QShortcut::activated, this, [this]() {
        m_viCmdEdit->setVisible(false);
        m_editor->setFocus();
    });

    m_statusMsgLabel = new QLabel(m_statusBar);
    m_statusMsgLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);

    m_cursorPosBtn = new QToolButton(m_statusBar);
    m_cursorPosBtn->setAutoRaise(true);
    m_cursorPosBtn->setToolTip(tr("Go to Line (Ctrl+G)"));
    connect(m_cursorPosBtn, &QToolButton::clicked, this,
            &FallbackTextEditorHost::openGoToLineDialog);

    m_modeLabel = new QLabel(m_language, m_statusBar);
    m_indentLabel = new QLabel(m_statusBar);

    sbLay->addWidget(m_viBadge);
    sbLay->addWidget(m_viCmdEdit, 1);
    sbLay->addWidget(m_statusMsgLabel, 1);
    sbLay->addWidget(m_cursorPosBtn);
    sbLay->addWidget(m_modeLabel);
    sbLay->addWidget(m_indentLabel);
    root->addWidget(m_statusBar);

    connect(m_editor->document(), &QTextDocument::modificationChanged, this,
            &ITextEditorHost::modifiedChanged);
    connect(m_editor, &QPlainTextEdit::textChanged, this, [this]() {
        if (!m_settingText) {
            emit textChanged();
        }
        if (m_findBar->isVisible() && !m_findEdit->text().isEmpty()) {
            updateFindHighlights();
        }
    });

    PortableEditorConfigHub::instance().addListener(this, [this]() {
        applyStoredConfig();
        emit editorConfigChanged();
    });

    updateStatusBar();
}

FallbackTextEditorHost::~FallbackTextEditorHost() {
    PortableEditorConfigHub::instance().removeListener(this);
}

QWidget *FallbackTextEditorHost::widget() {
    return m_container;
}

QString FallbackTextEditorHost::backendName() const {
    return QStringLiteral("Qucs-SE Code Editor (Qt 6 Kate-Style)");
}

QString FallbackTextEditorHost::text() const {
    return m_editor->toPlainText();
}

void FallbackTextEditorHost::setText(const QString &content) {
    if (m_editor->toPlainText() == content) {
        return;
    }
    m_settingText = true;
    m_editor->setPlainText(content);
    m_editor->document()->setModified(false);
    m_settingText = false;
    updateStatusBar();
}

bool FallbackTextEditorHost::openFile(const QString &filePath) {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return false;
    }

    QTextStream in(&file);
    m_settingText = true;
    m_editor->setPlainText(in.readAll());
    m_editor->document()->setModified(false);
    m_settingText = false;
    m_currentFilePath = filePath;

    if (filePath.endsWith(QStringLiteral(".py"), Qt::CaseInsensitive)) {
        setHighlightingMode(QStringLiteral("Python"));
    } else if (filePath.endsWith(QStringLiteral(".tex"), Qt::CaseInsensitive)) {
        setHighlightingMode(QStringLiteral("LaTeX"));
    } else if (filePath.endsWith(QStringLiteral(".md"), Qt::CaseInsensitive) ||
               filePath.endsWith(QStringLiteral(".markdown"), Qt::CaseInsensitive)) {
        setHighlightingMode(QStringLiteral("Markdown"));
    } else if (filePath.endsWith(QStringLiteral(".cir"), Qt::CaseInsensitive) ||
               filePath.endsWith(QStringLiteral(".sp"), Qt::CaseInsensitive) ||
               filePath.endsWith(QStringLiteral(".spice"), Qt::CaseInsensitive) ||
               filePath.endsWith(QStringLiteral(".net"), Qt::CaseInsensitive) ||
               filePath.endsWith(QStringLiteral(".lib"), Qt::CaseInsensitive) ||
               filePath.endsWith(QStringLiteral(".sub"), Qt::CaseInsensitive)) {
        setHighlightingMode(QStringLiteral("SPICE"));
    } else {
        setHighlightingMode(QStringLiteral("SPICE"));
    }

    emit filePathChanged(m_currentFilePath);
    updateStatusBar();
    return true;
}

bool FallbackTextEditorHost::save() {
    if (m_currentFilePath.isEmpty()) {
        return false;
    }
    return saveAs(m_currentFilePath);
}

bool FallbackTextEditorHost::saveAs(const QString &filePath) {
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
        return false;
    }

    QTextStream out(&file);
    out << m_editor->toPlainText();
    m_editor->document()->setModified(false);

    if (m_currentFilePath != filePath) {
        m_currentFilePath = filePath;
        emit filePathChanged(m_currentFilePath);
    }
    if (m_statusMsgLabel) {
        m_statusMsgLabel->setText(tr("Saved."));
    }
    return true;
}

QString FallbackTextEditorHost::currentFilePath() const {
    return m_currentFilePath;
}

void FallbackTextEditorHost::setHighlightingMode(const QString &mode) {
    m_language = FallbackSyntaxHighlightService::normalizeLanguage(mode);
    m_editor->setLanguage(m_language);
    updateStatusBar();
}

bool FallbackTextEditorHost::supportsViMode() const {
    return true;
}

bool FallbackTextEditorHost::viModeEnabled() const {
    return m_editor && m_editor->viModeEnabled();
}

void FallbackTextEditorHost::setViModeEnabled(bool enabled) {
    if (m_editor) {
        m_editor->setViModeEnabled(enabled);
        updateStatusBar();
    }
}

bool FallbackTextEditorHost::supportsNativeSettingsDialog() const {
    return true;
}

void FallbackTextEditorHost::openNativeSettingsDialog(QWidget *parent) {
    PortableEditorConfig cfg = PortableEditorConfig::load();

    QDialog dlg(parent ? parent : m_container);
    dlg.setWindowTitle(tr("Qucs-SE Code Editor Settings"));
    dlg.resize(420, 340);

    auto *lay = new QVBoxLayout(&dlg);

    auto *dispGroup = new QGroupBox(tr("Display"), &dlg);
    auto *dispLay = new QVBoxLayout(dispGroup);
    auto *lineNumsChk = new QCheckBox(tr("Show line numbers"), dispGroup);
    lineNumsChk->setChecked(cfg.showLineNumbers);
    auto *curLineChk = new QCheckBox(tr("Highlight current line"), dispGroup);
    curLineChk->setChecked(cfg.highlightCurrentLine);
    auto *bracketsChk = new QCheckBox(tr("Highlight matching brackets"), dispGroup);
    bracketsChk->setChecked(cfg.highlightMatchingBrackets);
    auto *wrapChk = new QCheckBox(tr("Word wrap long lines"), dispGroup);
    wrapChk->setChecked(cfg.wordWrap);
    auto *wsChk = new QCheckBox(tr("Show whitespace (spaces && tabs)"), dispGroup);
    wsChk->setChecked(cfg.showWhitespace);
    dispLay->addWidget(lineNumsChk);
    dispLay->addWidget(curLineChk);
    dispLay->addWidget(bracketsChk);
    dispLay->addWidget(wrapChk);
    dispLay->addWidget(wsChk);
    lay->addWidget(dispGroup);

    auto *editGroup = new QGroupBox(tr("Editing && Indentation"), &dlg);
    auto *editForm = new QFormLayout(editGroup);
    auto *tabSpin = new QSpinBox(editGroup);
    tabSpin->setRange(2, 8);
    tabSpin->setValue(cfg.tabWidth);
    tabSpin->setSuffix(tr(" spaces"));
    editForm->addRow(tr("Indent Width:"), tabSpin);

    auto *spacesChk = new QCheckBox(tr("Insert spaces instead of tabs"), editGroup);
    spacesChk->setChecked(cfg.useSpacesForTabs);
    editForm->addRow(QString(), spacesChk);

    auto *autoIndChk = new QCheckBox(tr("Auto-indent new lines"), editGroup);
    autoIndChk->setChecked(cfg.autoIndent);
    editForm->addRow(QString(), autoIndChk);

    auto *autoCompChk = new QCheckBox(tr("Enable contextual autocompletion (Ctrl+Space)"), editGroup);
    autoCompChk->setChecked(cfg.autoComplete);
    editForm->addRow(QString(), autoCompChk);
    lay->addWidget(editGroup);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(buttons);

    if (dlg.exec() != QDialog::Accepted) {
        return;
    }

    cfg.showLineNumbers = lineNumsChk->isChecked();
    cfg.highlightCurrentLine = curLineChk->isChecked();
    cfg.highlightMatchingBrackets = bracketsChk->isChecked();
    cfg.wordWrap = wrapChk->isChecked();
    cfg.showWhitespace = wsChk->isChecked();
    cfg.tabWidth = tabSpin->value();
    cfg.useSpacesForTabs = spacesChk->isChecked();
    cfg.autoIndent = autoIndChk->isChecked();
    cfg.autoComplete = autoCompChk->isChecked();
    cfg.save();

    PortableEditorConfigHub::instance().notifyConfigChanged();
}

void FallbackTextEditorHost::applyStoredConfig() {
    if (m_editor) {
        m_editor->applyConfig(PortableEditorConfig::load());
        updateStatusBar();
    }
}

void FallbackTextEditorHost::openFindBar(bool withReplace) {
    m_findBar->setVisible(true);
    m_replaceRow->setVisible(withReplace);
    const QString sel = m_editor->textCursor().selectedText();
    if (!sel.isEmpty() && !sel.contains(QChar::ParagraphSeparator)) {
        m_findEdit->setText(sel);
    }
    m_findEdit->setFocus();
    m_findEdit->selectAll();
    updateFindHighlights();
}

void FallbackTextEditorHost::closeFindBar() {
    m_findBar->setVisible(false);
    m_editor->clearSearchHighlights();
    m_editor->setFocus();
}

void FallbackTextEditorHost::openGoToLineDialog() {
    const int maxLine = std::max(1, m_editor->blockCount());
    const int curLine = m_editor->textCursor().blockNumber() + 1;
    bool ok = false;
    const int target = QInputDialog::getInt(m_container, tr("Go to Line"),
                                            tr("Line number (1–%1):").arg(maxLine), curLine, 1,
                                            maxLine, 1, &ok);
    if (!ok) {
        return;
    }
    const QTextBlock blk = m_editor->document()->findBlockByNumber(target - 1);
    if (blk.isValid()) {
        m_editor->setTextCursor(QTextCursor(blk));
        m_editor->centerCursor();
        m_editor->setFocus();
    }
}

void FallbackTextEditorHost::toggleLineComment() {
    if (m_editor) {
        m_editor->toggleLineComment();
    }
}

void FallbackTextEditorHost::updateStatusBar() {
    if (!m_editor || !m_statusBar) {
        return;
    }
    const QTextCursor c = m_editor->textCursor();
    const int ln = c.blockNumber() + 1;
    const int col = c.positionInBlock() + 1;
    m_cursorPosBtn->setText(tr("Ln %1, Col %2").arg(ln).arg(col));
    m_modeLabel->setText(m_language);

    const auto &cfg = m_editor->config();
    m_indentLabel->setText(cfg.useSpacesForTabs ? tr("Spaces: %1").arg(cfg.tabWidth)
                                                : tr("Tabs: %1").arg(cfg.tabWidth));

    if (m_editor->viModeEnabled()) {
        m_viBadge->setVisible(true);
        m_viBadge->setText(QStringLiteral(" %1 ").arg(m_editor->viModeBadgeText()));
        const QPalette pal = m_container->palette();
        QColor badgeBg = pal.color(QPalette::Highlight);
        QColor badgeFg = pal.color(QPalette::HighlightedText);
        if (m_editor->viMode() == ViMode::Insert) {
            badgeBg = QColor(QStringLiteral("#2e7d32"));
            badgeFg = QColor(QStringLiteral("#ffffff"));
        } else if (m_editor->viMode() == ViMode::Visual ||
                   m_editor->viMode() == ViMode::VisualLine) {
            badgeBg = QColor(QStringLiteral("#7b3fa0"));
            badgeFg = QColor(QStringLiteral("#ffffff"));
        }
        m_viBadge->setStyleSheet(
            QStringLiteral("QLabel { background-color: %1; color: %2; border-radius: 3px; "
                           "padding: 1px 5px; }")
                .arg(badgeBg.name(), badgeFg.name()));
    } else {
        m_viBadge->setVisible(false);
    }
}

void FallbackTextEditorHost::updateFindHighlights() {
    const QString pattern = m_findEdit->text();
    if (pattern.isEmpty()) {
        m_matchCountLabel->setText(QStringLiteral("0/0"));
        m_editor->clearSearchHighlights();
        return;
    }

    QList<QTextEdit::ExtraSelection> sels;
    QColor matchBg = m_container->palette().color(QPalette::Highlight);
    matchBg.setAlphaF(0.32);

    QTextDocument::FindFlags flags;
    if (m_caseBtn->isChecked()) {
        flags |= QTextDocument::FindCaseSensitively;
    }

    QTextCursor cur(m_editor->document());
    int total = 0;
    int activeIdx = 0;
    const int curPos = m_editor->textCursor().selectionStart();

    if (m_regexBtn->isChecked()) {
        QRegularExpression re(
            pattern, m_caseBtn->isChecked() ? QRegularExpression::NoPatternOption
                                            : QRegularExpression::CaseInsensitiveOption);
        if (!re.isValid()) {
            m_matchCountLabel->setText(tr("err"));
            m_editor->clearSearchHighlights();
            return;
        }
        while (!(cur = m_editor->document()->find(re, cur, flags)).isNull()) {
            if (cur.selectionStart() == cur.selectionEnd()) {
                if (!cur.movePosition(QTextCursor::Right)) {
                    break;
                }
                continue;
            }
            ++total;
            if (cur.selectionStart() == curPos) {
                activeIdx = total;
            }
            QTextEdit::ExtraSelection s;
            s.cursor = cur;
            s.format.setBackground(matchBg);
            sels.push_back(s);
            if (total >= 1000) {
                break;
            }
        }
    } else {
        while (!(cur = m_editor->document()->find(pattern, cur, flags)).isNull()) {
            ++total;
            if (cur.selectionStart() == curPos) {
                activeIdx = total;
            }
            QTextEdit::ExtraSelection s;
            s.cursor = cur;
            s.format.setBackground(matchBg);
            sels.push_back(s);
            if (total >= 1000) {
                break;
            }
        }
    }

    m_matchCountLabel->setText(QStringLiteral("%1/%2").arg(activeIdx).arg(total));
    m_editor->setSearchHighlights(sels);
}

bool FallbackTextEditorHost::findMatch(bool forward) {
    const QString pattern = m_findEdit->text();
    if (pattern.isEmpty()) {
        return false;
    }

    QTextDocument::FindFlags flags;
    if (!forward) {
        flags |= QTextDocument::FindBackward;
    }
    if (m_caseBtn->isChecked()) {
        flags |= QTextDocument::FindCaseSensitively;
    }

    auto runFind = [&](const QTextCursor &from) -> QTextCursor {
        if (m_regexBtn->isChecked()) {
            QRegularExpression re(
                pattern, m_caseBtn->isChecked() ? QRegularExpression::NoPatternOption
                                                : QRegularExpression::CaseInsensitiveOption);
            if (!re.isValid()) {
                return {};
            }
            return m_editor->document()->find(re, from, flags);
        }
        return m_editor->document()->find(pattern, from, flags);
    };

    QTextCursor found = runFind(m_editor->textCursor());
    if (found.isNull()) {
        QTextCursor wrap(m_editor->document());
        wrap.movePosition(forward ? QTextCursor::Start : QTextCursor::End);
        found = runFind(wrap);
    }

    if (!found.isNull()) {
        m_editor->setTextCursor(found);
        m_editor->centerCursor();
        updateFindHighlights();
        return true;
    }
    return false;
}

void FallbackTextEditorHost::replaceCurrentMatch() {
    const QString pattern = m_findEdit->text();
    if (pattern.isEmpty()) {
        return;
    }
    QTextCursor c = m_editor->textCursor();
    const Qt::CaseSensitivity cs =
        m_caseBtn->isChecked() ? Qt::CaseSensitive : Qt::CaseInsensitive;
    bool matches = false;
    if (c.hasSelection()) {
        if (m_regexBtn->isChecked()) {
            QRegularExpression re(
                pattern, m_caseBtn->isChecked() ? QRegularExpression::NoPatternOption
                                                : QRegularExpression::CaseInsensitiveOption);
            const auto m = re.match(c.selectedText());
            matches = m.hasMatch() && m.capturedLength() == c.selectedText().size();
        } else {
            matches = (c.selectedText().compare(pattern, cs) == 0);
        }
    }
    if (matches) {
        c.insertText(m_replaceEdit->text());
        m_editor->setTextCursor(c);
    }
    findMatch(true);
}

void FallbackTextEditorHost::replaceAllMatches() {
    const QString pattern = m_findEdit->text();
    if (pattern.isEmpty()) {
        return;
    }
    const QString replacement = m_replaceEdit->text();
    QTextDocument::FindFlags flags;
    if (m_caseBtn->isChecked()) {
        flags |= QTextDocument::FindCaseSensitively;
    }

    QTextCursor editCur = m_editor->textCursor();
    editCur.beginEditBlock();
    QTextCursor cur(m_editor->document());
    int count = 0;

    if (m_regexBtn->isChecked()) {
        QRegularExpression re(
            pattern, m_caseBtn->isChecked() ? QRegularExpression::NoPatternOption
                                            : QRegularExpression::CaseInsensitiveOption);
        if (re.isValid()) {
            while (!(cur = m_editor->document()->find(re, cur, flags)).isNull()) {
                if (cur.selectionStart() == cur.selectionEnd()) {
                    if (!cur.movePosition(QTextCursor::Right)) {
                        break;
                    }
                    continue;
                }
                cur.insertText(replacement);
                ++count;
            }
        }
    } else {
        while (!(cur = m_editor->document()->find(pattern, cur, flags)).isNull()) {
            cur.insertText(replacement);
            ++count;
        }
    }
    editCur.endEditBlock();
    updateFindHighlights();
    if (m_statusMsgLabel) {
        m_statusMsgLabel->setText(tr("Replaced %1 occurrence(s).").arg(count));
    }
}

void FallbackTextEditorHost::executeViCommand(const QString &rawCommand) {
    const QString trimmed = rawCommand.trimmed();
    if (trimmed.isEmpty()) {
        return;
    }

    if (trimmed.startsWith(QLatin1Char('/'))) {
        const QString pattern = trimmed.mid(1);
        if (!pattern.isEmpty()) {
            m_lastSearchPattern = pattern;
            m_findEdit->setText(pattern);
            m_regexBtn->setChecked(false);
            if (!findMatch(true) && m_statusMsgLabel) {
                m_statusMsgLabel->setText(tr("Pattern not found: %1").arg(pattern));
            }
        }
        return;
    }

    if (!trimmed.startsWith(QLatin1Char(':'))) {
        return;
    }
    const QString cmd = trimmed.mid(1).trimmed();

    bool isNum = false;
    const int lineNum = cmd.toInt(&isNum);
    if (isNum && lineNum >= 1) {
        const int clamped = std::clamp(lineNum, 1, std::max(1, m_editor->blockCount()));
        const QTextBlock blk = m_editor->document()->findBlockByNumber(clamped - 1);
        if (blk.isValid()) {
            m_editor->setTextCursor(QTextCursor(blk));
            m_editor->centerCursor();
        }
        return;
    }

    if (cmd == QStringLiteral("w") || cmd == QStringLiteral("wq")) {
        if (save()) {
            m_statusMsgLabel->setText(tr("Written: %1").arg(m_currentFilePath));
        } else {
            m_statusMsgLabel->setText(tr("Buffer has no file path (use File → Save)."));
        }
        return;
    }
    if (cmd == QStringLiteral("noh") || cmd == QStringLiteral("nohlsearch")) {
        m_editor->clearSearchHighlights();
        m_statusMsgLabel->clear();
        return;
    }
    if (cmd == QStringLiteral("set nu") || cmd == QStringLiteral("set number")) {
        auto cfg = m_editor->config();
        cfg.showLineNumbers = true;
        cfg.save();
        PortableEditorConfigHub::instance().notifyConfigChanged();
        return;
    }
    if (cmd == QStringLiteral("set nonu") || cmd == QStringLiteral("set nonumber")) {
        auto cfg = m_editor->config();
        cfg.showLineNumbers = false;
        cfg.save();
        PortableEditorConfigHub::instance().notifyConfigChanged();
        return;
    }
    if (cmd == QStringLiteral("set wrap")) {
        auto cfg = m_editor->config();
        cfg.wordWrap = true;
        cfg.save();
        PortableEditorConfigHub::instance().notifyConfigChanged();
        return;
    }
    if (cmd == QStringLiteral("set nowrap")) {
        auto cfg = m_editor->config();
        cfg.wordWrap = false;
        cfg.save();
        PortableEditorConfigHub::instance().notifyConfigChanged();
        return;
    }

    // :[%]s/old/new/[gi]
    static const QRegularExpression subRe(QStringLiteral("^(%?)s/([^/]+)/([^/]*)/([gi]*)$"));
    const auto sm = subRe.match(cmd);
    if (sm.hasMatch()) {
        const bool allLines = !sm.captured(1).isEmpty();
        const QString pattern = sm.captured(2);
        const QString replacement = sm.captured(3);
        const QString flags = sm.captured(4);
        const bool globalInLine = flags.contains(QLatin1Char('g'));
        const bool caseInsensitive = flags.contains(QLatin1Char('i'));

        QRegularExpression re(
            pattern, caseInsensitive ? QRegularExpression::CaseInsensitiveOption
                                     : QRegularExpression::NoPatternOption);
        if (!re.isValid()) {
            if (m_statusMsgLabel) {
                m_statusMsgLabel->setText(tr("Invalid regex: %1").arg(pattern));
            }
            return;
        }

        int totalCount = 0;
        QTextCursor cur = m_editor->textCursor();
        cur.beginEditBlock();
        QTextBlock firstBlk = allLines ? m_editor->document()->begin() : cur.block();
        QTextBlock lastBlk = allLines ? m_editor->document()->lastBlock() : cur.block();
        for (QTextBlock blk = firstBlk; blk.isValid(); blk = blk.next()) {
            QString line = blk.text();
            QString newLine;
            int lineReplacements = 0;
            if (globalInLine) {
                int lastIdx = 0;
                auto it = re.globalMatch(line);
                while (it.hasNext()) {
                    const auto m = it.next();
                    if (m.capturedLength() == 0) {
                        continue;
                    }
                    newLine += line.mid(lastIdx, m.capturedStart() - lastIdx);
                    newLine += replacement;
                    lastIdx = static_cast<int>(m.capturedEnd());
                    ++lineReplacements;
                }
                newLine += line.mid(lastIdx);
            } else {
                const auto m = re.match(line);
                if (m.hasMatch() && m.capturedLength() > 0) {
                    newLine = line.left(m.capturedStart()) + replacement + line.mid(m.capturedEnd());
                    lineReplacements = 1;
                }
            }
            if (lineReplacements > 0) {
                QTextCursor lc(blk);
                lc.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
                lc.insertText(newLine);
                totalCount += lineReplacements;
            }
            if (blk == lastBlk) {
                break;
            }
        }
        cur.endEditBlock();
        if (m_statusMsgLabel) {
            m_statusMsgLabel->setText(tr("Replaced %1 occurrence(s).").arg(totalCount));
        }
        return;
    }

    if (m_statusMsgLabel) {
        m_statusMsgLabel->setText(tr("Unknown command: :%1").arg(cmd));
    }
}

} // namespace qucsse::integrations
