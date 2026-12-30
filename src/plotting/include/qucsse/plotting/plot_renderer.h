#pragma once

#include "qucsse/plotting/plot_model.h"

#include <QList>
#include <QPair>
#include <QPalette>
#include <QPointF>
#include <QRectF>
#include <QString>

class QPainter;

namespace qucsse::plotting {

struct CursorOverlayState {
    bool enabled = false;
    double x1 = 0.0;
    double x2 = 0.0;
    int activePaneIndex = 0;
    int activeTraceIndex = 0;
    QString selectedMarkerId;
};

struct RenderedMarkerHit {
    QString markerId;
    int markerIndex = -1;
    QPointF anchorPos;
    QRectF boxRect;
};

struct PlotRenderLayout {
    QList<QRectF> paneRects;
    double xMin = 0.0;
    double xMax = 1.0;
    bool xLog = false;
    QList<QPair<double, double>> xRanges;
    QList<bool> xLogs;
    QList<QPair<double, double>> yRanges;
    QList<bool> yLogs;
    QList<RenderedMarkerHit> markerHits;
    QPointF polarCenter;
    qreal polarRadius = 0.0;
    double polarMaxMag = 1.0;

    double xMinForPane(int paneIndex) const {
        return (paneIndex >= 0 && paneIndex < xRanges.size()) ? xRanges.at(paneIndex).first : xMin;
    }
    double xMaxForPane(int paneIndex) const {
        return (paneIndex >= 0 && paneIndex < xRanges.size()) ? xRanges.at(paneIndex).second : xMax;
    }
    bool xLogForPane(int paneIndex) const {
        return (paneIndex >= 0 && paneIndex < xLogs.size()) ? xLogs.at(paneIndex) : xLog;
    }

    double dataToScreenX(double x, const QRectF &paneRect, int paneIndex = -1) const;
    double screenToDataX(double sx, const QRectF &paneRect, int paneIndex = -1) const;
    double dataToScreenY(double y, int paneIndex) const;
    double screenToDataY(double sy, int paneIndex) const;
    int paneAtY(double sy) const;
};

class PlotRenderer {
public:
    static PlotRenderLayout render(QPainter *painter,
                                   const QRectF &targetRect,
                                   const PlotFigureConfig &config,
                                   const EvaluatedFigure &evaluated,
                                   const QPalette &systemPalette,
                                   const CursorOverlayState &cursors = {},
                                   const QRectF &zoomSelectionRect = {});
};

} // namespace qucsse::plotting
