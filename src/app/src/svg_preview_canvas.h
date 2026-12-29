#pragma once

#include <QPainter>
#include <QPalette>
#include <QString>
#include <QWidget>

#include <algorithm>
#include <cmath>

#ifdef QUCSSE_HAVE_QT_SVG
#include <QSvgRenderer>
#endif

namespace qucsse::app {

class SvgPreviewCanvas : public QWidget {
    Q_OBJECT

public:
    explicit SvgPreviewCanvas(QWidget *parent = nullptr) : QWidget(parent) {
        setSizePolicy(QSizePolicy::MinimumExpanding, QSizePolicy::MinimumExpanding);
    }

    void setMaxRenderHeight(int maxHeight) {
        m_maxRenderHeight = maxHeight;
        recomputeLayoutSize();
    }

    void setFitToWidth(bool fit) {
        m_fitToWidth = fit;
        recomputeLayoutSize();
    }

    void setTargetViewportWidth(int viewportWidth) {
        if (viewportWidth <= 0 || viewportWidth == m_targetViewportWidth) {
            return;
        }
        m_targetViewportWidth = viewportWidth;
        recomputeLayoutSize();
    }

    void setSvgData(const QByteArray &svgBytes, double scale = 1.35) {
        m_errorMessage.clear();
        m_baseScale = scale;
#ifdef QUCSSE_HAVE_QT_SVG
        m_valid = !svgBytes.isEmpty() && m_renderer.load(svgBytes);
#else
        Q_UNUSED(svgBytes);
        m_valid = false;
        m_errorMessage = tr("Qt6::Svg was not enabled at build time.");
#endif
        recomputeLayoutSize();
    }

    void setPlaceholder(const QString &message) {
        m_valid = false;
        m_errorMessage = message;
        recomputeLayoutSize();
    }

    bool hasSvg() const { return m_valid; }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.fillRect(rect(), palette().base());

#ifdef QUCSSE_HAVE_QT_SVG
        if (m_valid && m_renderer.isValid()) {
            const QSizeF defSize = m_renderer.defaultSize();
            const QSizeF targetSize = defSize * m_effectiveScale;
            const QPointF topLeft((width() - targetSize.width()) * 0.5,
                                  (height() - targetSize.height()) * 0.5);
            m_renderer.render(&p, QRectF(topLeft, targetSize));
            return;
        }
#endif
        p.setPen(palette().color(QPalette::PlaceholderText));
        p.drawText(rect().adjusted(10, 8, -10, -8), Qt::AlignCenter | Qt::TextWordWrap,
                   m_errorMessage.isEmpty() ? tr("No SVG preview rendered yet.") : m_errorMessage);
    }

private:
    void recomputeLayoutSize() {
        const int pad = 20;
#ifdef QUCSSE_HAVE_QT_SVG
        if (m_valid && m_renderer.isValid()) {
            const QSizeF defSize = m_renderer.defaultSize();
            if (m_fitToWidth && m_targetViewportWidth > 40 && defSize.width() > 1.0) {
                const double availW = static_cast<double>(std::max(80, m_targetViewportWidth - pad));
                m_effectiveScale = std::clamp(availW / defSize.width(), 0.20, 3.5);
                const int w = std::max(
                    m_targetViewportWidth,
                    static_cast<int>(std::ceil(defSize.width() * m_effectiveScale)) + pad);
                int h = std::max(
                    72, static_cast<int>(std::ceil(defSize.height() * m_effectiveScale)) + pad);
                if (m_maxRenderHeight > 0 && h > m_maxRenderHeight) {
                    h = m_maxRenderHeight;
                    const double maxContentH = static_cast<double>(std::max(24, h - pad));
                    m_effectiveScale = std::min(m_effectiveScale, maxContentH / defSize.height());
                }
                setFixedSize(w, h);
            } else {
                m_effectiveScale = m_baseScale;
                int w = std::max(
                    120, static_cast<int>(std::ceil(defSize.width() * m_effectiveScale)) + pad);
                int h = std::max(
                    60, static_cast<int>(std::ceil(defSize.height() * m_effectiveScale)) + pad);
                if (m_maxRenderHeight > 0 && h > m_maxRenderHeight && defSize.height() > 1.0) {
                    h = m_maxRenderHeight;
                    const double maxContentH = static_cast<double>(std::max(24, h - pad));
                    m_effectiveScale = std::min(m_effectiveScale, maxContentH / defSize.height());
                    w = std::max(
                        120, static_cast<int>(std::ceil(defSize.width() * m_effectiveScale)) + pad);
                }
                setFixedSize(w, h);
            }
            update();
            return;
        }
#endif
        m_effectiveScale = m_baseScale;
        const int w = (m_fitToWidth && m_targetViewportWidth > 80) ? m_targetViewportWidth : 320;
        setFixedSize(w, 72);
        update();
    }

#ifdef QUCSSE_HAVE_QT_SVG
    QSvgRenderer m_renderer;
#endif
    bool m_valid = false;
    bool m_fitToWidth = false;
    int m_targetViewportWidth = 0;
    int m_maxRenderHeight = 0;
    double m_baseScale = 1.35;
    double m_effectiveScale = 1.35;
    QString m_errorMessage;
};

} // namespace qucsse::app
