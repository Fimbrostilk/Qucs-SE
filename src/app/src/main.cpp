#include "app_theme.h"
#include "main_window.h"

#include "qucsse/core/version.h"
#include "qucsse/integrations/text_editor_host.h"

#include <QApplication>
#include <QIcon>
#include <QImage>
#include <QLibraryInfo>
#include <QLocale>
#include <QPainter>
#include <QPixmap>
#include <QSettings>
#include <QTranslator>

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

    // Load interface translation (English default, Spanish supported via embedded Qt .qm)
    const QString langPref =
        QSettings().value(QStringLiteral("ui/language"), QStringLiteral("system")).toString().trimmed().toLower();
    bool useSpanish = (langPref == QStringLiteral("es"));
    if (langPref.isEmpty() || langPref == QStringLiteral("system")) {
        const QLocale sysLoc = QLocale::system();
        if (sysLoc.language() == QLocale::Spanish ||
            sysLoc.name().startsWith(QStringLiteral("es"), Qt::CaseInsensitive)) {
            useSpanish = true;
        } else {
            for (const QString &uiLang : sysLoc.uiLanguages()) {
                if (uiLang.startsWith(QStringLiteral("es"), Qt::CaseInsensitive)) {
                    useSpanish = true;
                    break;
                }
                if (uiLang.startsWith(QStringLiteral("en"), Qt::CaseInsensitive)) {
                    break;
                }
            }
        }
    }

    QTranslator qtTranslator;
    QTranslator appTranslator;
    if (useSpanish) {
        if (qtTranslator.load(QStringLiteral("qtbase_es"),
                              QLibraryInfo::path(QLibraryInfo::TranslationsPath))) {
            app.installTranslator(&qtTranslator);
        }
        if (appTranslator.load(QStringLiteral(":/i18n/qucs-se_es.qm"))) {
            app.installTranslator(&appTranslator);
        }
    }

    if (QIcon::themeName().isEmpty()) {
        QIcon::setFallbackThemeName(QStringLiteral("breeze"));
    }

    // Apply KDE Plasma Breeze Dark (default) or saved UI theme + global 0xProto font
    qucsse::app::AppTheme::captureSystemDefaults();
    {
        QSettings themeSettings;
        const QString uiTheme =
            themeSettings.value(QStringLiteral("appearance/uiTheme"),
                                qucsse::app::AppTheme::defaultThemeId())
                .toString();
        const QString fontFamily =
            themeSettings.value(QStringLiteral("appearance/fontFamily"),
                                qucsse::app::AppTheme::defaultFontFamily())
                .toString();
        const int fontSize =
            themeSettings.value(QStringLiteral("appearance/fontSize"),
                                qucsse::app::AppTheme::defaultFontSize())
                .toInt();
        const QString editorBackend =
            themeSettings.value(QStringLiteral("editor/backend"), QStringLiteral("auto"))
                .toString();
        qucsse::integrations::setPreferredTextEditorBackend(editorBackend);
        qucsse::app::AppTheme::applyTheme(uiTheme);
        qucsse::app::AppTheme::applyFont(fontFamily, fontSize);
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
