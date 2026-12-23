#include "ktexteditor_host.h"

#include <KTextEditor/Document>
#include <KTextEditor/Editor>
#include <KTextEditor/View>

#include <QUrl>

namespace qucsse::integrations {

KTextEditorHost *KTextEditorHost::tryCreate(QWidget *parentWidget, QObject *parent) {
    KTextEditor::Editor *editor = KTextEditor::Editor::instance();
    if (!editor) {
        return nullptr;
    }

    KTextEditor::Document *doc = editor->createDocument(parent);
    if (!doc) {
        return nullptr;
    }

    KTextEditor::View *view = doc->createView(parentWidget);
    if (!view) {
        doc->deleteLater();
        return nullptr;
    }

    return new KTextEditorHost(doc, view, parent);
}

KTextEditorHost::KTextEditorHost(KTextEditor::Document *document,
                                 KTextEditor::View *view,
                                 QObject *parent)
    : ITextEditorHost(parent), m_document(document), m_view(view) {
    m_document->setParent(this);

    connect(m_document, &KTextEditor::Document::documentUrlChanged, this,
            [this](KTextEditor::Document *doc) { emit filePathChanged(doc->url().toLocalFile()); });

    connect(m_document, &KTextEditor::Document::modifiedChanged, this,
            [this](KTextEditor::Document *doc) { emit modifiedChanged(doc->isModified()); });

    connect(m_document, &KTextEditor::Document::textChanged, this,
            [this](KTextEditor::Document *) {
                if (!m_settingText) {
                    emit textChanged();
                }
            });

    if (auto *editor = KTextEditor::Editor::instance()) {
        connect(editor, &KTextEditor::Editor::configChanged, this,
                [this](KTextEditor::Editor *) { emit editorConfigChanged(); });
    }
}

QWidget *KTextEditorHost::widget() {
    return m_view;
}

QString KTextEditorHost::backendName() const {
    return QStringLiteral("KDE Kate (KF6::TextEditor)");
}

QString KTextEditorHost::text() const {
    return m_document->text();
}

void KTextEditorHost::setText(const QString &content) {
    if (m_document->text() == content) {
        return;
    }
    m_settingText = true;
    m_document->setText(content);
    m_document->setModified(false);
    m_settingText = false;
}

bool KTextEditorHost::openFile(const QString &filePath) {
    return m_document->openUrl(QUrl::fromLocalFile(filePath));
}

bool KTextEditorHost::save() {
    if (m_document->url().isEmpty()) {
        return false;
    }
    return m_document->documentSave();
}

bool KTextEditorHost::saveAs(const QString &filePath) {
    return m_document->saveAs(QUrl::fromLocalFile(filePath));
}

QString KTextEditorHost::currentFilePath() const {
    return m_document->url().toLocalFile();
}

void KTextEditorHost::setHighlightingMode(const QString &mode) {
    if (!mode.isEmpty()) {
        m_document->setHighlightingMode(mode);
    }
}

bool KTextEditorHost::supportsViMode() const {
    return true;
}

bool KTextEditorHost::viModeEnabled() const {
    return m_view && m_view->viewInputMode() == KTextEditor::View::ViInputMode;
}

void KTextEditorHost::setViModeEnabled(bool enabled) {
    if (!m_view) {
        return;
    }
    m_view->setViewInputMode(enabled ? KTextEditor::View::ViInputMode
                                     : KTextEditor::View::NormalInputMode);
}

bool KTextEditorHost::supportsNativeSettingsDialog() const {
    return KTextEditor::Editor::instance() != nullptr;
}

void KTextEditorHost::openNativeSettingsDialog(QWidget *parent) {
    if (auto *editor = KTextEditor::Editor::instance()) {
        editor->configDialog(parent);
    }
}

} // namespace qucsse::integrations
