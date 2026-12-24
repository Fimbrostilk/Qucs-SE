#include "main_window.h"

#include "qucsse/core/version.h"

#include <QApplication>
#include <QIcon>
#include <QPainter>
#include <QPixmap>

#ifdef QUCSSE_HAVE_QT_SVG
#include <QSvgRenderer>
#endif

namespace {

QIcon buildApplicationIcon() {
    const QString svgRes = QStringLiteral(":/icons/qucs-se.svg");
#ifdef QUCSSE_HAVE_QT_SVG
    QSvgRenderer renderer(svgRes);
    if (renderer.isValid()) {
        QIcon icon;
        for (int px : {24, 32, 48, 64, 128, 256}) {
            QPixmap pm(px, px);
            pm.fill(Qt::transparent);
            QPainter painter(&pm);
            painter.setRenderHint(QPainter::Antialiasing, true);
            renderer.render(&painter, QRectF(0, 0, px, px));
            icon.addPixmap(pm);
        }
        return icon;
    }
#endif
    return QIcon(svgRes);
}

} // namespace

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);

    QApplication::setApplicationName(qucsse::core::applicationName());
    QApplication::setApplicationVersion(qucsse::core::applicationVersion());
    QApplication::setOrganizationName(QStringLiteral("Qucs-SE"));
    QApplication::setDesktopFileName(QStringLiteral("qucs-se"));

    if (QIcon::themeName().isEmpty()) {
        QIcon::setFallbackThemeName(QStringLiteral("breeze"));
    }

    const QIcon appIcon = buildApplicationIcon();
    if (!appIcon.isNull()) {
        app.setWindowIcon(appIcon);
    }

    qucsse::app::MainWindow window;
    if (!appIcon.isNull()) {
        window.setWindowIcon(appIcon);
    }
    window.show();

    return app.exec();
}
