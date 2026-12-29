#include "kio_file_browser_host.h"

#include <KDirOperator>
#include <KFile>
#include <KFileItem>
#include <KIO/OpenFileManagerWindowJob>

#include <QAction>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QToolBar>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>

namespace qucsse::integrations {

KioFileBrowserHost::KioFileBrowserHost(QWidget *parentWidget, QObject *parent)
    : IFileBrowserHost(parent), m_container(new QWidget(parentWidget)),
      m_dirOperator(new KDirOperator(QUrl::fromLocalFile(QDir::currentPath()), m_container)) {
    auto *layout = new QVBoxLayout(m_container);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_dirOperator->setViewMode(KFile::DetailTree);

    auto *toolbar = new QToolBar(m_container);
    toolbar->setIconSize(QSize(16, 16));

    if (auto *backAct = m_dirOperator->action(KDirOperator::Back)) {
        toolbar->addAction(backAct);
    }
    if (auto *fwdAct = m_dirOperator->action(KDirOperator::Forward)) {
        toolbar->addAction(fwdAct);
    }
    if (auto *upAct = m_dirOperator->action(KDirOperator::Up)) {
        toolbar->addAction(upAct);
    }
    if (auto *reloadAct = m_dirOperator->action(KDirOperator::Reload)) {
        toolbar->addAction(reloadAct);
    }

    toolbar->addSeparator();
    auto *openFileManagerAct = toolbar->addAction(
        QIcon::fromTheme(QStringLiteral("system-file-manager")), tr("Open in File Manager"));
    openFileManagerAct->setProperty("qucsse_icon_name", QStringLiteral("system-file-manager"));
    openFileManagerAct->setToolTip(tr("Open or highlight current selection in File Manager"));
    connect(openFileManagerAct, &QAction::triggered, this, [this]() {
        const KFileItemList selected = m_dirOperator->selectedItems();
        if (!selected.isEmpty() && selected.first().isLocalFile()) {
            revealInSystemFileManager(selected.first().localPath());
        } else {
            revealInSystemFileManager(rootDirectory());
        }
    });

    connect(m_dirOperator, &KDirOperator::fileSelected, this, [this](const KFileItem &item) {
        if (item.isLocalFile() && !item.isDir()) {
            emit fileActivated(item.localPath());
        }
    });

    connect(m_dirOperator, &KDirOperator::urlEntered, this,
            [this](const QUrl &url) { emit directoryChanged(url.toLocalFile()); });

    layout->addWidget(toolbar);
    layout->addWidget(m_dirOperator, 1);
}

QWidget *KioFileBrowserHost::widget() {
    return m_container;
}

QString KioFileBrowserHost::backendName() const {
    return QStringLiteral("KDE KIO / Dolphin (KF6::KIO)");
}

QString KioFileBrowserHost::rootDirectory() const {
    return m_dirOperator->url().toLocalFile();
}

void KioFileBrowserHost::setRootDirectory(const QString &dirPath) {
    QDir dir(dirPath);
    if (!dir.exists()) {
        return;
    }
    m_dirOperator->setUrl(QUrl::fromLocalFile(dir.absolutePath()), true);
}

void KioFileBrowserHost::revealInSystemFileManager(const QString &path) {
    QFileInfo fi(path);
    if (!fi.exists()) {
        return;
    }
    KIO::highlightInFileManager({QUrl::fromLocalFile(fi.absoluteFilePath())});
}

} // namespace qucsse::integrations
