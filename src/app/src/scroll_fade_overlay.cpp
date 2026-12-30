#include "scroll_fade_overlay.h"

#include <QAbstractItemView>
#include <QAbstractScrollArea>
#include <QApplication>
#include <QEvent>
#include <QLinearGradient>
#include <QPainter>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QScrollBar>
#include <QTextEdit>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace qucsse::app {

ScrollFadeOverlay *ScrollFadeOverlay::attach(QAbstractScrollArea *area, int fadeExtentPx) {
    if (!area || !area->viewport()) {
        return nullptr;
    }
    if (auto *existing = area->viewport()->findChild<ScrollFadeOverlay *>(
            QStringLiteral("__qucsse_scroll_fade__"), Qt::FindDirectChildrenOnly)) {
        return existing;
    }
    return new ScrollFadeOverlay(area, fadeExtentPx);
}

ScrollFadeOverlay::ScrollFadeOverlay(QAbstractScrollArea *area, int fadeExtentPx)
    : QWidget(area->viewport()), m_area(area), m_fadeExtent(fadeExtentPx) {
    setObjectName(QStringLiteral("__qucsse_scroll_fade__"));
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setFocusPolicy(Qt::NoFocus);

    area->viewport()->installEventFilter(this);
    area->installEventFilter(this);

    if (auto *vb = area->verticalScrollBar()) {
        connect(vb, &QScrollBar::valueChanged, this, &ScrollFadeOverlay::syncGeometryAndUpdate);
        connect(vb, &QScrollBar::rangeChanged, this, &ScrollFadeOverlay::syncGeometryAndUpdate);
    }
    if (auto *hb = area->horizontalScrollBar()) {
        connect(hb, &QScrollBar::valueChanged, this, &ScrollFadeOverlay::syncGeometryAndUpdate);
        connect(hb, &QScrollBar::rangeChanged, this, &ScrollFadeOverlay::syncGeometryAndUpdate);
    }

    syncGeometryAndUpdate();
    show();
    raise();
}

bool ScrollFadeOverlay::eventFilter(QObject *watched, QEvent *event) {
    if (event->type() == QEvent::Wheel && m_area) {
        auto *we = static_cast<QWheelEvent *>(event);
        if (we->modifiers() & Qt::ShiftModifier) {
            if (QScrollBar *hb = m_area->horizontalScrollBar();
                hb && hb->maximum() > hb->minimum()) {
                const int pixDelta =
                    (we->pixelDelta().x() != 0) ? we->pixelDelta().x() : we->pixelDelta().y();
                const int angDelta =
                    (we->angleDelta().x() != 0) ? we->angleDelta().x() : we->angleDelta().y();
                if (pixDelta != 0 || angDelta != 0) {
                    int step = 0;
                    if (pixDelta != 0) {
                        step = pixDelta;
                    } else {
                        const int span = hb->maximum() - hb->minimum();
                        const int minStep = (span >= 80) ? 16 : 1;
                        const int baseStep = std::max(hb->singleStep(), minStep);
                        const int lines = std::max(1, QApplication::wheelScrollLines());
                        step = static_cast<int>(std::lround(
                            (static_cast<double>(angDelta) / 120.0) *
                            static_cast<double>(baseStep * lines)));
                        if (step == 0) {
                            step = (angDelta > 0) ? 1 : -1;
                        }
                    }
                    hb->setValue(hb->value() - step);
                    we->accept();
                    return true;
                }
            }
        }
    }

    switch (event->type()) {
    case QEvent::Resize:
    case QEvent::Show:
    case QEvent::LayoutRequest:
    case QEvent::ChildAdded:
    case QEvent::PaletteChange:
    case QEvent::ApplicationPaletteChange:
        syncGeometryAndUpdate();
        break;
    default:
        break;
    }
    return QWidget::eventFilter(watched, event);
}

void ScrollFadeOverlay::syncGeometryAndUpdate() {
    if (!m_area || !m_area->viewport()) {
        return;
    }
    const QRect vpRect = m_area->viewport()->rect();
    if (geometry() != vpRect) {
        setGeometry(vpRect);
    }
    raise();
    update();
}

void ScrollFadeOverlay::paintEvent(QPaintEvent *) {
    if (!m_area || !m_area->viewport()) {
        return;
    }

    const QScrollBar *vb = m_area->verticalScrollBar();
    const QScrollBar *hb = m_area->horizontalScrollBar();

    const bool canUp = vb && vb->maximum() > vb->minimum() && vb->value() > vb->minimum();
    const bool canDown = vb && vb->maximum() > vb->minimum() && vb->value() < vb->maximum();
    const bool canLeft = hb && hb->maximum() > hb->minimum() && hb->value() > hb->minimum();
    const bool canRight = hb && hb->maximum() > hb->minimum() && hb->value() < hb->maximum();

    if (!canUp && !canDown && !canLeft && !canRight) {
        return;
    }

    const QPalette pal = m_area->viewport()->palette();
    QColor baseColor;
    if (qobject_cast<QAbstractItemView *>(m_area) || qobject_cast<QPlainTextEdit *>(m_area) ||
        qobject_cast<QTextEdit *>(m_area)) {
        baseColor = pal.color(QPalette::Base);
    } else if (qobject_cast<QScrollArea *>(m_area)) {
        baseColor = pal.color(QPalette::Window);
    } else {
        baseColor = pal.color(m_area->viewport()->backgroundRole());
    }

    QColor solidEdge = baseColor;
    solidEdge.setAlpha(232);
    QColor midEdge = baseColor;
    midEdge.setAlpha(135);
    QColor clearEdge = baseColor;
    clearEdge.setAlpha(0);

    QColor accentLine = pal.color(QPalette::Text);
    accentLine.setAlpha(52);

    const int w = width();
    const int h = height();
    const int extV = std::min(m_fadeExtent, std::max(8, h / 4));
    const int extH = std::min(m_fadeExtent, std::max(8, w / 4));

    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, false);

    if (canUp) {
        QLinearGradient grad(0, 0, 0, extV);
        grad.setColorAt(0.0, solidEdge);
        grad.setColorAt(0.45, midEdge);
        grad.setColorAt(1.0, clearEdge);
        p.fillRect(0, 0, w, extV, grad);
        p.fillRect(0, 0, w, 1, accentLine);
    }

    if (canDown) {
        QLinearGradient grad(0, h, 0, h - extV);
        grad.setColorAt(0.0, solidEdge);
        grad.setColorAt(0.45, midEdge);
        grad.setColorAt(1.0, clearEdge);
        p.fillRect(0, h - extV, w, extV, grad);
        p.fillRect(0, h - 1, w, 1, accentLine);
    }

    if (canLeft) {
        QLinearGradient grad(0, 0, extH, 0);
        grad.setColorAt(0.0, solidEdge);
        grad.setColorAt(0.45, midEdge);
        grad.setColorAt(1.0, clearEdge);
        p.fillRect(0, 0, extH, h, grad);
        p.fillRect(0, 0, 1, h, accentLine);
    }

    if (canRight) {
        QLinearGradient grad(w, 0, w - extH, 0);
        grad.setColorAt(0.0, solidEdge);
        grad.setColorAt(0.45, midEdge);
        grad.setColorAt(1.0, clearEdge);
        p.fillRect(w - extH, 0, extH, h, grad);
        p.fillRect(w - 1, 0, 1, h, accentLine);
    }
}

} // namespace qucsse::app
