#include "fallback_file_browser_host.h"

#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QHeaderView>
#include <QIcon>
#include <QToolBar>
#include <QTreeView>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>

namespace qucsse::integrations {

FallbackFileBrowserHost::FallbackFileBrowserHost(QWidget *parentWidget, QObject *parent)
    : IFileBrowserHost(parent), m_container(new QWidget(parentWidget)),
      m_model(new QFileSystemModel(this)), m_treeView(new QTreeView(m_container)) {
    auto *layout = new QVBoxLayout(m_container);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto *toolbar = new QToolBar(m_container);
    toolbar->setIconSize(QSize(16, 16));

    auto *upAction = toolbar->addAction(QIcon::fromTheme(QStringLiteral("go-up")), tr("Up"));
    upAction->setProperty("qucsse_icon_name", QStringLiteral("go-up"));
    connect(upAction, &QAction::triggered, this, [this]() {
        QDir dir(m_rootDir);
        if (dir.cdUp()) {
            setRootDirectory(dir.absolutePath());
        }
    });

    auto *openExternalAction = toolbar->addAction(
        QIcon::fromTheme(QStringLiteral("system-file-manager")), tr("Open Folder"));
    openExternalAction->setProperty("qucsse_icon_name", QStringLiteral("system-file-manager"));
    connect(openExternalAction, &QAction::triggered, this,
            [this]() { revealInSystemFileManager(m_rootDir); });

    m_treeView->setModel(m_model);
    m_treeView->setHeaderHidden(true);
    m_treeView->setAnimated(true);
    for (int col = 1; col < m_model->columnCount(); ++col) {
        m_treeView->hideColumn(col);
    }

    connect(m_treeView, &QTreeView::activated, this, [this](const QModelIndex &index) {
        const QString path = m_model->filePath(index);
        QFileInfo fi(path);
        if (fi.isFile()) {
            emit fileActivated(fi.absoluteFilePath());
        }
    });

    layout->addWidget(toolbar);
    layout->addWidget(m_treeView, 1);

    setRootDirectory(QDir::currentPath());
}

QWidget *FallbackFileBrowserHost::widget() {
    return m_container;
}

QString FallbackFileBrowserHost::backendName() const {
    return QStringLiteral("Qt FileSystemModel (Portable)");
}

QString FallbackFileBrowserHost::rootDirectory() const {
    return m_rootDir;
}

void FallbackFileBrowserHost::setRootDirectory(const QString &dirPath) {
    QDir dir(dirPath);
    if (!dir.exists()) {
        return;
    }
    m_rootDir = dir.absolutePath();
    const QModelIndex rootIndex = m_model->setRootPath(m_rootDir);
    m_treeView->setRootIndex(rootIndex);
    emit directoryChanged(m_rootDir);
}

void FallbackFileBrowserHost::revealInSystemFileManager(const QString &path) {
    QFileInfo fi(path);
    const QString targetDir = fi.isDir() ? fi.absoluteFilePath() : fi.absolutePath();
    QDesktopServices::openUrl(QUrl::fromLocalFile(targetDir));
}

} // namespace qucsse::integrations
