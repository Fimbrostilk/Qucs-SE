#pragma once

#include <QDockWidget>
#include <QPointer>

class QCloseEvent;
class QLabel;
class QWidget;

namespace qucsse::app {

// Wayland-safe QDockWidget wrapper:
// Disables Qt's native QDockWidget floating drag state (which causes SIGSEGV and cursor/grab
// freezes on Qt 6 Wayland) and provides a clean title bar with a Pop-Out button that moves the
// inner content widget into a genuine parentless Qt::Window.
class ToolDockWidget : public QDockWidget {
    Q_OBJECT

public:
    explicit ToolDockWidget(const QString &title, QWidget *parent = nullptr);
    ~ToolDockWidget() override;

    void setPanelWidget(QWidget *widget);
    QWidget *panelWidget() const { return m_panelWidget; }

    bool isPoppedOut() const;
    void popOut();
    void dockBack(bool showDocked = true);
    void showPanel();
    void closePoppedOutWindow();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void setupCustomTitleBar();
    void ensureFloatingWindow();

    QPointer<QWidget> m_panelWidget;
    QWidget *m_titleBar = nullptr;
    QLabel *m_titleLabel = nullptr;
    QWidget *m_floatingWindow = nullptr;
    QWidget *m_floatingBody = nullptr;
    bool m_poppedOut = false;
    bool m_transitioning = false;
    bool m_wasFloatingMaximized = false;
};

} // namespace qucsse::app
