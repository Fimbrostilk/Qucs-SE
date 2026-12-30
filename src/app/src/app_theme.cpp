#include "app_theme.h"

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QCoreApplication>
#include <QFontComboBox>
#include <QFontDatabase>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QIconEngine>
#include <QPainter>
#include <QPainterPath>
#include <QProxyStyle>
#include <QStyle>
#include <QStyleFactory>
#include <QStyleHints>
#include <QWidget>

#include <algorithm>
#include <unordered_map>

namespace qucsse::app {

namespace {

struct ThemePaletteSpec {
    const char *id;
    const char *name;
    bool isDark;
    const char *window;
    const char *windowText;
    const char *base;
    const char *alternateBase;
    const char *toolTipBase;
    const char *toolTipText;
    const char *text;
    const char *button;
    const char *buttonText;
    const char *brightText;
    const char *link;
    const char *linkVisited;
    const char *highlight;
    const char *highlightedText;
    const char *mid;
    const char *placeholder;
    const char *disabledText;
};

constexpr ThemePaletteSpec kBuiltInThemes[] = {
    // Official KDE Plasma Breeze Dark
    {"breeze-dark", "KDE Plasma Breeze Dark", true,
     "#232629", "#eff0f1", "#1b1e20", "#232629", "#2a2e32", "#eff0f1",
     "#eff0f1", "#31363b", "#eff0f1", "#ffffff", "#2980b9", "#9b59b6",
     "#3daee9", "#eff0f1", "#3b4045", "#7f8c8d", "#7f8c8d"},

    // Official KDE Plasma Breeze Light
    {"breeze-light", "KDE Plasma Breeze Light", false,
     "#eff0f1", "#232629", "#fcfcfc", "#eff0f1", "#fcfcfc", "#232629",
     "#232629", "#eff0f1", "#232629", "#ffffff", "#2980b9", "#7f8c8d",
     "#3daee9", "#fcfcfc", "#bdc3c7", "#7f8c8d", "#95a5a6"},

    // Catppuccin Mocha
    {"catppuccin-mocha", "Catppuccin Mocha", true,
     "#1e1e2e", "#cdd6f4", "#181825", "#1e1e2e", "#313244", "#cdd6f4",
     "#cdd6f4", "#313244", "#cdd6f4", "#ffffff", "#74c7ec", "#cba6f7",
     "#89b4fa", "#11111b", "#45475a", "#6c7086", "#6c7086"},

    // Catppuccin Latte
    {"catppuccin-latte", "Catppuccin Latte", false,
     "#eff1f5", "#4c4f69", "#ffffff", "#e6e9ef", "#dce0e8", "#4c4f69",
     "#4c4f69", "#e6e9ef", "#4c4f69", "#ffffff", "#04a5e5", "#8839ef",
     "#1e66f5", "#ffffff", "#bcc0cc", "#8c8fa1", "#9ca0b0"},

    // Nord
    {"nord", "Nord", true,
     "#2e3440", "#eceff4", "#242933", "#2e3440", "#3b4252", "#eceff4",
     "#eceff4", "#3b4252", "#eceff4", "#ffffff", "#81a1c1", "#b48ead",
     "#88c0d0", "#2e3440", "#4c566a", "#7b88a1", "#67738a"},

    // Dracula
    {"dracula", "Dracula", true,
     "#282a36", "#f8f8f2", "#21222c", "#282a36", "#44475a", "#f8f8f2",
     "#f8f8f2", "#44475a", "#f8f8f2", "#ffffff", "#8be9fd", "#ff79c6",
     "#bd93f9", "#21222c", "#50546b", "#6272a4", "#6272a4"},

    // Gruvbox Dark
    {"gruvbox-dark", "Gruvbox Dark", true,
     "#282828", "#ebdbb2", "#1d2021", "#282828", "#3c3836", "#ebdbb2",
     "#ebdbb2", "#3c3836", "#ebdbb2", "#fbf1c7", "#83a598", "#d3869b",
     "#d79921", "#1d2021", "#504945", "#928374", "#928374"},

    // Tokyo Night
    {"tokyo-night", "Tokyo Night", true,
     "#1a1b26", "#c0caf5", "#16161e", "#1a1b26", "#24283b", "#c0caf5",
     "#c0caf5", "#24283b", "#c0caf5", "#ffffff", "#7dcfff", "#bb9af7",
     "#7aa2f7", "#16161e", "#3b4261", "#565f89", "#565f89"},

    // One Dark
    {"one-dark", "One Dark", true,
     "#282c34", "#abb2bf", "#21252b", "#282c34", "#333842", "#abb2bf",
     "#abb2bf", "#333842", "#d7dae0", "#ffffff", "#56b6c2", "#c678dd",
     "#61afef", "#21252b", "#4b5263", "#5c6370", "#5c6370"},

    // Solarized Dark
    {"solarized-dark", "Solarized Dark", true,
     "#002b36", "#93a1a1", "#073642", "#002b36", "#073642", "#eee8d5",
     "#93a1a1", "#0a3f4d", "#eee8d5", "#fdf6e3", "#2aa198", "#6c71c4",
     "#268bd2", "#fdf6e3", "#264e59", "#586e75", "#586e75"},

    // Solarized Light
    {"solarized-light", "Solarized Light", false,
     "#fdf6e3", "#586e75", "#ffffff", "#eee8d5", "#eee8d5", "#073642",
     "#586e75", "#eee8d5", "#586e75", "#ffffff", "#2aa198", "#6c71c4",
     "#268bd2", "#fdf6e3", "#c9c2ae", "#93a1a1", "#93a1a1"},
};

struct GlyphEntry {
    char32_t nerd;
    char32_t unicodeFallback;
};

// Material Design Icons in Nerd Fonts (verified present in 0xProto Nerd Font)
// paired with clean Unicode fallbacks for non-Nerd fonts.
const GlyphEntry *lookupGlyph(const QString &name) {
    static const std::unordered_map<std::string, GlyphEntry> kMap = {
        {"document-new", {0xEA7F, 0x002B}},                // codicon new-file / +
        {"document-open", {0xEAF7, 0x2197}},               // codicon folder-opened
        {"document-open-folder", {0xEAF7, 0x2197}},
        {"folder-open", {0xEAF7, 0x25A3}},
        {"document-save", {0xEB4B, 0x2193}},               // codicon save
        {"document-save-as", {0xEB4B, 0x21E9}},
        {"document-close", {0xF0156, 0x00D7}},             // close / ×
        {"document-edit", {0xF0DC8, 0x270E}},              // file-document-edit / ✎
        {"document-export", {0xF0207, 0x21E5}},            // export
        {"document-import", {0xF02FA, 0x21E4}},            // import
        {"system-file-manager", {0xF0770, 0x25A3}},
        {"application-exit", {0xF0206, 0x23FB}},           // exit-to-app
        {"edit-undo", {0xF054C, 0x21B6}},                  // undo / ↶
        {"edit-redo", {0xF044E, 0x21B7}},                  // redo / ↷
        {"edit-delete", {0xF09E7, 0x2715}},                // delete-outline / ✕
        {"edit-select", {0xF0485, 0x25B9}},                // select / cursor
        {"transform-move", {0xEB22, 0x2725}},              // codicon move
        {"object-rotate-right", {0xF0467, 0x21BB}},        // rotate-right / ↻
        {"object-flip-horizontal", {0xF41A, 0x21C4}},      // octicon mirror / ⇄
        {"configure", {0xF0493, 0x2699}},                  // cog / ⚙
        {"preferences-desktop", {0xF0379, 0x25A6}},        // monitor
        {"preferences-desktop-color", {0xF03D8, 0x25D0}},  // palette
        {"color-management", {0xF03D8, 0x25D0}},
        {"draw-line", {0xF055E, 0x2571}},                  // vector-line
        {"draw-freehand", {0xF0F49, 0x270E}},              // draw
        {"view-grid", {0xF055D, 0x25A6}},
        {"tag", {0xF0316, 0x2316}},                        // label-outline
        {"code-context", {0xEAC4, 0x2774}},                // codicon code
        {"text-x-script", {0xF022E, 0x2261}},              // file-code
        {"kate", {0xF03EB, 0x270E}},                       // pencil
        {"accessories-text-editor", {0xF03EB, 0x270E}},
        {"accessories-calculator", {0xF00EC, 0x2211}},     // calculator / ∑
        {"insert-math-expression", {0xF0871, 0x0192}},     // function-variant / ƒ
        {"accessories-character-map", {0xF06D5, 0x03A9}},  // format-font / Ω
        {"view-form-table", {0xF04F1, 0x2637}},            // table
        {"view-preview", {0xF0208, 0x25C9}},               // eye
        {"view-refresh", {0xF0450, 0x21BB}},               // refresh / ↻
        {"view-split-top-bottom", {0xF0BCB, 0x229F}},      // view-split-horizontal
        {"crosshairs", {0xF095B, 0x2316}},                 // probe / target / ⌖
        {"zoom-in", {0xEB81, 0x002B}},                     // codicon zoom-in / +
        {"zoom-out", {0xEB82, 0x2212}},                    // codicon zoom-out / −
        {"zoom-original", {0xF1276, 0x25CE}},              // magnify-scan
        {"zoom-fit-best", {0xF0EF5, 0x2922}},              // fit-to-page-outline
        {"media-playback-start", {0xEB2C, 0x25B6}},        // codicon play / ▶
        {"media-playback-stop", {0xEAD7, 0x25A0}},         // codicon debug-stop / ■
        {"system-run", {0xF0493, 0x2699}},                 // cog
        {"utilities-terminal", {0xF0169, 0x003E}},
        {"help-contents", {0xF00BE, 0x25A4}},              // book-open-variant
        {"help-about", {0xF02D7, 0x003F}},                 // help-circle / ?
        {"application-x-designer", {0xF022E, 0x25C7}},     // file-code
        {"tab-new", {0xF075C, 0x002B}},                    // tab-plus
        {"office-chart-line", {0xF012A, 0x223F}},          // chart-line / ∿
        {"insert-image", {0xF087C, 0x25A3}},               // image-plus
        {"go-up", {0xF005D, 0x2191}},                      // arrow-up / ↑
        {"go-down", {0xF0045, 0x2193}},                    // arrow-down / ↓
        {"window-close", {0xF0156, 0x00D7}},               // close / ×
        {"window-new", {0xF03CC, 0x2197}},                 // open-in-new / ↗
        {"window-restore", {0xF10AF, 0x2199}},             // dock-window / ↙
        {"dialog-ok", {0xF012C, 0x2713}},                  // check / ✓
        {"dialog-cancel", {0xF073A, 0x00D7}},              // cancel / ×
        {"edit-undo-reset", {0xF099B, 0x21BA}},            // restore / ↺
    };
    const auto it = kMap.find(name.toStdString());
    return (it != kMap.end()) ? &it->second : nullptr;
}

QString ucs4ToQString(char32_t cp) {
    return QString::fromUcs4(&cp, 1);
}

QColor iconColorForMode(QIcon::Mode mode, const QPalette &pal) {
    if (mode == QIcon::Disabled) {
        return pal.color(QPalette::Disabled, QPalette::WindowText);
    }
    if (mode == QIcon::Selected) {
        return pal.color(QPalette::Active, QPalette::HighlightedText);
    }
    return pal.color(QPalette::Active, QPalette::WindowText);
}

class FontGlyphIconEngine final : public QIconEngine {
public:
    FontGlyphIconEngine(QString name, QString fallbackName)
        : m_name(std::move(name)), m_fallbackName(std::move(fallbackName)) {}

