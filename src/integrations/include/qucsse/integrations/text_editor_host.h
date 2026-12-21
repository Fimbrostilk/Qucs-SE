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

signals:
    void filePathChanged(const QString &filePath);
    void modifiedChanged(bool modified);
};

ITextEditorHost *createTextEditorHost(QWidget *parentWidget, QObject *parent = nullptr);

} // namespace qucsse::integrations
