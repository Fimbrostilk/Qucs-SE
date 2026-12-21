#pragma once

#include "qucsse/integrations/file_browser_host.h"

class KDirOperator;
class QWidget;

namespace qucsse::integrations {

class KioFileBrowserHost final : public IFileBrowserHost {
    Q_OBJECT

public:
    explicit KioFileBrowserHost(QWidget *parentWidget, QObject *parent = nullptr);

    QWidget *widget() override;
    QString backendName() const override;

    QString rootDirectory() const override;
    void setRootDirectory(const QString &dirPath) override;

    void revealInSystemFileManager(const QString &path) override;

private:
    QWidget *m_container = nullptr;
    KDirOperator *m_dirOperator = nullptr;
};

} // namespace qucsse::integrations