    QIconEngine *clone() const override {
        return new FontGlyphIconEngine(m_name, m_fallbackName);
    }

    QString key() const override { return QStringLiteral("qucsse-font-glyph"); }

    QList<QSize> availableSizes(QIcon::Mode, QIcon::State) override {
        return {QSize(16, 16), QSize(20, 20), QSize(22, 22), QSize(24, 20), QSize(24, 24),
                QSize(32, 32), QSize(48, 48)};
    }

    QSize actualSize(const QSize &size, QIcon::Mode, QIcon::State) override {
        return size.isValid() && !size.isEmpty() ? size : QSize(24, 24);
    }

    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override {
        const QSize sz = size.isValid() && !size.isEmpty() ? size : QSize(24, 24);
        const qreal dpr = qApp ? qApp->devicePixelRatio() : 1.0;
        QImage img(QSize(qMax(1, qRound(sz.width() * dpr)), qMax(1, qRound(sz.height() * dpr))),
                   QImage::Format_ARGB32_Premultiplied);
        img.setDevicePixelRatio(dpr);
        img.fill(Qt::transparent);

        QPainter p(&img);
        paint(&p, QRect(QPoint(0, 0), sz), mode, state);
        p.end();
        return QPixmap::fromImage(img);
    }

    void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State state) override {
        if (!painter || !rect.isValid()) {
            return;
        }

        const GlyphEntry *entry = lookupGlyph(m_name);
        if (!entry && !m_fallbackName.isEmpty()) {
            entry = lookupGlyph(m_fallbackName);
        }

        const QFont activeFont = QApplication::font();
        const QFontMetrics activeFm(activeFont);

        QString glyphText;
        QFont drawFont = activeFont;
        bool useGlyph = false;

        if (entry) {
            if (activeFm.inFontUcs4(entry->nerd)) {
                glyphText = ucs4ToQString(entry->nerd);
                useGlyph = true;
            } else {
                // Non-Nerd font selected: prefer native OS theme icon if installed (e.g. Linux Breeze),
                // otherwise render a crisp Unicode glyph in the active font.
                QIcon osIcon = QIcon::fromTheme(m_name);
                if (osIcon.isNull() && !m_fallbackName.isEmpty()) {
                    osIcon = QIcon::fromTheme(m_fallbackName);
                }
                if (!osIcon.isNull()) {
                    osIcon.paint(painter, rect, Qt::AlignCenter, mode, state);
                    return;
                }
                if (activeFm.inFontUcs4(entry->unicodeFallback)) {
                    glyphText = ucs4ToQString(entry->unicodeFallback);
                    useGlyph = true;
                } else {
                    // Fallback to 0xProto Nerd Font if installed on the machine
                    const QString proto = AppTheme::defaultFontFamily();
                    QFont protoFont(proto);
                    if (QFontMetrics(protoFont).inFontUcs4(entry->nerd)) {
                        drawFont = protoFont;
                        glyphText = ucs4ToQString(entry->nerd);
                        useGlyph = true;
                    }
                }
            }
        } else {
            QIcon osIcon = QIcon::fromTheme(m_name);
            if (osIcon.isNull() && !m_fallbackName.isEmpty()) {
                osIcon = QIcon::fromTheme(m_fallbackName);
            }
            if (!osIcon.isNull()) {
                osIcon.paint(painter, rect, Qt::AlignCenter, mode, state);
                return;
            }
        }

        if (!useGlyph || glyphText.isEmpty()) {
            return;
        }

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);
        painter->setRenderHint(QPainter::TextAntialiasing, true);

