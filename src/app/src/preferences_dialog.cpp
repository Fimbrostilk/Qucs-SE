#include "preferences_dialog.h"

#include "scroll_fade_overlay.h"

#include "qucsse/core/symbol_library.h"
#include "qucsse/integrations/python_bridge.h"
#include "qucsse/integrations/text_editor_host.h"
#include "qucsse/simulation/simulation_engine.h"

#include <QApplication>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontComboBox>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>

namespace qucsse::app {

// =============================================================================
// ColorSwatchButton: compact color picker + reset-to-system button
// =============================================================================
class ColorSwatchButton final : public QWidget {
public:
    ColorSwatchButton(const QColor &fallbackColor, QWidget *parent = nullptr)
        : QWidget(parent), m_fallbackColor(fallbackColor) {
        auto *lay = new QHBoxLayout(this);
        lay->setContentsMargins(0, 0, 0, 0);
        lay->setSpacing(4);

        m_pickBtn = new QPushButton(this);
        m_pickBtn->setMinimumWidth(116);
        connect(m_pickBtn, &QPushButton::clicked, this, [this]() {
            const QColor init = m_color.isValid() ? m_color : m_fallbackColor;
            const QColor chosen =
                QColorDialog::getColor(init, this, QObject::tr("Select Color"));
            if (chosen.isValid()) {
                setColor(chosen);
                if (m_onChanged) {
                    m_onChanged();
                }
            }
        });

        m_resetBtn = new QToolButton(this);
        m_resetBtn->setText(QStringLiteral("↺"));
        m_resetBtn->setToolTip(QObject::tr("Use active theme default"));
        m_resetBtn->setAutoRaise(true);
        connect(m_resetBtn, &QToolButton::clicked, this, [this]() {
            setColor(QColor());
            if (m_onChanged) {
                m_onChanged();
            }
        });

        lay->addWidget(m_pickBtn, 1);
        lay->addWidget(m_resetBtn);
        refreshVisual();
    }

    void setOnChanged(std::function<void()> cb) { m_onChanged = std::move(cb); }

    QColor color() const { return m_color; }

    void setColor(const QColor &c) {
        m_color = c;
        refreshVisual();
    }

    void setFallbackColor(const QColor &c) {
        m_fallbackColor = c;
        refreshVisual();
    }

private:
    void refreshVisual() {
        const QColor shown = m_color.isValid() ? m_color : m_fallbackColor;
        QPixmap pm(14, 14);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(QPen(palette().color(QPalette::Mid), 1.0));
        p.setBrush(shown);
        p.drawRoundedRect(QRectF(1.0, 1.0, 12.0, 12.0), 3.0, 3.0);
        p.end();

        m_pickBtn->setIcon(QIcon(pm));
        m_pickBtn->setText(m_color.isValid() ? m_color.name(QColor::HexRgb).toUpper()
                                             : QObject::tr("Theme"));
        m_resetBtn->setEnabled(m_color.isValid());
    }

