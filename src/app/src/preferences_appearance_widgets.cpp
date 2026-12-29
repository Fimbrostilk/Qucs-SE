#include "preferences_appearance_widgets.h"

#include "app_theme.h"

#include <QColorDialog>
#include <QEvent>
#include <QHBoxLayout>
#include <QIcon>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPushButton>
#include <QToolButton>

#include <algorithm>

namespace qucsse::app {

// =============================================================================
// ColorSwatchButton: compact color picker + reset-to-theme button
// =============================================================================
ColorSwatchButton::ColorSwatchButton(const QColor &fallbackColor, QWidget *parent)
    : QWidget(parent), m_fallbackColor(fallbackColor) {
    auto *lay = new QHBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(4);

    m_pickBtn = new QPushButton(this);
    m_pickBtn->setMinimumWidth(116);
    connect(m_pickBtn, &QPushButton::clicked, this, [this]() {
        const QColor init = m_color.isValid() ? m_color : m_fallbackColor;
        const QColor chosen = QColorDialog::getColor(init, this, tr("Select Color"));
        if (chosen.isValid()) {
            setColor(chosen);
            if (m_onChanged) {
                m_onChanged();
            }
        }
    });

    m_resetBtn = new QToolButton(this);
    m_resetBtn->setIcon(AppTheme::icon(QStringLiteral("edit-undo-reset")));
    m_resetBtn->setToolTip(tr("Use active theme default"));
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

void ColorSwatchButton::setColor(const QColor &c) {
    m_color = c;
    refreshVisual();
}

void ColorSwatchButton::setFallbackColor(const QColor &c) {
    m_fallbackColor = c;
    refreshVisual();
}

void ColorSwatchButton::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    if (event && (event->type() == QEvent::PaletteChange ||
                  event->type() == QEvent::FontChange ||
                  event->type() == QEvent::StyleChange)) {
        if (m_resetBtn) {
            m_resetBtn->setIcon(AppTheme::icon(QStringLiteral("edit-undo-reset")));
        }
        refreshVisual();
    }
}

void ColorSwatchButton::refreshVisual() {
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
                                         : tr("Theme"));
    m_resetBtn->setEnabled(m_color.isValid());
}

// =============================================================================
// AppearancePreviewWidget: live mini schematic rendered with current settings
// =============================================================================
AppearancePreviewWidget::AppearancePreviewWidget(QWidget *parent) : QWidget(parent) {
    setMinimumHeight(148);
    setMaximumHeight(160);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void AppearancePreviewWidget::setPreviewState(const schematic::SchematicAppearance &app,
                                              int gridStep,
                                              const QPalette &themePalette,
                                              const QFont &previewFont) {
    m_app = app;
    m_gridStep = std::clamp(gridStep, 10, 40);
    m_themePalette = themePalette;
    m_previewFont = previewFont;
    update();
}

void AppearancePreviewWidget::paintEvent(QPaintEvent *) {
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

    // Component text (scaled proportionally from configured global font size)
    const double basePt = m_previewFont.pointSizeF() > 0.0 ? m_previewFont.pointSizeF() : 10.0;
    QFont f = m_previewFont;
    f.setPointSizeF(std::clamp(basePt * 0.85, 6.5, 14.0));
    f.setBold(true);
    p.setFont(f);
    p.setPen(txtCol);
    p.drawText(QRectF(86.0, yMid - 44.0, 88.0, 17.0), Qt::AlignCenter, QStringLiteral("R1"));
    f.setBold(false);
    p.setFont(f);
    QColor valCol = txtCol;
    valCol.setAlphaF(0.82);
    p.setPen(valCol);
    p.drawText(QRectF(86.0, yMid - 28.0, 88.0, 16.0), Qt::AlignCenter, QStringLiteral("4.7k"));

    // Net label tag + leader
    const QPointF lblAnchor(210.0, yMid);
    const QPointF lblCenter(236.0, yMid - 24.0);
    p.setPen(QPen(lblCol, 1.2, Qt::DashLine));
    p.drawLine(lblAnchor, lblCenter);
    const QRectF tagRect(lblCenter.x() - 19.0, lblCenter.y() - 10.0, 38.0, 20.0);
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

        const QRectF cardR(r.right() - 170.0, 16.0, 154.0, 86.0);
        QPainterPath cp;
        cp.addRoundedRect(cardR, 5.0, 5.0);
        p.save();
        p.setClipPath(cp);
        p.fillRect(cardR, cBg);
        p.fillRect(QRectF(cardR.left(), cardR.top(), cardR.width(), 20.0), cHdr);
        p.setPen(QPen(cBrd, 1.0));
        p.drawLine(QPointF(cardR.left(), cardR.top() + 20.0),
                   QPointF(cardR.right(), cardR.top() + 20.0));
        f.setPointSizeF(std::clamp(basePt * 0.78, 6.0, 12.5));
        f.setBold(true);
        p.setFont(f);
        p.setPen(cTxt);
        p.drawText(QRectF(cardR.left() + 8.0, cardR.top(), cardR.width() - 16.0, 20.0),
                   Qt::AlignVCenter | Qt::AlignLeft, QStringLiteral("TeX  •  Card"));
        f.setBold(false);
        p.setFont(f);
        p.drawText(QRectF(cardR.left() + 10.0, cardR.top() + 24.0, cardR.width() - 20.0, 54.0),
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

} // namespace qucsse::app