        const qreal dim = static_cast<qreal>(std::min(rect.width(), rect.height()));
        const qreal basePx = std::max(9.0, dim * 0.76);
        const qreal maxW = rect.width() * 0.84;
        const qreal maxH = rect.height() * 0.84;

        constexpr qreal kRefPx = 64.0;
        QFont refFont = drawFont;
        refFont.setPixelSize(qRound(kRefPx));
        refFont.setBold(false);
        refFont.setItalic(false);
        refFont.setHintingPreference(QFont::PreferNoHinting);

        QPainterPath path;
        path.addText(QPointF(0.0, 0.0), refFont, glyphText);
        const QRectF bounds = path.boundingRect();

        const QPalette pal = QApplication::palette();
        const QColor color = iconColorForMode(mode, pal);

        if (!bounds.isEmpty() && bounds.width() > 0.0 && bounds.height() > 0.0) {
            const qreal nominalScale = basePx / kRefPx;
            const qreal fitScale = std::min(maxW / bounds.width(), maxH / bounds.height());
            const qreal scale = std::min(nominalScale, fitScale);

            const QPointF targetCenter = QRectF(rect).center();
            painter->translate(targetCenter);
            painter->scale(scale, scale);
            painter->translate(-bounds.center());
            painter->setPen(Qt::NoPen);
            painter->setBrush(color);
            painter->drawPath(path);
        } else {
            drawFont.setPixelSize(std::max(10, qRound(basePx)));
            drawFont.setBold(false);
            drawFont.setItalic(false);
            painter->setFont(drawFont);
            painter->setPen(color);
            painter->drawText(rect, Qt::AlignCenter, glyphText);
        }
        painter->restore();
    }

private:
    QString m_name;
    QString m_fallbackName;
};

