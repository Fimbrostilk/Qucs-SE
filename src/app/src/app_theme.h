#pragma once

#include <QColor>
#include <QFont>
#include <QIcon>
#include <QList>
#include <QPalette>
#include <QString>

class QWidget;

namespace qucsse::app {

struct UiThemeInfo {
    QString id;
    QString displayName;
    bool isDark = true;
};

class AppTheme {
public:
    static void captureSystemDefaults();

    static QString defaultThemeId();
    static QString defaultFontFamily();
    static int defaultFontSize();

    static QList<UiThemeInfo> availableThemes();
    static QString normalizeThemeId(const QString &themeId);
    static QPalette paletteForTheme(const QString &themeId);
    static bool isDarkTheme(const QString &themeId);

    static QString resolveFontFamily(const QString &requestedFamily);
    static QFont buildFont(const QString &family, int pointSize);

    static void applyTheme(const QString &themeId);
    static void applyFont(const QString &family, int pointSize);

    static QString currentThemeId();
    static QString currentFontFamily();
    static int currentFontSize();

    // Dynamic icon rendered with the active application font (Nerd Font glyphs when
    // available, e.g. 0xProto Nerd Font, falling back to OS theme or clean Unicode glyphs).
    static QIcon icon(const QString &name, const QString &fallbackName = QString());

    // Applies AppTheme::icon() to any QAction or QAbstractButton in subtree that sets
    // the dynamic property "qucsse_icon_name".
    static void applyIconsToSubtree(QWidget *root);
};

} // namespace qucsse::app
