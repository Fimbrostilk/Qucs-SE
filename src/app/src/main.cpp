#include "main_window.h"

#include "qucsse/core/version.h"

#include <QApplication>
#include <QIcon>

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);

    QApplication::setApplicationName(qucsse::core::applicationName());
    QApplication::setApplicationVersion(qucsse::core::applicationVersion());
    QApplication::setOrganizationName(QStringLiteral("Qucs-SE"));

    if (QIcon::themeName().isEmpty()) {
        QIcon::setFallbackThemeName(QStringLiteral("breeze"));
    }

    qucsse::app::MainWindow window;
    window.show();

    return app.exec();
}