class QucsThemeStyle final : public QProxyStyle {
public:
    explicit QucsThemeStyle(QStyle *baseStyle) : QProxyStyle(baseStyle) {}

    QIcon standardIcon(StandardPixmap standardIcon,
                       const QStyleOption *option = nullptr,
                       const QWidget *widget = nullptr) const override {
        switch (standardIcon) {
        case SP_DialogOkButton:
        case SP_DialogApplyButton:
        case SP_DialogYesButton:
            return AppTheme::icon(QStringLiteral("dialog-ok"));
        case SP_DialogCancelButton:
        case SP_DialogCloseButton:
        case SP_DialogNoButton:
            return AppTheme::icon(QStringLiteral("dialog-cancel"));
        case SP_DialogResetButton:
        case SP_BrowserReload:
            return AppTheme::icon(QStringLiteral("edit-undo-reset"));
        case SP_TitleBarCloseButton:
            return AppTheme::icon(QStringLiteral("window-close"));
        case SP_TitleBarNormalButton:
            return AppTheme::icon(QStringLiteral("window-new"));
        case SP_DirIcon:
        case SP_DirClosedIcon:
        case SP_DirOpenIcon:
            return AppTheme::icon(QStringLiteral("folder-open"));
        case SP_FileIcon:
            return AppTheme::icon(QStringLiteral("text-x-script"));
        case SP_ArrowUp:
            return AppTheme::icon(QStringLiteral("go-up"));
        default:
            break;
        }
        return QProxyStyle::standardIcon(standardIcon, option, widget);
    }
};

