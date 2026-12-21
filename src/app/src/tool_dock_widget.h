#pragma once

#include <QDockWidget>
#include <QPointer>

class QCloseEvent;
class QWidget;

namespace qucsse::app {

// Wayland-safe QDockWidget wrapper:
// When detached/floated, moves its inner content widget into a genuine parentless Qt::Window
// so KWin/Wayland can maximize, tile, and resize it natively without QDockWidget cursor/grab freezes.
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
    void ensureFloatingWindow();

    QPointer<QWidget> m_panelWidget;
    QWidget *m_floatingWindow = nullptr;
    QWidget *m_floatingBody = nullptr;
    bool m_poppedOut = false;
    bool m_transitioning = false;
};

} // namespace qucsse::app
