#pragma once

#include "qucsse/integrations/file_browser_host.h"

class QFileSystemModel;
class QTreeView;
class QWidget;

namespace qucsse::integrations {

class FallbackFileBrowserHost final : public IFileBrowserHost {
    Q_OBJECT

public:
    explicit FallbackFileBrowserHost(QWidget *parentWidget, QObject *parent = nullptr);

    QWidget *widget() override;
    QString backendName() const override;

    QString rootDirectory() const override;
    void setRootDirectory(const QString &dirPath) override;

    void revealInSystemFileManager(const QString &path) override;

private:
    QWidget *m_container = nullptr;
    QFileSystemModel *m_model = nullptr;
    QTreeView *m_treeView = nullptr;
    QString m_rootDir;
};

} // namespace qucsse::integrations
