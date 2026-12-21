#include "tool_dock_widget.h"

#include <QApplication>
#include <QCloseEvent>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

namespace qucsse::app {

ToolDockWidget::ToolDockWidget(const QString &title, QWidget *parent)
    : QDockWidget(title, parent) {
    connect(this, &QDockWidget::topLevelChanged, this, [this](bool floating) {
        if (floating && !m_transitioning && !m_poppedOut) {
            QTimer::singleShot(0, this, &ToolDockWidget::popOut);
        }
    });

    // Keep View menu toggle action working even when popped out
    connect(toggleViewAction(), &QAction::triggered, this, [this](bool checked) {
        if (m_poppedOut && !checked) {
            dockBack(false);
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
    m_floatingWindow->setWindowTitle(
        QStringLiteral("%1 — Qucs-SE").arg(windowTitle()));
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

    auto *dockBackBtn = new QPushButton(QIcon::fromTheme(QStringLiteral("window-restore")),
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

    // Release any stuck Wayland/QDockWidget drag or override cursor immediately
    while (QApplication::overrideCursor()) {
        QApplication::restoreOverrideCursor();
    }
    if (QWidget *grabber = QWidget::mouseGrabber()) {
        grabber->releaseMouse();
    }
    unsetCursor();

    const QSize preferredSize = size().expandedTo(QSize(640, 440));

    // Detach content cleanly from QDockWidget before resetting dock state
    setWidget(nullptr);
    setFloating(false);
    hide();

    ensureFloatingWindow();
    m_panelWidget->setParent(m_floatingBody);
    m_floatingBody->layout()->addWidget(m_panelWidget);
    m_panelWidget->show();

    m_floatingWindow->resize(preferredSize);
    m_floatingWindow->showNormal();
    m_floatingWindow->raise();
    m_floatingWindow->activateWindow();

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
        m_floatingWindow->hide();
    }
    if (m_panelWidget && m_floatingBody && m_floatingBody->layout()) {
        m_floatingBody->layout()->removeWidget(m_panelWidget);
        m_panelWidget->setParent(this);
        setWidget(m_panelWidget);
        m_panelWidget->show();
    }

    m_poppedOut = false;
    setFloating(false);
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
    if (watched == m_floatingWindow) {
        if (event->type() == QEvent::Close) {
            // Closing the floating window cleanly re-docks it in hidden state
            event->ignore();
            dockBack(false);
            return true;
        }
        if (event->type() == QEvent::WindowStateChange) {
            while (QApplication::overrideCursor()) {
                QApplication::restoreOverrideCursor();
            }
            m_floatingWindow->unsetCursor();
        }
    }
    return QDockWidget::eventFilter(watched, event);
}

} // namespace qucsse::app
