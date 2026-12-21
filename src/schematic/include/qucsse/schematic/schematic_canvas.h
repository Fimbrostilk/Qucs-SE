#pragma once

#include <QGraphicsView>
#include <QPoint>
#include <QPointF>

namespace qucsse::schematic {

class SchematicCanvas : public QGraphicsView {
    Q_OBJECT

public:
    explicit SchematicCanvas(QWidget *parent = nullptr);

    double zoomFactor() const;
    int gridStep() const;
    void setGridStep(int step);

public slots:
    void zoomIn();
    void zoomOut();
    void resetView();

signals:
    void cursorPositionChanged(const QPointF &scenePos);
    void zoomChanged(double factor);

protected:
    void drawBackground(QPainter *painter, const QRectF &rect) override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void applyZoomFactor(double factor);

    int m_gridStep = 20;
    double m_zoomFactor = 1.0;
    bool m_panning = false;
    QPoint m_lastPanPoint;
};

} // namespace qucsse::schematic