QPalette buildPalette(const ThemePaletteSpec &s) {
    QPalette p;
    const QColor window(s.window);
    const QColor windowText(s.windowText);
    const QColor base(s.base);
    const QColor altBase(s.alternateBase);
    const QColor tipBase(s.toolTipBase);
    const QColor tipText(s.toolTipText);
    const QColor text(s.text);
    const QColor button(s.button);
    const QColor buttonText(s.buttonText);
    const QColor brightText(s.brightText);
    const QColor link(s.link);
    const QColor linkVisited(s.linkVisited);
    const QColor highlight(s.highlight);
    const QColor highlightedText(s.highlightedText);
    const QColor mid(s.mid);
    const QColor placeholder(s.placeholder);
    const QColor disabledText(s.disabledText);

    const QColor light = s.isDark ? button.lighter(135) : button.lighter(115);
    const QColor midlight = s.isDark ? button.lighter(118) : button.darker(104);
    const QColor dark = s.isDark ? window.darker(145) : window.darker(130);
    const QColor shadow = s.isDark ? window.darker(185) : window.darker(160);

    for (auto grp : {QPalette::Active, QPalette::Inactive}) {
        p.setColor(grp, QPalette::Window, window);
        p.setColor(grp, QPalette::WindowText, windowText);
        p.setColor(grp, QPalette::Base, base);
        p.setColor(grp, QPalette::AlternateBase, altBase);
        p.setColor(grp, QPalette::ToolTipBase, tipBase);
        p.setColor(grp, QPalette::ToolTipText, tipText);
        p.setColor(grp, QPalette::Text, text);
        p.setColor(grp, QPalette::Button, button);
        p.setColor(grp, QPalette::ButtonText, buttonText);
        p.setColor(grp, QPalette::BrightText, brightText);
        p.setColor(grp, QPalette::Link, link);
        p.setColor(grp, QPalette::LinkVisited, linkVisited);
        p.setColor(grp, QPalette::Highlight,
                   grp == QPalette::Active ? highlight : highlight.darker(125));
        p.setColor(grp, QPalette::HighlightedText, highlightedText);
        p.setColor(grp, QPalette::Light, light);
        p.setColor(grp, QPalette::Midlight, midlight);
        p.setColor(grp, QPalette::Mid, mid);
        p.setColor(grp, QPalette::Dark, dark);
        p.setColor(grp, QPalette::Shadow, shadow);
        p.setColor(grp, QPalette::PlaceholderText, placeholder);
    }

    const QColor disButton = s.isDark ? window.lighter(112) : window.darker(104);
    p.setColor(QPalette::Disabled, QPalette::Window, window);
    p.setColor(QPalette::Disabled, QPalette::WindowText, disabledText);
    p.setColor(QPalette::Disabled, QPalette::Base, window);
    p.setColor(QPalette::Disabled, QPalette::AlternateBase, window);
    p.setColor(QPalette::Disabled, QPalette::Text, disabledText);
    p.setColor(QPalette::Disabled, QPalette::Button, disButton);
    p.setColor(QPalette::Disabled, QPalette::ButtonText, disabledText);
    p.setColor(QPalette::Disabled, QPalette::Highlight, mid);
    p.setColor(QPalette::Disabled, QPalette::HighlightedText, disabledText);
    p.setColor(QPalette::Disabled, QPalette::Link, disabledText);
    p.setColor(QPalette::Disabled, QPalette::Mid, mid);
    p.setColor(QPalette::Disabled, QPalette::Dark, dark);
    p.setColor(QPalette::Disabled, QPalette::Light, light);
    p.setColor(QPalette::Disabled, QPalette::PlaceholderText, disabledText);

    return p;
}

