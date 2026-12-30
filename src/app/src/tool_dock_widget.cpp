#include "tool_dock_widget.h"

#include "app_theme.h"

#include <QApplication>
#include <QCloseEvent>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QPushButton>
#include <QScreen>
#include <QStyle>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

namespace qucsse::app {

ToolDockWidget::ToolDockWidget(const QString &title, QWidget *parent)
    : QDockWidget(title, parent) {
    // Disable native QDockWidget floating so Qt never enters the Wayland floating-drag state
    // (which can SIGSEGV inside QDockWidget::event when reparented mid-drag).
    setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetMovable);
    setupCustomTitleBar();

    connect(this, &QWidget::windowTitleChanged, this, [this](const QString &newTitle) {
        if (m_titleLabel) {
            m_titleLabel->setText(newTitle);
        }
        if (m_floatingWindow) {
            m_floatingWindow->setWindowTitle(QStringLiteral("%1 — Qucs-SE").arg(newTitle));
        }
    });

    // Keep View menu toggle action working cleanly whether docked or popped out
    connect(toggleViewAction(), &QAction::triggered, this, [this](bool checked) {
        if (m_poppedOut && !checked) {
            dockBack(false);
        } else if (m_poppedOut && checked) {
            showPanel();
        }
    });
}

ToolDockWidget::~ToolDockWidget() {
    if (m_floatingWindow) {
        m_floatingWindow->removeEventFilter(this);
        delete m_floatingWindow;
        m_floatingWindow = nullptr;
    }
}

void ToolDockWidget::setupCustomTitleBar() {
    m_titleBar = new QWidget(this);
    m_titleBar->setAutoFillBackground(true);
    m_titleBar->installEventFilter(this);

    auto *lay = new QHBoxLayout(m_titleBar);
    lay->setContentsMargins(8, 2, 4, 2);
    lay->setSpacing(4);

    m_titleLabel = new QLabel(windowTitle(), m_titleBar);
    QFont f = m_titleLabel->font();
    f.setBold(true);
    m_titleLabel->setFont(f);
    m_titleLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_titleLabel->setMinimumWidth(0);

    auto *popOutBtn = new QToolButton(m_titleBar);
    popOutBtn->setAutoRaise(true);
    popOutBtn->setIcon(AppTheme::icon(QStringLiteral("window-new")));
    popOutBtn->setIconSize(QSize(14, 14));
    popOutBtn->setToolTip(tr("Pop out into a separate window"));
    connect(popOutBtn, &QToolButton::clicked, this, &ToolDockWidget::popOut);

    auto *closeBtn = new QToolButton(m_titleBar);
    closeBtn->setAutoRaise(true);
    closeBtn->setIcon(AppTheme::icon(QStringLiteral("window-close")));
    closeBtn->setIconSize(QSize(14, 14));
    closeBtn->setToolTip(tr("Hide panel"));
    connect(closeBtn, &QToolButton::clicked, this, &QDockWidget::close);

    lay->addWidget(m_titleLabel, 1);
    lay->addWidget(popOutBtn);
    lay->addWidget(closeBtn);

    setTitleBarWidget(m_titleBar);
}

void ToolDockWidget::setPanelWidget(QWidget *widget) {
    m_panelWidget = widget;
    setWidget(widget);
}

bool ToolDockWidget::isPoppedOut() const {
    return m_poppedOut;
}

void ToolDockWidget::ensureFloatingWindow() {
    if (m_floatingWindow) {
        return;
    }

    m_floatingWindow = new QWidget(nullptr, Qt::Window);
    m_floatingWindow->setWindowTitle(QStringLiteral("%1 — Qucs-SE").arg(windowTitle()));
    m_floatingWindow->resize(760, 520);
    m_floatingWindow->installEventFilter(this);

    auto *rootLay = new QVBoxLayout(m_floatingWindow);
    rootLay->setContentsMargins(0, 0, 0, 0);
    rootLay->setSpacing(0);

    auto *headerBar = new QWidget(m_floatingWindow);
    auto *headerLay = new QHBoxLayout(headerBar);
    headerLay->setContentsMargins(8, 4, 8, 4);

    auto *titleLbl = new QLabel(windowTitle(), headerBar);
    QFont f = titleLbl->font();
    f.setBold(true);
    titleLbl->setFont(f);

    auto *dockBackBtn = new QPushButton(AppTheme::icon(QStringLiteral("window-restore")),
                                        tr("Dock Back"), headerBar);
    dockBackBtn->setToolTip(tr("Return this panel to the main window"));
    connect(dockBackBtn, &QPushButton::clicked, this, [this]() { dockBack(true); });

    headerLay->addWidget(titleLbl);
    headerLay->addStretch(1);
    headerLay->addWidget(dockBackBtn);
    rootLay->addWidget(headerBar);

    m_floatingBody = new QWidget(m_floatingWindow);
    auto *bodyLay = new QVBoxLayout(m_floatingBody);
    bodyLay->setContentsMargins(0, 0, 0, 0);
    bodyLay->setSpacing(0);
    rootLay->addWidget(m_floatingBody, 1);
}