    QColor m_color;
    QColor m_fallbackColor;
    QPushButton *m_pickBtn = nullptr;
    QToolButton *m_resetBtn = nullptr;
    std::function<void()> m_onChanged;
};

// =============================================================================
// AppearancePreviewWidget: live mini schematic rendered with current settings
// =============================================================================
class AppearancePreviewWidget final : public QWidget {
public:
    explicit AppearancePreviewWidget(QWidget *parent = nullptr) : QWidget(parent) {
        setMinimumHeight(148);
        setMaximumHeight(160);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    void setPreviewState(const schematic::SchematicAppearance &app,
                         int gridStep,
                         const QPalette &themePalette,
                         const QFont &previewFont) {
        m_app = app;
        m_gridStep = std::clamp(gridStep, 10, 40);
        m_themePalette = themePalette;
        m_previewFont = previewFont;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const QPalette pal = m_themePalette;
        const QRectF r = QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0);

        QPainterPath clip;
        clip.addRoundedRect(r, 6.0, 6.0);
        p.save();
        p.setClipPath(clip);

        // Background
        const QColor bg = m_app.resolvedBackground(pal);
        p.fillRect(r, bg);

        // Grid
        const QColor gridCol = m_app.resolvedGridColor(pal);
        const qreal step = static_cast<qreal>(m_gridStep);
        if (m_app.gridStyle == schematic::GridStyle::Dots) {
            QColor dotCol = gridCol;
            dotCol.setAlphaF(0.32);
            p.setPen(QPen(dotCol, 1.4));
            for (qreal x = step; x < r.width(); x += step) {
                for (qreal y = step; y < r.height(); y += step) {
                    p.drawPoint(QPointF(x, y));
                }
            }
        } else if (m_app.gridStyle == schematic::GridStyle::Lines) {
            QColor lineCol = gridCol;
            lineCol.setAlphaF(0.18);
            p.setPen(QPen(lineCol, 1.0));
            for (qreal x = step; x < r.width(); x += step) {
                p.drawLine(QPointF(x, r.top()), QPointF(x, r.bottom()));
            }
            for (qreal y = step; y < r.height(); y += step) {
                p.drawLine(QPointF(r.left(), y), QPointF(r.right(), y));
            }
        }

        // Crosshair preview
        QColor chCol = m_app.resolvedCrosshairColor(pal);
        chCol.setAlphaF(0.45);
        p.setPen(QPen(chCol, 1.0, Qt::DashLine));
        const qreal chX = r.left() + 260.0;
        const qreal chY = r.center().y() + 6.0;
        p.drawLine(QPointF(r.left(), chY), QPointF(r.right(), chY));
        p.drawLine(QPointF(chX, r.top()), QPointF(chX, r.bottom()));

        // Wire + Junction
        const QColor wireCol = m_app.resolvedWireColor(pal);
        const QColor juncCol = m_app.resolvedJunctionColor(pal);
        const QColor symCol = m_app.resolvedSymbolColor(pal);
        const QColor txtCol = m_app.resolvedTextColor(pal);
        const QColor lblCol = m_app.resolvedNetLabelColor(pal);
        const QColor selCol = m_app.resolvedSelectionColor(pal);

        const double wireW = std::clamp(m_app.wireWidth, 1.0, 5.0);
        const double symW = 1.8 * std::clamp(m_app.symbolWidthScale, 0.5, 2.5);
        const qreal yMid = r.center().y() + 6.0;

        p.setPen(QPen(wireCol, wireW, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(30.0, yMid), QPointF(92.0, yMid));
        p.drawLine(QPointF(168.0, yMid), QPointF(260.0, yMid));
        p.drawLine(QPointF(210.0, yMid), QPointF(210.0, yMid + 42.0));

        // Junction dot
        p.setPen(Qt::NoPen);
        p.setBrush(juncCol);
        p.drawEllipse(QPointF(210.0, yMid), 3.6, 3.6);

        // Resistor zigzag symbol (selected dashed box around it)
        QPolygonF zig;
        zig << QPointF(92.0, yMid) << QPointF(108.0, yMid) << QPointF(113.0, yMid - 8.0)
            << QPointF(121.0, yMid + 8.0) << QPointF(129.0, yMid - 8.0)
            << QPointF(137.0, yMid + 8.0) << QPointF(145.0, yMid - 8.0)
            << QPointF(152.0, yMid) << QPointF(168.0, yMid);
        p.setPen(QPen(symCol, symW, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawPolyline(zig);

        // Pin dots
        p.setPen(QPen(wireCol, 1.2));
        p.setBrush(bg);
        p.drawEllipse(QPointF(92.0, yMid), 2.5, 2.5);
        p.drawEllipse(QPointF(168.0, yMid), 2.5, 2.5);

        // Selection dashed outline around resistor
        QColor selDash = selCol;
        selDash.setAlphaF(0.75);
        p.setPen(QPen(selDash, 1.1, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(88.0, yMid - 14.0, 84.0, 28.0));

        // Component text
        QFont f = m_previewFont;
        f.setPointSizeF(8.5);
        f.setBold(true);
        p.setFont(f);
        p.setPen(txtCol);
        p.drawText(QRectF(92.0, yMid - 42.0, 76.0, 15.0), Qt::AlignCenter, QStringLiteral("R1"));
        f.setBold(false);
        p.setFont(f);
        QColor valCol = txtCol;
        valCol.setAlphaF(0.82);
        p.setPen(valCol);
        p.drawText(QRectF(92.0, yMid - 28.0, 76.0, 14.0), Qt::AlignCenter, QStringLiteral("4.7k"));

        // Net label tag + leader
        const QPointF lblAnchor(210.0, yMid);
        const QPointF lblCenter(236.0, yMid - 24.0);
        p.setPen(QPen(lblCol, 1.2, Qt::DashLine));
        p.drawLine(lblAnchor, lblCenter);
        const QRectF tagRect(lblCenter.x() - 17.0, lblCenter.y() - 9.0, 34.0, 18.0);
        p.setPen(QPen(lblCol, 1.3));
        p.setBrush(bg);
        p.drawRoundedRect(tagRect, 3.0, 3.0);
        f.setBold(true);
        p.setFont(f);
        p.setPen(txtCol);
        p.drawText(tagRect, Qt::AlignCenter, QStringLiteral("out"));

        // Mini Card preview on right side
        if (r.width() > 380.0) {
            const bool isDark = pal.color(QPalette::Base).lightness() < 128;
            QColor cBg = pal.color(QPalette::Base);
            QColor cHdr = isDark ? cBg.lighter(126) : cBg.darker(106);
            QColor cBrd = pal.color(QPalette::Mid);
            QColor cTxt = pal.color(QPalette::Text);
            if (m_app.overrideCardColors) {
                if (m_app.cardBackground.isValid()) cBg = m_app.cardBackground;
                if (m_app.cardHeaderBackground.isValid()) cHdr = m_app.cardHeaderBackground;
                if (m_app.cardBorder.isValid()) cBrd = m_app.cardBorder;
                if (m_app.cardText.isValid()) cTxt = m_app.cardText;
            }

            const QRectF cardR(r.right() - 165.0, 18.0, 148.0, 82.0);
            QPainterPath cp;
            cp.addRoundedRect(cardR, 5.0, 5.0);
            p.save();
            p.setClipPath(cp);
            p.fillRect(cardR, cBg);
            p.fillRect(QRectF(cardR.left(), cardR.top(), cardR.width(), 20.0), cHdr);
            p.setPen(QPen(cBrd, 1.0));
            p.drawLine(QPointF(cardR.left(), cardR.top() + 20.0),
                       QPointF(cardR.right(), cardR.top() + 20.0));
            f.setPointSizeF(7.8);
            f.setBold(true);
            p.setFont(f);
            p.setPen(cTxt);
            p.drawText(QRectF(cardR.left() + 8.0, cardR.top(), cardR.width() - 16.0, 20.0),
                       Qt::AlignVCenter | Qt::AlignLeft, QStringLiteral("TeX  •  Card"));
            f.setBold(false);
            p.setFont(f);
            p.drawText(QRectF(cardR.left() + 10.0, cardR.top() + 26.0, cardR.width() - 20.0, 48.0),
                       Qt::AlignVCenter | Qt::AlignLeft,
                       QStringLiteral("Z(jω) = R + 1/(jωC)\n.ac dec 20 10 1Meg"));
            p.restore();
            p.setPen(QPen(cBrd, 1.1));
            p.setBrush(Qt::NoBrush);
            p.drawPath(cp);
        }

        p.restore();
        p.setPen(QPen(pal.color(QPalette::Mid), 1.0));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r, 6.0, 6.0);
    }

private:
    schematic::SchematicAppearance m_app;
    int m_gridStep = 20;
    QPalette m_themePalette;
    QFont m_previewFont;
};

namespace {

QScrollArea *wrapScrollablePage(QWidget *content, bool showScrollBars, QWidget *parent) {
    auto *scroll = new QScrollArea(parent);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    const Qt::ScrollBarPolicy pol =
        showScrollBars ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff;
    scroll->setVerticalScrollBarPolicy(pol);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(content);
    ScrollFadeOverlay::attach(scroll);
    return scroll;
}

} // namespace

// =============================================================================
// PreferencesDialog (KDE Plasma / Okular / Kate style)
// =============================================================================
PreferencesDialog::PreferencesDialog(const AppPreferences &current,
                                     integrations::ITextEditorHost *textEditor,
                                     const QString &projectDir,
                                     QWidget *parent)
    : QDialog(parent), m_projectDir(projectDir),
      m_supportsVi(textEditor && textEditor->supportsViMode()) {
    setWindowTitle(tr("Configure — Qucs-SE"));
    resize(880, 640);

    auto *outerLayout = new QVBoxLayout(this);
    outerLayout->setContentsMargins(10, 10, 10, 10);
    outerLayout->setSpacing(10);

    auto *bodyRow = new QHBoxLayout();
    bodyRow->setSpacing(12);

    // -------------------------------------------------------------------------
    // Left KDE-style Icon Sidebar (Okular / Kate KPageDialog look)
    // -------------------------------------------------------------------------
    m_sidebar = new QListWidget(this);
    m_sidebar->setViewMode(QListView::IconMode);
    m_sidebar->setFlow(QListView::TopToBottom);
    m_sidebar->setWrapping(false);
    m_sidebar->setMovement(QListView::Static);
    m_sidebar->setResizeMode(QListView::Adjust);
    m_sidebar->setIconSize(QSize(32, 32));
    m_sidebar->setGridSize(QSize(124, 68));
    m_sidebar->setFixedWidth(136);
    m_sidebar->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_sidebar->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_sidebar->setUniformItemSizes(true);
    m_sidebar->setSelectionMode(QAbstractItemView::SingleSelection);
    bodyRow->addWidget(m_sidebar);

    // -------------------------------------------------------------------------
    // Right Content Area (Title banner + Stacked pages)
    // -------------------------------------------------------------------------
    auto *rightCol = new QVBoxLayout();
    rightCol->setSpacing(8);

    m_pageTitleLabel = new QLabel(this);
    QFont titleF = font();
    titleF.setPointSizeF(titleF.pointSizeF() + 3.0);
    titleF.setBold(true);
    m_pageTitleLabel->setFont(titleF);

    m_pageDescLabel = new QLabel(this);
    m_pageDescLabel->setWordWrap(true);
    m_pageDescLabel->setEnabled(false);

    auto *headerSep = new QFrame(this);
    headerSep->setFrameShape(QFrame::HLine);
    headerSep->setFrameShadow(QFrame::Sunken);

    rightCol->addWidget(m_pageTitleLabel);
    rightCol->addWidget(m_pageDescLabel);
    rightCol->addWidget(headerSep);

    m_pages = new QStackedWidget(this);
    rightCol->addWidget(m_pages, 1);
    bodyRow->addLayout(rightCol, 1);
    outerLayout->addLayout(bodyRow, 1);

    struct CategoryMeta {
        QString label;
        QString header;
        QString desc;
        QIcon icon;
    };

    QList<CategoryMeta> categories;
    auto addCategory = [&](const QString &label, const QString &header, const QString &desc,
                           const QString &iconName, const QString &fallbackIcon, QWidget *page) {
        QIcon ic = AppTheme::icon(iconName, fallbackIcon);
        auto *item = new QListWidgetItem(ic, label, m_sidebar);
        item->setTextAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
        item->setSizeHint(QSize(124, 64));
        m_pages->addWidget(wrapScrollablePage(page, current.showScrollBars, m_pages));
        categories.push_back({label, header, desc, ic});
    };

    // =========================================================================
    // Page 0: General & Workspace
    // =========================================================================
    {
        auto *page = new QWidget();
        auto *lay = new QVBoxLayout(page);
        lay->setContentsMargins(4, 4, 8, 4);
        lay->setSpacing(12);

        auto *startupGroup = new QGroupBox(tr("Panels Open at Startup"), page);
        auto *startupLay = new QVBoxLayout(startupGroup);
        auto *checksGrid = new QGridLayout();
        m_showPaletteCheck = new QCheckBox(tr("Components"), startupGroup);
        m_showFilesCheck = new QCheckBox(tr("Project Files"), startupGroup);
        m_showEditorCheck = new QCheckBox(tr("Netlist && Editor"), startupGroup);
        m_showInspectorCheck = new QCheckBox(tr("Properties"), startupGroup);
        m_showSimOutputCheck = new QCheckBox(tr("Output"), startupGroup);
        m_showPlotCheck = new QCheckBox(tr("Plot Workspace"), startupGroup);

        checksGrid->addWidget(m_showPaletteCheck, 0, 0);
        checksGrid->addWidget(m_showFilesCheck, 0, 1);
        checksGrid->addWidget(m_showEditorCheck, 1, 0);
        checksGrid->addWidget(m_showInspectorCheck, 1, 1);
        checksGrid->addWidget(m_showSimOutputCheck, 2, 0);
        checksGrid->addWidget(m_showPlotCheck, 2, 1);
        startupLay->addLayout(checksGrid);

        m_autoShowSimCheck =
            new QCheckBox(tr("Automatically show Output panel when running simulation (F5)"),
                          startupGroup);
        startupLay->addWidget(m_autoShowSimCheck);
        lay->addWidget(startupGroup);

        auto *statusGroup = new QGroupBox(tr("Status Bar"), page);
        auto *statusRow = new QHBoxLayout(statusGroup);
        m_statusShowNgspiceCheck = new QCheckBox(tr("Active Simulation Engine"), statusGroup);
        m_statusShowCoordsCheck = new QCheckBox(tr("Coordinates (X, Y)"), statusGroup);
        m_statusShowZoomCheck = new QCheckBox(tr("Zoom (%)"), statusGroup);
        statusRow->addWidget(m_statusShowNgspiceCheck);
        statusRow->addWidget(m_statusShowCoordsCheck);
        statusRow->addWidget(m_statusShowZoomCheck);
        statusRow->addStretch(1);
        lay->addWidget(statusGroup);

        auto *uiGroup = new QGroupBox(tr("Interface"), page);
        auto *uiLay = new QVBoxLayout(uiGroup);
        auto *langRow = new QFormLayout();
        m_languageCombo = new QComboBox(uiGroup);
        m_languageCombo->addItem(tr("System Default (Auto)"), QStringLiteral("system"));
        m_languageCombo->addItem(QStringLiteral("English"), QStringLiteral("en"));
        m_languageCombo->addItem(QStringLiteral("Español"), QStringLiteral("es"));
        langRow->addRow(tr("Language:"), m_languageCombo);
        uiLay->addLayout(langRow);

        auto *langNote = new QLabel(
            tr("Language changes take effect after restarting Qucs-SE."), uiGroup);
        langNote->setWordWrap(true);
        langNote->setEnabled(false);
        uiLay->addWidget(langNote);

        m_showScrollBarsCheck =
            new QCheckBox(tr("Show scrollbars in schematic canvas, plots, and dialogs"), uiGroup);
        uiLay->addWidget(m_showScrollBarsCheck);
        lay->addWidget(uiGroup);

        lay->addStretch(1);
        addCategory(tr("General"), tr("General & Workspace"),
                    tr("Startup docks, status bar indicators, and global UI behavior."),
                    QStringLiteral("preferences-desktop"), QStringLiteral("configure"), page);
    }

    // =========================================================================
    // Page 1: Schematic Editor
    // =========================================================================
    {
        auto *page = new QWidget();
        auto *lay = new QVBoxLayout(page);
        lay->setContentsMargins(4, 4, 8, 4);
        lay->setSpacing(12);

        auto *navGroup = new QGroupBox(tr("Navigation && Grid"), page);
        auto *navForm = new QFormLayout(navGroup);

        m_wheelCombo = new QComboBox(navGroup);
        m_wheelCombo->addItem(
            tr("Scroll pans canvas, Ctrl + Scroll / Pinch zooms (Touchpad friendly)"),
            static_cast<int>(schematic::WheelBehavior::PanWithCtrlZoom));
        m_wheelCombo->addItem(tr("Scroll zooms directly (Mouse wheel CAD mode)"),
                              static_cast<int>(schematic::WheelBehavior::ZoomDirectly));
        navForm->addRow(tr("Scroll / Touchpad:"), m_wheelCombo);

        m_gridStepSpin = new QSpinBox(navGroup);
        m_gridStepSpin->setRange(10, 40);
        m_gridStepSpin->setSingleStep(5);
        m_gridStepSpin->setSuffix(tr(" units"));
        connect(m_gridStepSpin, QOverload<int>::of(&QSpinBox::valueChanged), this,
                &PreferencesDialog::refreshAppearancePreview);
        navForm->addRow(tr("Grid Step:"), m_gridStepSpin);

        m_gridStyleCombo = new QComboBox(navGroup);
        m_gridStyleCombo->addItem(tr("Dots (subtle CAD points)"),
                                  static_cast<int>(schematic::GridStyle::Dots));
        m_gridStyleCombo->addItem(tr("Lines (graph paper)"),
                                  static_cast<int>(schematic::GridStyle::Lines));
        m_gridStyleCombo->addItem(tr("None (clean canvas)"),
                                  static_cast<int>(schematic::GridStyle::None));
        connect(m_gridStyleCombo, qOverload<int>(&QComboBox::currentIndexChanged), this,
                &PreferencesDialog::refreshAppearancePreview);
        navForm->addRow(tr("Grid Style:"), m_gridStyleCombo);

        lay->addWidget(navGroup);

        auto *strokeGroup = new QGroupBox(tr("Line && Symbol Strokes"), page);
        auto *strokeForm = new QFormLayout(strokeGroup);

        m_wireWidthSpin = new QDoubleSpinBox(strokeGroup);
        m_wireWidthSpin->setRange(1.0, 5.0);
        m_wireWidthSpin->setSingleStep(0.25);
        m_wireWidthSpin->setDecimals(2);
        m_wireWidthSpin->setSuffix(tr(" px"));
        connect(m_wireWidthSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
                &PreferencesDialog::refreshAppearancePreview);
        strokeForm->addRow(tr("Wire Width:"), m_wireWidthSpin);

        m_symbolWidthScaleSpin = new QDoubleSpinBox(strokeGroup);
        m_symbolWidthScaleSpin->setRange(0.6, 2.0);
        m_symbolWidthScaleSpin->setSingleStep(0.1);
        m_symbolWidthScaleSpin->setDecimals(2);
        m_symbolWidthScaleSpin->setSuffix(QStringLiteral("x"));
        connect(m_symbolWidthScaleSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
                &PreferencesDialog::refreshAppearancePreview);
        strokeForm->addRow(tr("Symbol Stroke Scale:"), m_symbolWidthScaleSpin);

        lay->addWidget(strokeGroup);
        lay->addStretch(1);

        addCategory(tr("Schematic"), tr("Schematic Editor"),
                    tr("Grid geometry, scrolling/zooming interaction, and stroke thickness."),
                    QStringLiteral("draw-line"), QStringLiteral("view-grid"), page);
    }

    // =========================================================================
    // Page 2: Appearance & Colors (with Live Mini Preview)
    // =========================================================================
    {
        auto *page = new QWidget();
        auto *lay = new QVBoxLayout(page);
        lay->setContentsMargins(4, 4, 8, 4);
        lay->setSpacing(10);

        m_previewWidget = new AppearancePreviewWidget(page);
        lay->addWidget(m_previewWidget);

        // Application Theme & Global Font
        auto *themeFontGroup = new QGroupBox(tr("Application Theme && Font"), page);
        auto *tfForm = new QFormLayout(themeFontGroup);

        m_uiThemeCombo = new QComboBox(themeFontGroup);
        for (const auto &theme : AppTheme::availableThemes()) {
            const QString suffix = theme.id == AppTheme::defaultThemeId()
                                       ? tr(" (Default)")
                                       : QString();
            m_uiThemeCombo->addItem(theme.displayName + suffix, theme.id);
        }
        connect(m_uiThemeCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this]() {
            const QString tid = m_uiThemeCombo->currentData().toString();
            updateSwatchFallbacks(AppTheme::paletteForTheme(tid));
            refreshAppearancePreview();
        });
        tfForm->addRow(tr("UI Theme:"), m_uiThemeCombo);

        auto *fontRowW = new QWidget(themeFontGroup);
        auto *fontRow = new QHBoxLayout(fontRowW);
        fontRow->setContentsMargins(0, 0, 0, 0);
        fontRow->setSpacing(6);

        m_fontCombo = new QFontComboBox(fontRowW);
        m_fontCombo->setEditable(true);
        connect(m_fontCombo, &QFontComboBox::currentFontChanged, this,
                [this](const QFont &) { refreshAppearancePreview(); });

        m_fontSizeSpin = new QSpinBox(fontRowW);
        m_fontSizeSpin->setRange(7, 24);
        m_fontSizeSpin->setSuffix(tr(" pt"));
        connect(m_fontSizeSpin, QOverload<int>::of(&QSpinBox::valueChanged), this,
                &PreferencesDialog::refreshAppearancePreview);

        auto *resetFontBtn = new QPushButton(tr("0xProto"), fontRowW);
        resetFontBtn->setToolTip(tr("Reset font to default 0xProto (10 pt)"));
        connect(resetFontBtn, &QPushButton::clicked, this, [this]() {
            m_fontCombo->setCurrentFont(QFont(AppTheme::defaultFontFamily()));
            m_fontSizeSpin->setValue(AppTheme::defaultFontSize());
            refreshAppearancePreview();
        });

        fontRow->addWidget(m_fontCombo, 1);
        fontRow->addWidget(m_fontSizeSpin);
        fontRow->addWidget(resetFontBtn);
        tfForm->addRow(tr("Global Font:"), fontRowW);

        auto *fontNote = new QLabel(
            tr("Applies across the entire interface, editors, schematic labels, plots, and icons."),
            themeFontGroup);
        fontNote->setWordWrap(true);
        fontNote->setEnabled(false);
        tfForm->addRow(QString(), fontNote);
        lay->addWidget(themeFontGroup);

        // Preset buttons row
        auto *presetRow = new QHBoxLayout();
        presetRow->addWidget(new QLabel(tr("Canvas Color Presets:"), page));
        auto *sysPresetBtn = new QPushButton(tr("Active Theme"), page);
        auto *darkCadBtn = new QPushButton(tr("Dark CAD"), page);
        auto *lightPaperBtn = new QPushButton(tr("Light Paper"), page);
        connect(sysPresetBtn, &QPushButton::clicked, this, [this]() {
            applyAppearanceToWidgets(schematic::SchematicAppearance::systemThemePreset());
        });
        connect(darkCadBtn, &QPushButton::clicked, this, [this]() {
            applyAppearanceToWidgets(schematic::SchematicAppearance::darkCadPreset());
        });
        connect(lightPaperBtn, &QPushButton::clicked, this, [this]() {
            applyAppearanceToWidgets(schematic::SchematicAppearance::lightPaperPreset());
        });
        presetRow->addWidget(sysPresetBtn);
        presetRow->addWidget(darkCadBtn);
        presetRow->addWidget(lightPaperBtn);
        presetRow->addStretch(1);
        lay->addLayout(presetRow);

        const QPalette pal = palette();
        auto makeSwatch = [&](const QColor &fallback) {
            auto *btn = new ColorSwatchButton(fallback, page);
            btn->setOnChanged([this]() { refreshAppearancePreview(); });
            return btn;
        };

        auto *canvasColorsGroup = new QGroupBox(tr("Schematic Canvas Colors"), page);
        auto *cGrid = new QGridLayout(canvasColorsGroup);
        cGrid->setHorizontalSpacing(14);
        cGrid->setVerticalSpacing(6);

        m_bgColorBtn = makeSwatch(pal.color(QPalette::Base));
        m_gridColorBtn = makeSwatch(pal.color(QPalette::Text));
        m_wireColorBtn = makeSwatch(pal.color(QPalette::Link));
        m_junctionColorBtn = makeSwatch(pal.color(QPalette::Link));
        m_symbolColorBtn = makeSwatch(pal.color(QPalette::WindowText));
        m_textColorBtn = makeSwatch(pal.color(QPalette::WindowText));
        m_netLabelColorBtn = makeSwatch(pal.color(QPalette::Link));
        m_selectionColorBtn = makeSwatch(pal.color(QPalette::Highlight));
        m_crosshairColorBtn = makeSwatch(pal.color(QPalette::Highlight));

        cGrid->addWidget(new QLabel(tr("Background:"), canvasColorsGroup), 0, 0);
        cGrid->addWidget(m_bgColorBtn, 0, 1);
        cGrid->addWidget(new QLabel(tr("Grid:"), canvasColorsGroup), 0, 2);
        cGrid->addWidget(m_gridColorBtn, 0, 3);

        cGrid->addWidget(new QLabel(tr("Wires:"), canvasColorsGroup), 1, 0);
        cGrid->addWidget(m_wireColorBtn, 1, 1);
        cGrid->addWidget(new QLabel(tr("Junctions:"), canvasColorsGroup), 1, 2);
        cGrid->addWidget(m_junctionColorBtn, 1, 3);

        cGrid->addWidget(new QLabel(tr("Symbols:"), canvasColorsGroup), 2, 0);
        cGrid->addWidget(m_symbolColorBtn, 2, 1);
        cGrid->addWidget(new QLabel(tr("Labels & Values:"), canvasColorsGroup), 2, 2);
        cGrid->addWidget(m_textColorBtn, 2, 3);

        cGrid->addWidget(new QLabel(tr("Net Labels:"), canvasColorsGroup), 3, 0);
        cGrid->addWidget(m_netLabelColorBtn, 3, 1);
        cGrid->addWidget(new QLabel(tr("Selection:"), canvasColorsGroup), 3, 2);
        cGrid->addWidget(m_selectionColorBtn, 3, 3);

        cGrid->addWidget(new QLabel(tr("Crosshair Guide:"), canvasColorsGroup), 4, 0);
        cGrid->addWidget(m_crosshairColorBtn, 4, 1);
        lay->addWidget(canvasColorsGroup);

        // Optional card colors override
        auto *cardColorsGroup = new QGroupBox(tr("Cards (Code / TeX / Live Display)"), page);
        auto *cardLay = new QVBoxLayout(cardColorsGroup);

        m_overrideCardsCheck = new QCheckBox(
            tr("Override card colors (when unchecked, cards follow Kate / OS theme)"),
            cardColorsGroup);
        cardLay->addWidget(m_overrideCardsCheck);

        auto *cardGrid = new QGridLayout();
        const bool isDark = pal.color(QPalette::Base).lightness() < 128;
        const QColor defHdr = isDark ? pal.color(QPalette::Base).lighter(126)
                                     : pal.color(QPalette::Base).darker(106);
        m_cardBgBtn = makeSwatch(pal.color(QPalette::Base));
        m_cardHeaderBtn = makeSwatch(defHdr);
        m_cardBorderBtn = makeSwatch(pal.color(QPalette::Mid));
        m_cardTextBtn = makeSwatch(pal.color(QPalette::Text));

        cardGrid->addWidget(new QLabel(tr("Card Background:"), cardColorsGroup), 0, 0);
        cardGrid->addWidget(m_cardBgBtn, 0, 1);
        cardGrid->addWidget(new QLabel(tr("Header Background:"), cardColorsGroup), 0, 2);
        cardGrid->addWidget(m_cardHeaderBtn, 0, 3);
        cardGrid->addWidget(new QLabel(tr("Border:"), cardColorsGroup), 1, 0);
        cardGrid->addWidget(m_cardBorderBtn, 1, 1);
        cardGrid->addWidget(new QLabel(tr("Text & TeX SVG:"), cardColorsGroup), 1, 2);
        cardGrid->addWidget(m_cardTextBtn, 1, 3);
        cardLay->addLayout(cardGrid);

        connect(m_overrideCardsCheck, &QCheckBox::toggled, this, [this](bool on) {
            m_cardBgBtn->setEnabled(on);
            m_cardHeaderBtn->setEnabled(on);
            m_cardBorderBtn->setEnabled(on);
            m_cardTextBtn->setEnabled(on);
            refreshAppearancePreview();
        });
        lay->addWidget(cardColorsGroup);
        lay->addStretch(1);

        addCategory(tr("Appearance"), tr("Theme, Font & Schematic Colors"),
                    tr("Select the UI theme, global font (including icons), and schematic canvas colors."),
                    QStringLiteral("preferences-desktop-color"), QStringLiteral("color-management"),
                    page);
    }

    // =========================================================================
    // Page 3: Editor & Libraries
    // =========================================================================
    {
        auto *page = new QWidget();
        auto *lay = new QVBoxLayout(page);
        lay->setContentsMargins(4, 4, 8, 4);
        lay->setSpacing(12);

        auto *editorGroup = new QGroupBox(
            tr("Text Editor (%1)")
                .arg(textEditor ? textEditor->backendName() : tr("Unavailable")),
            page);
        auto *editorLay = new QVBoxLayout(editorGroup);

        auto *backendForm = new QFormLayout();
        m_editorBackendCombo = new QComboBox(editorGroup);
        m_editorBackendCombo->addItem(
            tr("Auto (KDE Kate if available, else Built-in Qt 6)"), QStringLiteral("auto"));
        m_editorBackendCombo->addItem(
            tr("Built-in Qucs-SE Code Editor (Qt 6 Kate-Style)"), QStringLiteral("builtin"));
        if (integrations::isKateEditorBackendAvailable()) {
            m_editorBackendCombo->addItem(
                tr("KDE Kate (KF6::TextEditor)"), QStringLiteral("kate"));
        }
        backendForm->addRow(tr("Editor Engine:"), m_editorBackendCombo);
        editorLay->addLayout(backendForm);

        auto *backendNote = new QLabel(
            integrations::isKateEditorBackendAvailable()
                ? tr("Engine changes take effect after restarting Qucs-SE.")
                : tr("Built-in Kate-style Qt 6 editor active (syntax highlighting, line numbers, "
                     "VI mode, Find/Replace, and autocompletion)."),
            editorGroup);
        backendNote->setWordWrap(true);
        backendNote->setEnabled(false);
        editorLay->addWidget(backendNote);

        m_viModeCheck =
            new QCheckBox(tr("Enable VI Input Mode (Vim keybindings)"), editorGroup);
        m_viModeCheck->setEnabled(m_supportsVi);
        editorLay->addWidget(m_viModeCheck);

        if (textEditor && textEditor->supportsNativeSettingsDialog()) {
            auto *editorConfigBtn =
                new QPushButton(tr("Open Editor Engine Settings..."), editorGroup);
            connect(editorConfigBtn, &QPushButton::clicked, this,
                    [this, textEditor]() { textEditor->openNativeSettingsDialog(this); });
            editorLay->addWidget(editorConfigBtn);
        }
        lay->addWidget(editorGroup);

        auto *symGroup = new QGroupBox(tr("Symbol Libraries"), page);
        auto *symLay = new QVBoxLayout(symGroup);
        auto *defaultDirLbl = new QLabel(
            tr("Default user symbols folder (always loaded): <code>%1</code><br>"
               "Project-local <code>&lt;project&gt;/symbols</code> is also loaded automatically.")
                .arg(core::SymbolLibrary::defaultUserSymbolsDir()),
            symGroup);
        defaultDirLbl->setWordWrap(true);
        symLay->addWidget(defaultDirLbl);

        m_symbolPathsList = new QListWidget(symGroup);
        m_symbolPathsList->setMinimumHeight(110);
        ScrollFadeOverlay::attach(m_symbolPathsList, 14);
        symLay->addWidget(m_symbolPathsList, 1);

        auto *symBtnRow = new QHBoxLayout();
        auto *addDirBtn = new QPushButton(tr("Add Library Folder..."), symGroup);
        auto *remDirBtn = new QPushButton(tr("Remove Selected"), symGroup);
        connect(addDirBtn, &QPushButton::clicked, this, [this]() {
            const QString dir =
                QFileDialog::getExistingDirectory(this, tr("Select Symbol Library Directory"));
            if (!dir.isEmpty() && m_symbolPathsList->findItems(dir, Qt::MatchExactly).isEmpty()) {
                m_symbolPathsList->addItem(dir);
            }
        });
        connect(remDirBtn, &QPushButton::clicked, this, [this]() {
            delete m_symbolPathsList->takeItem(m_symbolPathsList->currentRow());
        });
        symBtnRow->addWidget(addDirBtn);
        symBtnRow->addWidget(remDirBtn);
        symBtnRow->addStretch(1);
        symLay->addLayout(symBtnRow);
        lay->addWidget(symGroup, 1);

        addCategory(tr("Editor"), tr("Editor & Symbol Libraries"),
                    tr("Configure code editor behavior (VI mode, indentation, highlighting) and custom symbol libraries."),
                    QStringLiteral("kate"), QStringLiteral("accessories-text-editor"), page);
    }

    // =========================================================================
    // Page 4: Simulators & Tools (NGSpice, Xyce, SpiceOpus, Python, LaTeX)
    // =========================================================================
    {
        auto *page = new QWidget();
        auto *lay = new QVBoxLayout(page);
        lay->setContentsMargins(4, 4, 8, 4);
        lay->setSpacing(12);

        // SPICE CLI Simulators
        auto *spiceGroup = new QGroupBox(tr("SPICE Simulators (leave blank to auto-detect from PATH)"), page);
        auto *spiceLay = new QVBoxLayout(spiceGroup);
        auto *spiceForm = new QFormLayout();

        auto makeBinRow = [&](QLineEdit *&edit, const QString &placeholder,
                              const QString &engineId, const QString &dialogTitle) {
            auto *rowWidget = new QWidget(spiceGroup);
            auto *row = new QHBoxLayout(rowWidget);
            row->setContentsMargins(0, 0, 0, 0);
            row->setSpacing(4);
            edit = new QLineEdit(rowWidget);
            edit->setPlaceholderText(placeholder);
            auto *browseBtn = new QPushButton(tr("Browse..."), rowWidget);
            connect(browseBtn, &QPushButton::clicked, this, [this, edit, dialogTitle]() {
                const QString startDir =
                    edit->text().trimmed().isEmpty()
                        ? QDir::homePath()
                        : QFileInfo(edit->text().trimmed()).absolutePath();
                const QString file =
                    QFileDialog::getOpenFileName(this, dialogTitle, startDir, tr("Executable (*)"));
                if (!file.isEmpty()) {
                    edit->setText(file);
                }
            });
            auto *autoBtn = new QPushButton(tr("Auto"), rowWidget);
            autoBtn->setToolTip(tr("Auto-detect from PATH"));
            connect(autoBtn, &QPushButton::clicked, this, [edit, engineId]() {
                const auto info = simulation::SimulationEngineRegistry::detectCliEngine(engineId);
                edit->setText(info.available ? info.executablePath : QString());
            });
            row->addWidget(edit, 1);
            row->addWidget(browseBtn);
            row->addWidget(autoBtn);
            return rowWidget;
        };

        spiceForm->addRow(
            tr("NGSpice:"),
            makeBinRow(m_ngspicePathEdit, tr("Auto-detect (ngspice / ngspice_con.exe)"),
                       QStringLiteral("ngspice"), tr("Select NGSpice Executable")));
        spiceForm->addRow(
            tr("Xyce:"),
            makeBinRow(m_xycePathEdit, tr("Auto-detect (Xyce)"),
                       QStringLiteral("xyce"), tr("Select Xyce Executable")));
        spiceForm->addRow(
            tr("SpiceOpus:"),
            makeBinRow(m_spiceOpusPathEdit, tr("Auto-detect (spiceopus)"),
                       QStringLiteral("spiceopus"), tr("Select SpiceOpus Executable")));
        spiceLay->addLayout(spiceForm);

        auto *spiceTestRow = new QHBoxLayout();
        auto *testSpiceBtn = new QPushButton(tr("Test Simulators"), spiceGroup);
        connect(testSpiceBtn, &QPushButton::clicked, this, &PreferencesDialog::testSpiceSimulators);
        m_spiceStatusLabel = new QLabel(tr("Click 'Test Simulators' to verify executable paths."), spiceGroup);
        m_spiceStatusLabel->setWordWrap(true);
        spiceTestRow->addWidget(testSpiceBtn);
        spiceTestRow->addWidget(m_spiceStatusLabel, 1);
        spiceLay->addLayout(spiceTestRow);
        lay->addWidget(spiceGroup);

        // Python / Lcapy + LaTeX
        auto *pyGroup = new QGroupBox(tr("Python, Lcapy && LaTeX (MiKTeX / TeX Live)"), page);
        auto *pyLay = new QVBoxLayout(pyGroup);

        auto *pyHint = new QLabel(
            tr("Configure Python (with <b>lcapy</b>/<b>sympy</b>) and an optional LaTeX bin folder "
               "(containing <code>latex</code> & <code>dvisvgm</code>) when they are not in PATH.\n"
               "Note: Precompiled TeX and Lcapy tutorial blocks still display offline without LaTeX."),
            pyGroup);
        pyHint->setWordWrap(true);
        pyLay->addWidget(pyHint);

        auto *pyForm = new QFormLayout();

        // Python row
        auto *pyRowW = new QWidget(pyGroup);
        auto *pyRow = new QHBoxLayout(pyRowW);
        pyRow->setContentsMargins(0, 0, 0, 0);
        pyRow->setSpacing(4);
        m_pythonPathEdit = new QLineEdit(pyRowW);
        m_pythonPathEdit->setPlaceholderText(tr("Auto-detect (.venv / python3 / python.exe)"));
        auto *pyBrowseBtn = new QPushButton(tr("Browse..."), pyRowW);
        connect(pyBrowseBtn, &QPushButton::clicked, this, [this]() {
            const QString startDir =
                m_pythonPathEdit->text().trimmed().isEmpty()
                    ? (m_projectDir.isEmpty() ? QDir::homePath() : m_projectDir)
                    : QFileInfo(m_pythonPathEdit->text().trimmed()).absolutePath();
            const QString file = QFileDialog::getOpenFileName(
                this, tr("Select Python Interpreter"), startDir, tr("Python Executable (*)"));
            if (!file.isEmpty()) {
                m_pythonPathEdit->setText(file);
                testPythonEnvironment();
            }
        });
        auto *pyAutoBtn = new QPushButton(tr("Auto"), pyRowW);
        connect(pyAutoBtn, &QPushButton::clicked, this, [this]() {
            m_pythonPathEdit->setText(
                integrations::PythonBridge::detectBestPythonExecutable(m_projectDir));
            testPythonEnvironment();
        });
        pyRow->addWidget(m_pythonPathEdit, 1);
        pyRow->addWidget(pyBrowseBtn);
        pyRow->addWidget(pyAutoBtn);
        pyForm->addRow(tr("Python:"), pyRowW);

        // LaTeX bin folder row
        auto *texRowW = new QWidget(pyGroup);
        auto *texRow = new QHBoxLayout(texRowW);
        texRow->setContentsMargins(0, 0, 0, 0);
        texRow->setSpacing(4);
        m_latexDirEdit = new QLineEdit(texRowW);
        m_latexDirEdit->setPlaceholderText(
            tr("Auto-detect from PATH (or select MiKTeX / TeX Live bin folder)"));
        auto *texBrowseBtn = new QPushButton(tr("Browse..."), texRowW);
        connect(texBrowseBtn, &QPushButton::clicked, this, [this]() {
            const QString startDir = m_latexDirEdit->text().trimmed().isEmpty()
                                         ? QDir::homePath()
                                         : m_latexDirEdit->text().trimmed();
            const QString dir = QFileDialog::getExistingDirectory(
                this, tr("Select LaTeX / MiKTeX / TeX Live Binary Folder"), startDir);
            if (!dir.isEmpty()) {
                m_latexDirEdit->setText(dir);
            }
        });
        auto *texAutoBtn = new QPushButton(tr("Auto"), texRowW);
        connect(texAutoBtn, &QPushButton::clicked, this, [this]() {
            m_latexDirEdit->setText(integrations::PythonBridge::detectBestLatexBinDir());
        });
        texRow->addWidget(m_latexDirEdit, 1);
        texRow->addWidget(texBrowseBtn);
        texRow->addWidget(texAutoBtn);
        pyForm->addRow(tr("LaTeX Bin Folder:"), texRowW);

        pyLay->addLayout(pyForm);

        auto *pyTestRow = new QHBoxLayout();
        auto *pyTestBtn = new QPushButton(tr("Test Python && LaTeX"), pyGroup);
        connect(pyTestBtn, &QPushButton::clicked, this, &PreferencesDialog::testPythonEnvironment);
        pyTestRow->addWidget(pyTestBtn);
        pyTestRow->addStretch(1);
        pyLay->addLayout(pyTestRow);

        m_pythonStatusLabel = new QLabel(
            tr("Click 'Test Python & LaTeX' to inspect Python, Lcapy, SymPy, and latex/dvisvgm."),
            pyGroup);
        m_pythonStatusLabel->setWordWrap(true);
        pyLay->addWidget(m_pythonStatusLabel);

        lay->addWidget(pyGroup);
        lay->addStretch(1);

        addCategory(tr("Simulators"), tr("Simulators & External Tools"),
                    tr("Executable overrides for NGSpice, Xyce, SpiceOpus, Python/Lcapy, and TeX."),
                    QStringLiteral("system-run"), QStringLiteral("utilities-terminal"), page);
    }

    connect(m_sidebar, &QListWidget::currentRowChanged, this, [this, categories](int row) {
        if (row < 0 || row >= categories.size()) {
            return;
        }
        m_pages->setCurrentIndex(row);
        m_pageTitleLabel->setText(categories.at(row).header);
        m_pageDescLabel->setText(categories.at(row).desc);
    });

    // Bottom KDE-style button bar: Defaults (left) + OK / Apply / Cancel (right)
    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::RestoreDefaults | QDialogButtonBox::Ok | QDialogButtonBox::Apply |
            QDialogButtonBox::Cancel,
        this);
    if (auto *defBtn = buttons->button(QDialogButtonBox::RestoreDefaults)) {
        defBtn->setText(tr("Defaults"));
        connect(defBtn, &QPushButton::clicked, this, &PreferencesDialog::restoreDefaults);
    }
    if (auto *applyBtn = buttons->button(QDialogButtonBox::Apply)) {
        connect(applyBtn, &QPushButton::clicked, this,
                [this]() { emit preferencesApplied(preferences()); });
    }
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    outerLayout->addWidget(buttons);

    loadFromPreferences(current);
    m_sidebar->setCurrentRow(0);
}

void PreferencesDialog::loadFromPreferences(const AppPreferences &prefs) {
    m_showPaletteCheck->setChecked(prefs.showPaletteOnStart);
    m_showFilesCheck->setChecked(prefs.showFilesOnStart);
    m_showEditorCheck->setChecked(prefs.showEditorOnStart);
    m_showInspectorCheck->setChecked(prefs.showInspectorOnStart);
    m_showSimOutputCheck->setChecked(prefs.showSimOutputOnStart);
    m_showPlotCheck->setChecked(prefs.showPlotOnStart);
    m_autoShowSimCheck->setChecked(prefs.autoShowSimOutputOnRun);

    m_statusShowNgspiceCheck->setChecked(prefs.statusShowNgspiceVersion);
    m_statusShowCoordsCheck->setChecked(prefs.statusShowCoords);
    m_statusShowZoomCheck->setChecked(prefs.statusShowZoom);
    m_showScrollBarsCheck->setChecked(prefs.showScrollBars);
    if (m_languageCombo) {
        const int langIdx = m_languageCombo->findData(prefs.uiLanguage);
        m_languageCombo->setCurrentIndex(langIdx >= 0 ? langIdx : 0);
    }

    const int wheelIdx = m_wheelCombo->findData(static_cast<int>(prefs.wheelBehavior));
    if (wheelIdx >= 0) {
        m_wheelCombo->setCurrentIndex(wheelIdx);
    }
    m_gridStepSpin->setValue(prefs.gridStep);

    if (m_uiThemeCombo) {
        const QString normTheme = AppTheme::normalizeThemeId(prefs.uiTheme);
        const int themeIdx = m_uiThemeCombo->findData(normTheme);
        m_uiThemeCombo->setCurrentIndex(themeIdx >= 0 ? themeIdx : 0);
        updateSwatchFallbacks(AppTheme::paletteForTheme(normTheme));
    }
    if (m_fontCombo) {
        const QString resolvedFont = AppTheme::resolveFontFamily(prefs.fontFamily);
        m_fontCombo->setCurrentFont(QFont(resolvedFont));
    }
    if (m_fontSizeSpin) {
        m_fontSizeSpin->setValue(std::clamp(prefs.fontSize, 7, 24));
    }

    applyAppearanceToWidgets(prefs.appearance);

    if (m_editorBackendCombo) {
        const int ebIdx = m_editorBackendCombo->findData(prefs.editorBackend);
        m_editorBackendCombo->setCurrentIndex(ebIdx >= 0 ? ebIdx : 0);
    }
    m_viModeCheck->setChecked(m_supportsVi && prefs.kateViMode);
    m_symbolPathsList->clear();
    m_symbolPathsList->addItems(prefs.userSymbolPaths);

    m_ngspicePathEdit->setText(prefs.ngspiceExecutable);
    m_xycePathEdit->setText(prefs.xyceExecutable);
    m_spiceOpusPathEdit->setText(prefs.spiceOpusExecutable);
    m_pythonPathEdit->setText(prefs.pythonExecutable);
    m_latexDirEdit->setText(prefs.latexBinDir);
}

void PreferencesDialog::applyAppearanceToWidgets(const schematic::SchematicAppearance &app) {
    const int gsIdx = m_gridStyleCombo->findData(static_cast<int>(app.gridStyle));
    if (gsIdx >= 0) {
        m_gridStyleCombo->setCurrentIndex(gsIdx);
    }
    m_wireWidthSpin->setValue(app.wireWidth);
    m_symbolWidthScaleSpin->setValue(app.symbolWidthScale);

    m_bgColorBtn->setColor(app.background);
    m_gridColorBtn->setColor(app.gridColor);
    m_wireColorBtn->setColor(app.wireColor);
    m_junctionColorBtn->setColor(app.junctionColor);
    m_symbolColorBtn->setColor(app.symbolColor);
    m_textColorBtn->setColor(app.textColor);
    m_netLabelColorBtn->setColor(app.netLabelColor);
    m_selectionColorBtn->setColor(app.selectionColor);
    m_crosshairColorBtn->setColor(app.crosshairColor);

    m_overrideCardsCheck->setChecked(app.overrideCardColors);
    m_cardBgBtn->setColor(app.cardBackground);
    m_cardHeaderBtn->setColor(app.cardHeaderBackground);
    m_cardBorderBtn->setColor(app.cardBorder);
    m_cardTextBtn->setColor(app.cardText);

    m_cardBgBtn->setEnabled(app.overrideCardColors);
    m_cardHeaderBtn->setEnabled(app.overrideCardColors);
    m_cardBorderBtn->setEnabled(app.overrideCardColors);
    m_cardTextBtn->setEnabled(app.overrideCardColors);

    refreshAppearancePreview();
}

schematic::SchematicAppearance PreferencesDialog::collectAppearance() const {
    schematic::SchematicAppearance app;
    app.gridStyle = static_cast<schematic::GridStyle>(m_gridStyleCombo->currentData().toInt());
    app.wireWidth = m_wireWidthSpin->value();
    app.symbolWidthScale = m_symbolWidthScaleSpin->value();

    app.background = m_bgColorBtn->color();
    app.gridColor = m_gridColorBtn->color();
    app.wireColor = m_wireColorBtn->color();
    app.junctionColor = m_junctionColorBtn->color();
    app.symbolColor = m_symbolColorBtn->color();
    app.textColor = m_textColorBtn->color();
    app.netLabelColor = m_netLabelColorBtn->color();
    app.selectionColor = m_selectionColorBtn->color();
    app.crosshairColor = m_crosshairColorBtn->color();

    app.overrideCardColors = m_overrideCardsCheck->isChecked();
    app.cardBackground = m_cardBgBtn->color();
    app.cardHeaderBackground = m_cardHeaderBtn->color();
    app.cardBorder = m_cardBorderBtn->color();
    app.cardText = m_cardTextBtn->color();
    return app;
}

void PreferencesDialog::updateSwatchFallbacks(const QPalette &pal) {
    if (!m_bgColorBtn) {
        return;
    }
    m_bgColorBtn->setFallbackColor(pal.color(QPalette::Base));
    m_gridColorBtn->setFallbackColor(pal.color(QPalette::Text));
    m_wireColorBtn->setFallbackColor(pal.color(QPalette::Link));
    m_junctionColorBtn->setFallbackColor(pal.color(QPalette::Link));
    m_symbolColorBtn->setFallbackColor(pal.color(QPalette::WindowText));
    m_textColorBtn->setFallbackColor(pal.color(QPalette::WindowText));
    m_netLabelColorBtn->setFallbackColor(pal.color(QPalette::Link));
    m_selectionColorBtn->setFallbackColor(pal.color(QPalette::Highlight));
    m_crosshairColorBtn->setFallbackColor(pal.color(QPalette::Highlight));

    const bool isDark = pal.color(QPalette::Base).lightness() < 128;
    const QColor defHdr = isDark ? pal.color(QPalette::Base).lighter(126)
                                 : pal.color(QPalette::Base).darker(106);
    m_cardBgBtn->setFallbackColor(pal.color(QPalette::Base));
    m_cardHeaderBtn->setFallbackColor(defHdr);
    m_cardBorderBtn->setFallbackColor(pal.color(QPalette::Mid));
    m_cardTextBtn->setFallbackColor(pal.color(QPalette::Text));
}

void PreferencesDialog::refreshAppearancePreview() {
    if (m_previewWidget) {
        const QString tid = m_uiThemeCombo ? m_uiThemeCombo->currentData().toString()
                                           : AppTheme::defaultThemeId();
        const QString fFam = m_fontCombo ? m_fontCombo->currentFont().family()
                                         : AppTheme::defaultFontFamily();
        const int fSize = m_fontSizeSpin ? m_fontSizeSpin->value() : AppTheme::defaultFontSize();
        m_previewWidget->setPreviewState(collectAppearance(), m_gridStepSpin->value(),
                                         AppTheme::paletteForTheme(tid),
                                         AppTheme::buildFont(fFam, fSize));
    }
}

void PreferencesDialog::restoreDefaults() {
    AppPreferences def;
    loadFromPreferences(def);
}

void PreferencesDialog::testSpiceSimulators() {
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const auto ng = simulation::SimulationEngineRegistry::detectCliEngine(
        QStringLiteral("ngspice"), m_ngspicePathEdit->text().trimmed());
    const auto xy = simulation::SimulationEngineRegistry::detectCliEngine(
        QStringLiteral("xyce"), m_xycePathEdit->text().trimmed());
    const auto so = simulation::SimulationEngineRegistry::detectCliEngine(
        QStringLiteral("spiceopus"), m_spiceOpusPathEdit->text().trimmed());
    QApplication::restoreOverrideCursor();

    auto fmt = [](const QString &name, const simulation::SimulatorInfo &info) {
        if (!info.available) {
            return QObject::tr("%1: not found").arg(name);
        }
        return QObject::tr("%1: OK (%2)").arg(name, info.version.isEmpty() ? info.executablePath
                                                                           : info.version);
    };
    m_spiceStatusLabel->setText(QStringList{fmt(QStringLiteral("NGSpice"), ng),
                                            fmt(QStringLiteral("Xyce"), xy),
                                            fmt(QStringLiteral("SpiceOpus"), so)}
                                    .join(QStringLiteral("  |  ")));
}

void PreferencesDialog::testPythonEnvironment() {
    m_pythonStatusLabel->setText(tr("Probing Python & LaTeX environment..."));
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const integrations::PythonEnvironmentInfo info =
        integrations::PythonBridge::probeExecutableSync(m_pythonPathEdit->text().trimmed(), 4500,
                                                        m_latexDirEdit->text().trimmed());
    QApplication::restoreOverrideCursor();

    if (!info.available) {
        m_pythonStatusLabel->setText(tr("Error: %1").arg(info.errorMessage));
        return;
    }

    QStringList pkgBadges;
    for (const QString &name : {QStringLiteral("lcapy"), QStringLiteral("sympy"),
                                QStringLiteral("numpy"), QStringLiteral("scipy"),
                                QStringLiteral("matplotlib")}) {
        const QString ver = info.packages.value(name);
        pkgBadges << (ver.isEmpty() ? QStringLiteral("%1: missing").arg(name)
                                    : QStringLiteral("%1 %2").arg(name, ver));
    }
    const QString texStatus = (info.hasLatex && info.hasDvisvgm)
                                  ? tr("latex + dvisvgm ready")
                                  : tr("latex/dvisvgm missing (cached TeX SVGs still display offline)");
    m_pythonStatusLabel->setText(
        tr("OK — Python %1 (%2)\nPackages: %3\nLaTeX: %4")
            .arg(info.pythonVersion, info.executable, pkgBadges.join(QStringLiteral(", ")),
                 texStatus));
}

AppPreferences PreferencesDialog::preferences() const {
    AppPreferences prefs;
    prefs.wheelBehavior =
        static_cast<schematic::WheelBehavior>(m_wheelCombo->currentData().toInt());
    prefs.showScrollBars = m_showScrollBarsCheck->isChecked();
    prefs.uiLanguage =
        m_languageCombo ? m_languageCombo->currentData().toString() : QStringLiteral("system");
    prefs.uiTheme = m_uiThemeCombo ? m_uiThemeCombo->currentData().toString()
                                   : AppTheme::defaultThemeId();
    prefs.fontFamily = m_fontCombo ? m_fontCombo->currentFont().family()
                                   : AppTheme::defaultFontFamily();
    prefs.fontSize = m_fontSizeSpin ? m_fontSizeSpin->value() : AppTheme::defaultFontSize();
    prefs.gridStep = m_gridStepSpin->value();
    prefs.editorBackend = m_editorBackendCombo ? m_editorBackendCombo->currentData().toString()
                                               : QStringLiteral("auto");
    prefs.kateViMode = m_viModeCheck->isChecked();
    prefs.appearance = collectAppearance();

    prefs.showPaletteOnStart = m_showPaletteCheck->isChecked();
    prefs.showFilesOnStart = m_showFilesCheck->isChecked();
    prefs.showEditorOnStart = m_showEditorCheck->isChecked();
    prefs.showInspectorOnStart = m_showInspectorCheck->isChecked();
    prefs.showSimOutputOnStart = m_showSimOutputCheck->isChecked();
    prefs.showPlotOnStart = m_showPlotCheck->isChecked();
    prefs.autoShowSimOutputOnRun = m_autoShowSimCheck->isChecked();
    prefs.statusShowZoom = m_statusShowZoomCheck->isChecked();
    prefs.statusShowCoords = m_statusShowCoordsCheck->isChecked();
    prefs.statusShowNgspiceVersion = m_statusShowNgspiceCheck->isChecked();

    for (int i = 0; i < m_symbolPathsList->count(); ++i) {
        const QString p = m_symbolPathsList->item(i)->text().trimmed();
        if (!p.isEmpty()) {
            prefs.userSymbolPaths << p;
        }
    }
    prefs.ngspiceExecutable = m_ngspicePathEdit->text().trimmed();
    prefs.xyceExecutable = m_xycePathEdit->text().trimmed();
    prefs.spiceOpusExecutable = m_spiceOpusPathEdit->text().trimmed();
    prefs.pythonExecutable = m_pythonPathEdit->text().trimmed();
    prefs.latexBinDir = m_latexDirEdit->text().trimmed();
    return prefs;
}

} // namespace qucsse::app
