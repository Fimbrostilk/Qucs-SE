#pragma once

#include "qucsse/core/schematic_document.h"
#include "qucsse/core/symbol_library.h"

#include <QGraphicsView>
#include <QMap>
#include <QPoint>
#include <QPointF>
#include <QSet>
#include <QString>
#include <QUndoStack>

class QGraphicsLineItem;

namespace qucsse::schematic {

class ComponentGraphicsItem;

enum class EditorMode {
    Select,
    PlaceComponent,
    DrawWire,
    PlaceLabel,
};

class SchematicCanvas : public QGraphicsView {
    Q_OBJECT

public:
    explicit SchematicCanvas(QWidget *parent = nullptr);

    void setSymbolLibrary(const core::SymbolLibrary *library);
    const core::SymbolLibrary *symbolLibrary() const { return m_symbolLibrary; }

    const core::SchematicDocument &document() const { return m_document; }
    core::SchematicDocument &mutableDocument() { return m_document; }
    void setDocument(core::SchematicDocument doc);

    QUndoStack *undoStack() const { return m_undoStack; }

    EditorMode editorMode() const { return m_mode; }
    double zoomFactor() const { return m_zoomFactor; }
    int gridStep() const { return m_gridStep; }
    void setGridStep(int step);

    QString selectedComponentId() const;
    QString selectedLabelId() const;

    void updateComponentProperties(const QString &compId,
                                   const QString &designator,
                                   const QMap<QString, QString> &params);
    void updateLabelName(const QString &labelId, const QString &name);
    void updateDocumentMetadata(const QString &title, const QStringList &directives);

    // Called by QUndoCommand subclasses after mutating m_document.
    void notifyDocumentMutated(const QSet<QString> &preserveSelectionIds = {});

public slots:
    void zoomIn();
    void zoomOut();
    void resetView();

    void setSelectMode();
    void startPlaceComponent(const QString &symbolId);
    void startDrawWire();
    void startPlaceLabel();

    void rotateSelected();
    void mirrorSelected();
    void deleteSelected();

signals:
    void cursorPositionChanged(const QPointF &scenePos);
    void zoomChanged(double factor);
    void documentChanged();
    void selectionChanged();
    void editorModeChanged(qucsse::schematic::EditorMode mode, const QString &hint);

protected:
    void drawBackground(QPainter *painter, const QRectF &rect) override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void applyZoomFactor(double factor);
    QPointF snapToGrid(const QPointF &pt) const;
    void rebuildScene(const QSet<QString> &preserveSelectionIds = {});
    void rebuildJunctions();
    void clearInteractivePreviews();
    void updateGhostComponent(const QPointF &scenePos);
    void updateWirePreview(const QPointF &scenePos);

    core::SchematicDocument m_document;
    const core::SymbolLibrary *m_symbolLibrary = nullptr;
    QUndoStack *m_undoStack = nullptr;

    EditorMode m_mode = EditorMode::Select;
    int m_gridStep = 20;
    double m_zoomFactor = 1.0;

    bool m_panning = false;
    QPoint m_lastPanPoint;

    // PlaceComponent state
    QString m_placeSymbolId;
    int m_placeRotation = 0;
    bool m_placeMirrorX = false;
    ComponentGraphicsItem *m_ghostItem = nullptr;

    // DrawWire state
    bool m_wireDrawing = false;
    bool m_wireHorizontalFirst = true;
    QPointF m_wireStart;
    QGraphicsLineItem *m_wirePreview1 = nullptr;
    QGraphicsLineItem *m_wirePreview2 = nullptr;

    // Drag tracking for Undo
    bool m_trackingMove = false;
};

} // namespace qucsse::schematic
