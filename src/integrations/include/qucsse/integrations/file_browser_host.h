#pragma once

#include <QObject>
#include <QString>

class QWidget;

namespace qucsse::integrations {

class IFileBrowserHost : public QObject {
    Q_OBJECT

public:
    explicit IFileBrowserHost(QObject *parent = nullptr) : QObject(parent) {}
    ~IFileBrowserHost() override = default;

    virtual QWidget *widget() = 0;
    virtual QString backendName() const = 0;

    virtual QString rootDirectory() const = 0;
    virtual void setRootDirectory(const QString &dirPath) = 0;

    virtual void revealInSystemFileManager(const QString &path) = 0;

signals:
    void fileActivated(const QString &filePath);
    void directoryChanged(const QString &dirPath);
};

IFileBrowserHost *createFileBrowserHost(QWidget *parentWidget, QObject *parent = nullptr);

} // namespace qucsse::integrations