QString buildThemeStyleSheet(const QPalette &pal, bool isDark) {
    const QString win = pal.color(QPalette::Window).name();
    const QString base = pal.color(QPalette::Base).name();
    const QString btn = pal.color(QPalette::Button).name();
    const QString mid = pal.color(QPalette::Mid).name();
    const QString txt = pal.color(QPalette::WindowText).name();
    const QString hi = pal.color(QPalette::Highlight).name();
    const QString hiTxt = pal.color(QPalette::HighlightedText).name();
    const QString tipBg = pal.color(QPalette::ToolTipBase).name();
    const QString tipFg = pal.color(QPalette::ToolTipText).name();
    const QString btnHover =
        isDark ? pal.color(QPalette::Button).lighter(118).name()
               : pal.color(QPalette::Button).darker(106).name();
    const QString handleBg =
        isDark ? pal.color(QPalette::Mid).lighter(135).name()
               : pal.color(QPalette::Mid).darker(115).name();

    return QStringLiteral(
               "QToolTip {"
               "  background-color: %1; color: %2; border: 1px solid %3; padding: 4px 6px;"
               "  border-radius: 3px;"
               "}"
               "QMenuBar { background-color: %4; color: %5; border-bottom: 1px solid %3; }"
               "QMenuBar::item { padding: 4px 8px; background: transparent; }"
               "QMenuBar::item:selected { background: %6; color: %7; border-radius: 3px; }"
               "QMenu { background-color: %4; color: %5; border: 1px solid %3; padding: 3px; }"
               "QMenu::item { padding: 4px 22px 4px 10px; border-radius: 3px; }"
               "QMenu::item:selected { background-color: %6; color: %7; }"
               "QMenu::separator { height: 1px; background: %3; margin: 4px 6px; }"
               "QToolBar { background-color: %4; border-bottom: 1px solid %3; spacing: 3px; padding: 2px; }"
               "QToolButton { border-radius: 3px; padding: 3px; }"
               "QToolBar#MainToolBar QToolButton { padding: 4px 6px; min-width: 24px; }"
               "QToolButton:hover { background-color: %8; }"
               "QToolButton:checked { background-color: %6; color: %7; }"
               "QPushButton {"
               "  background-color: %9; color: %5; border: 1px solid %3;"
               "  border-radius: 3px; padding: 4px 10px;"
               "}"
               "QPushButton:hover { background-color: %8; border-color: %6; }"
               "QPushButton:pressed { background-color: %6; color: %7; }"
               "QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox, QPlainTextEdit, QTextEdit {"
               "  background-color: %10; color: %5; border: 1px solid %3; border-radius: 3px;"
               "}"
               "QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus,"
               "QPlainTextEdit:focus, QTextEdit:focus { border: 1px solid %6; }"
               "QTabWidget::pane { border: 1px solid %3; }"
               "QTabBar::tab {"
               "  background-color: %4; color: %5; border: 1px solid %3;"
               "  padding: 5px 10px; margin-right: 1px; border-top-left-radius: 3px; border-top-right-radius: 3px;"
               "}"
               "QTabBar::tab:selected { background-color: %10; border-bottom: 2px solid %6; }"
               "QTabBar::tab:hover:!selected { background-color: %8; }"
               "QGroupBox {"
               "  border: 1px solid %3; border-radius: 4px; margin-top: 10px; padding-top: 8px;"
               "  font-weight: bold;"
               "}"
               "QGroupBox::title { subcontrol-origin: margin; left: 8px; padding: 0 4px; }"
               "QHeaderView::section {"
               "  background-color: %9; color: %5; border: 1px solid %3; padding: 4px 6px;"
               "}"
               "QScrollBar:vertical { background: %4; width: 10px; margin: 0; }"
               "QScrollBar::handle:vertical { background: %11; min-height: 24px; border-radius: 4px; margin: 2px; }"
               "QScrollBar::handle:vertical:hover { background: %6; }"
               "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
               "QScrollBar:horizontal { background: %4; height: 10px; margin: 0; }"
               "QScrollBar::handle:horizontal { background: %11; min-width: 24px; border-radius: 4px; margin: 2px; }"
               "QScrollBar::handle:horizontal:hover { background: %6; }"
               "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }"
               "QStatusBar { background-color: %4; border-top: 1px solid %3; }")
        .arg(tipBg, tipFg, mid, win, txt, hi, hiTxt, btnHover, btn, base, handleBg);
}

QString g_systemStyleName;
QPalette g_systemPalette;
bool g_systemCaptured = false;

