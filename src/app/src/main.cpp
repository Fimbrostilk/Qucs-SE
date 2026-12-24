#include "main_window.h"

#include "qucsse/core/version.h"

#include <QApplication>
#include <QIcon>
#include <QImage>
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
        // Render into explicit ARGB32_Premultiplied QImages so Wayland/KWin titlebars
        // always receive a true alpha channel (no white square backing behind rounded corners).
        for (int px : {16, 22, 24, 32, 48, 64, 128, 256}) {
            QImage img(px, px, QImage::Format_ARGB32_Premultiplied);
            img.fill(Qt::transparent);
            QPainter painter(&img);
            painter.setRenderHint(QPainter::Antialiasing, true);
            painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
            renderer.render(&painter, QRectF(0, 0, px, px));
            painter.end();
            icon.addPixmap(QPixmap::fromImage(img));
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