void ToolDockWidget::popOut() {
    if (m_poppedOut || m_transitioning || !m_panelWidget) {
        return;
    }
    m_transitioning = true;

    while (QApplication::overrideCursor()) {
        QApplication::restoreOverrideCursor();
    }
    if (QWidget *grabber = QWidget::mouseGrabber()) {
        grabber->releaseMouse();
    }
    unsetCursor();

    // Clamp popped-out window size cleanly so wide bottom docks don't spawn oversized windows
    QSize maxReasonable(960, 680);
    if (const QScreen *scr = screen() ? screen() : QApplication::primaryScreen()) {
        const QSize avail = scr->availableGeometry().size();
        maxReasonable = QSize(qMin(960, static_cast<int>(avail.width() * 0.78)),
                              qMin(680, static_cast<int>(avail.height() * 0.78)));
    }
    const QSize preferredSize = size().expandedTo(QSize(640, 440)).boundedTo(maxReasonable);

    setWidget(nullptr);
    hide();

    ensureFloatingWindow();
    m_panelWidget->setParent(m_floatingBody);
    m_floatingBody->layout()->addWidget(m_panelWidget);
    m_panelWidget->show();

    // Reset any stale native maximized window state before applying normal geometry so Windows
    // always sends a clean WM_SIZE and resizes the Qt backing store to the full maximized area.
    m_floatingWindow->setWindowState(Qt::WindowNoState);
    m_floatingWindow->resize(preferredSize);
    if (m_wasFloatingMaximized) {
        m_floatingWindow->showMaximized();
    } else {
        m_floatingWindow->showNormal();
    }
    m_floatingWindow->raise();
    m_floatingWindow->activateWindow();

    QPointer<QWidget> winPtr(m_floatingWindow);
    QPointer<QWidget> bodyPtr(m_floatingBody);
    QTimer::singleShot(0, this, [winPtr, bodyPtr]() {
        if (!winPtr) {
            return;
        }
        if (winPtr->layout()) {
            winPtr->layout()->invalidate();
            winPtr->layout()->activate();
        }
        if (bodyPtr) {
            bodyPtr->updateGeometry();
        }
        winPtr->update();
    });

    m_poppedOut = true;
    toggleViewAction()->setChecked(true);
    m_transitioning = false;
}

void ToolDockWidget::dockBack(bool showDocked) {
    if (!m_poppedOut || m_transitioning) {
        return;
    }
    m_transitioning = true;

    if (m_floatingWindow) {
        m_wasFloatingMaximized = m_floatingWindow->isMaximized();
        if (m_wasFloatingMaximized) {
            m_floatingWindow->setWindowState(Qt::WindowNoState);
        }
        m_floatingWindow->hide();
    }
    if (m_panelWidget && m_floatingBody && m_floatingBody->layout()) {
        m_floatingBody->layout()->removeWidget(m_panelWidget);
        m_panelWidget->setParent(this);
        setWidget(m_panelWidget);
        m_panelWidget->show();
    }

    m_poppedOut = false;
    if (showDocked) {
        show();
        raise();
    } else {
        hide();
    }
    toggleViewAction()->setChecked(showDocked);
    m_transitioning = false;
}

void ToolDockWidget::showPanel() {
    if (m_poppedOut && m_floatingWindow) {
        m_floatingWindow->show();
        m_floatingWindow->raise();
        m_floatingWindow->activateWindow();
    } else {
        show();
        raise();
    }
}

void ToolDockWidget::closePoppedOutWindow() {
    if (m_poppedOut) {
        dockBack(false);
    }
    if (m_floatingWindow) {
        m_floatingWindow->close();
    }
}

bool ToolDockWidget::eventFilter(QObject *watched, QEvent *event) {
    if (watched == m_titleBar && event->type() == QEvent::MouseButtonDblClick) {
        QTimer::singleShot(0, this, &ToolDockWidget::popOut);
        return true;
    }
    if (watched == m_floatingWindow) {
        if (event->type() == QEvent::Close) {
            event->ignore();
            dockBack(false);
            return true;
        }
        if (event->type() == QEvent::WindowStateChange) {
            while (QApplication::overrideCursor()) {
                QApplication::restoreOverrideCursor();
            }
            m_floatingWindow->unsetCursor();
            if (m_floatingWindow->layout()) {
                m_floatingWindow->layout()->invalidate();
                m_floatingWindow->layout()->activate();
            }
            m_floatingWindow->update();
        }
    }
    return QDockWidget::eventFilter(watched, event);
}

} // namespace qucsse::app
