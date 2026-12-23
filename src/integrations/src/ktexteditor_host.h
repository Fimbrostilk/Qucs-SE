#pragma once

#include "qucsse/integrations/text_editor_host.h"

namespace KTextEditor {
class Document;
class View;
} // namespace KTextEditor

namespace qucsse::integrations {

class KTextEditorHost final : public ITextEditorHost {
    Q_OBJECT

public:
    static KTextEditorHost *tryCreate(QWidget *parentWidget, QObject *parent = nullptr);

    QWidget *widget() override;
    QString backendName() const override;

    QString text() const override;
    void setText(const QString &content) override;

    bool openFile(const QString &filePath) override;
    bool save() override;
    bool saveAs(const QString &filePath) override;
    QString currentFilePath() const override;

    void setHighlightingMode(const QString &mode) override;

    bool supportsViMode() const override;
    bool viModeEnabled() const override;
    void setViModeEnabled(bool enabled) override;

    bool supportsNativeSettingsDialog() const override;
    void openNativeSettingsDialog(QWidget *parent) override;

private:
    KTextEditorHost(KTextEditor::Document *document, KTextEditor::View *view, QObject *parent);

    KTextEditor::Document *m_document = nullptr;
    KTextEditor::View *m_view = nullptr;
    bool m_settingText = false;
};

} // namespace qucsse::integrations