QString g_currentThemeId = QStringLiteral("breeze-dark");
QString g_currentFontFamily;
int g_currentFontSize = 10;

} // namespace

void AppTheme::captureSystemDefaults() {
    if (g_systemCaptured || !qApp) {
        return;
    }
    g_systemStyleName = qApp->style() ? qApp->style()->objectName() : QString();
    g_systemPalette = qApp->palette();
    g_systemCaptured = true;
}

QString AppTheme::defaultThemeId() {
    return QStringLiteral("breeze-dark");
}

QString AppTheme::defaultFontFamily() {
    static QString cached;
    if (!cached.isEmpty()) {
        return cached;
    }
    const QStringList families = QFontDatabase::families();
    const QStringList preferred = {
        QStringLiteral("0xProto Nerd Font"),
        QStringLiteral("0xProto Nerd Font Propo"),
        QStringLiteral("0xProto Nerd Font Mono"),
        QStringLiteral("0xProto"),
    };
    for (const QString &cand : preferred) {
        if (families.contains(cand, Qt::CaseInsensitive)) {
            cached = cand;
            return cached;
        }
    }
    for (const QString &f : families) {
        if (f.contains(QStringLiteral("0xProto"), Qt::CaseInsensitive)) {
            cached = f;
            return cached;
        }
    }
    cached = QStringLiteral("0xProto");
    return cached;
}

int AppTheme::defaultFontSize() {
    return 10;
}

QList<UiThemeInfo> AppTheme::availableThemes() {
    QList<UiThemeInfo> out;
    // Breeze Dark first (default), Breeze Light second, System third, then popular developer themes
    out.push_back({QStringLiteral("breeze-dark"), QStringLiteral("KDE Plasma Breeze Dark"), true});
    out.push_back({QStringLiteral("breeze-light"), QStringLiteral("KDE Plasma Breeze Light"), false});
    out.push_back({QStringLiteral("system"),
                   QCoreApplication::translate("qucsse::app::AppTheme", "System (Native OS)"),
                   g_systemCaptured ? (g_systemPalette.color(QPalette::Window).lightness() < 128)
                                    : false});
    for (const auto &spec : kBuiltInThemes) {
        const QString sid = QString::fromLatin1(spec.id);
        if (sid == QStringLiteral("breeze-dark") || sid == QStringLiteral("breeze-light")) {
            continue;
        }
        out.push_back({sid, QString::fromUtf8(spec.name), spec.isDark});
    }
    return out;
}

QString AppTheme::normalizeThemeId(const QString &themeId) {
    const QString key = themeId.trimmed().toLower();
    if (key.isEmpty()) {
        return defaultThemeId();
    }
    if (key == QStringLiteral("system")) {
        return key;
    }
    for (const auto &spec : kBuiltInThemes) {
        if (QLatin1StringView(spec.id) == key) {
            return QString::fromLatin1(spec.id);
        }
    }
    return defaultThemeId();
}

QPalette AppTheme::paletteForTheme(const QString &themeId) {
    const QString norm = normalizeThemeId(themeId);
    if (norm == QStringLiteral("system")) {
        return g_systemCaptured ? g_systemPalette : QApplication::palette();
    }
    for (const auto &spec : kBuiltInThemes) {
        if (QLatin1StringView(spec.id) == norm) {
            return buildPalette(spec);
        }
    }
    return buildPalette(kBuiltInThemes[0]);
}

bool AppTheme::isDarkTheme(const QString &themeId) {
    const QString norm = normalizeThemeId(themeId);
    if (norm == QStringLiteral("system")) {
        const QPalette pal = g_systemCaptured ? g_systemPalette : QApplication::palette();
        return pal.color(QPalette::Window).lightness() < 128;
    }
    for (const auto &spec : kBuiltInThemes) {
        if (QLatin1StringView(spec.id) == norm) {
            return spec.isDark;
        }
    }
    return true;
}

QString AppTheme::resolveFontFamily(const QString &requestedFamily) {
    const QString cleaned = requestedFamily.trimmed();
    if (cleaned.isEmpty()) {
        return defaultFontFamily();
    }
    // If the user/settings specify bare "0xProto" and only "0xProto Nerd Font" is installed,
    // transparently map to the installed 0xProto variant so icons & glyphs render immediately.
    if (cleaned.compare(QStringLiteral("0xProto"), Qt::CaseInsensitive) == 0) {
        const QStringList families = QFontDatabase::families();
        if (!families.contains(cleaned, Qt::CaseInsensitive)) {
            return defaultFontFamily();
        }
    }
    return cleaned;
}

