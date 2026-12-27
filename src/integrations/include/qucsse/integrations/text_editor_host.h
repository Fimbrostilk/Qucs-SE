#pragma once

#include <QObject>
#include <QString>

class QWidget;

namespace qucsse::integrations {

class ITextEditorHost : public QObject {
    Q_OBJECT

public:
    explicit ITextEditorHost(QObject *parent = nullptr) : QObject(parent) {}
    ~ITextEditorHost() override = default;

    virtual QWidget *widget() = 0;
    virtual QString backendName() const = 0;

    virtual QString text() const = 0;
    virtual void setText(const QString &content) = 0;

    virtual bool openFile(const QString &filePath) = 0;
    virtual bool save() = 0;
    virtual bool saveAs(const QString &filePath) = 0;
    virtual QString currentFilePath() const = 0;

    virtual void setHighlightingMode(const QString &mode) = 0;

    virtual bool supportsViMode() const { return false; }
    virtual bool viModeEnabled() const { return false; }
    virtual void setViModeEnabled(bool enabled) { Q_UNUSED(enabled); }

    virtual bool supportsNativeSettingsDialog() const { return false; }
    virtual void openNativeSettingsDialog(QWidget *parent) { Q_UNUSED(parent); }

signals:
    void filePathChanged(const QString &filePath);
    void modifiedChanged(bool modified);
    void textChanged();
    void editorConfigChanged();
};

// Backend selection: "auto" (Kate if compiled & available, else built-in),
// "builtin" (always built-in Kate-style Qt 6 editor), or "kate" (prefer KF6::TextEditor).
bool isKateEditorBackendAvailable();
QString preferredTextEditorBackend();
void setPreferredTextEditorBackend(const QString &backendId);

ITextEditorHost *createTextEditorHost(QWidget *parentWidget, QObject *parent = nullptr);

} // namespace qucsse::integrations
