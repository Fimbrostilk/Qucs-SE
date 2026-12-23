#include "fallback_text_editor_host.h"

#include <QFile>
#include <QFontDatabase>
#include <QPlainTextEdit>
#include <QTextDocument>
#include <QTextStream>

namespace qucsse::integrations {

FallbackTextEditorHost::FallbackTextEditorHost(QWidget *parentWidget, QObject *parent)
    : ITextEditorHost(parent), m_editor(new QPlainTextEdit(parentWidget)) {
    m_editor->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_editor->setLineWrapMode(QPlainTextEdit::NoWrap);

    connect(m_editor->document(), &QTextDocument::modificationChanged, this,
            &ITextEditorHost::modifiedChanged);
    connect(m_editor, &QPlainTextEdit::textChanged, this, [this]() {
        if (!m_settingText) {
            emit textChanged();
        }
    });
}

QWidget *FallbackTextEditorHost::widget() {
    return m_editor;
}

QString FallbackTextEditorHost::backendName() const {
    return QStringLiteral("Qt PlainTextEdit (Portable)");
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
}

bool FallbackTextEditorHost::openFile(const QString &filePath) {
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return false;
    }

    QTextStream in(&file);
    m_editor->setPlainText(in.readAll());
    m_editor->document()->setModified(false);
    m_currentFilePath = filePath;
    emit filePathChanged(m_currentFilePath);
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
    return true;
}

QString FallbackTextEditorHost::currentFilePath() const {
    return m_currentFilePath;
}

void FallbackTextEditorHost::setHighlightingMode(const QString & /*mode*/) {
    // Portable fallback does not apply KTextEditor syntax definitions yet.
}

} // namespace qucsse::integrations