QFont AppTheme::buildFont(const QString &family, int pointSize) {
    const QString resolved = resolveFontFamily(family);
    const int clampedSize = std::clamp(pointSize, 7, 24);
    QFont font(resolved, clampedSize);
    font.setStyleStrategy(QFont::PreferAntialias);
    return font;
}

void AppTheme::applyTheme(const QString &themeId) {
    if (!qApp) {
        return;
    }
    captureSystemDefaults();

    const QString norm = normalizeThemeId(themeId);
    g_currentThemeId = norm;

    if (norm == QStringLiteral("system")) {
        QStyle *base = QStyleFactory::create(g_systemStyleName);
        if (!base) {
            const QStringList keys = QStyleFactory::keys();
            if (!keys.isEmpty()) {
                base = QStyleFactory::create(keys.first());
            }
        }
        if (base) {
            qApp->setStyle(new QucsThemeStyle(base));
        }
        qApp->setPalette(g_systemPalette);
        qApp->setStyleSheet(QString());
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
        if (auto *hints = QGuiApplication::styleHints()) {
            hints->unsetColorScheme();
        }
#endif
    } else {
        QStyle *fusion = QStyleFactory::create(QStringLiteral("Fusion"));
        if (fusion) {
            qApp->setStyle(new QucsThemeStyle(fusion));
        }
        const QPalette pal = paletteForTheme(norm);
        const bool dark = isDarkTheme(norm);
        qApp->setPalette(pal);
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
        if (auto *hints = QGuiApplication::styleHints()) {
            hints->setColorScheme(dark ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light);
        }
#endif
        qApp->setStyleSheet(buildThemeStyleSheet(pal, dark));
    }

    // Changing QStyle on Windows can reset QApplication::font() — preserve active app font.
    if (!g_currentFontFamily.isEmpty()) {
        QApplication::setFont(buildFont(g_currentFontFamily, g_currentFontSize));
    }

    for (QWidget *w : QApplication::allWidgets()) {
        if (w) {
            w->update();
        }
    }
}

void AppTheme::applyFont(const QString &family, int pointSize) {
    if (!qApp) {
        return;
    }
    const QString resolved = resolveFontFamily(family);
    const int prevSize = std::max(7, g_currentFontSize);
    const int clampedSize = std::clamp(pointSize, 7, 24);
    g_currentFontFamily = resolved;
    g_currentFontSize = clampedSize;

    const QFont f = buildFont(resolved, clampedSize);
    QApplication::setFont(f);

    const qreal sizeDelta = static_cast<qreal>(clampedSize - prevSize);
    for (QWidget *w : QApplication::allWidgets()) {
        if (!w) {
            continue;
        }
        if (w->testAttribute(Qt::WA_SetFont) && !qobject_cast<QFontComboBox *>(w)) {
            QFont wf = w->font();
            wf.setFamily(resolved);
            if (sizeDelta != 0.0 && wf.pointSizeF() > 0.0) {
                wf.setPointSizeF(std::clamp(wf.pointSizeF() + sizeDelta, 7.0, 28.0));
            }
            wf.setStyleStrategy(QFont::PreferAntialias);
            w->setFont(wf);
        }
        w->update();
    }
}

QString AppTheme::currentThemeId() {
    return g_currentThemeId;
}

QString AppTheme::currentFontFamily() {
    return g_currentFontFamily.isEmpty() ? defaultFontFamily() : g_currentFontFamily;
}

int AppTheme::currentFontSize() {
    return g_currentFontSize;
}

QIcon AppTheme::icon(const QString &name, const QString &fallbackName) {
    return QIcon(new FontGlyphIconEngine(name, fallbackName));
}

void AppTheme::applyIconsToSubtree(QWidget *root) {
    if (!root) {
        return;
    }
    const auto actions = root->findChildren<QAction *>();
    for (QAction *act : actions) {
        const QString iconName = act->property("qucsse_icon_name").toString();
        if (!iconName.isEmpty()) {
            act->setIcon(icon(iconName));
        }
    }
    const auto buttons = root->findChildren<QAbstractButton *>();
    for (QAbstractButton *btn : buttons) {
        const QString iconName = btn->property("qucsse_icon_name").toString();
        if (!iconName.isEmpty()) {
            btn->setIcon(icon(iconName));
        }
    }
}

} // namespace qucsse::app
