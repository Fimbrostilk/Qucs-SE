#pragma once

#include "qucsse/integrations/text_editor_host.h"

class QPlainTextEdit;

namespace qucsse::integrations {

class FallbackTextEditorHost final : public ITextEditorHost {
    Q_OBJECT

public:
    explicit FallbackTextEditorHost(QWidget *parentWidget, QObject *parent = nullptr);

    QWidget *widget() override;
    QString backendName() const override;

    QString text() const override;
    void setText(const QString &content) override;

    bool openFile(const QString &filePath) override;
    bool save() override;
    bool saveAs(const QString &filePath) override;
    QString currentFilePath() const override;

    void setHighlightingMode(const QString &mode) override;

private:
    QPlainTextEdit *m_editor = nullptr;
    QString m_currentFilePath;
    bool m_settingText = false;
};

} // namespace qucsse::integrations
