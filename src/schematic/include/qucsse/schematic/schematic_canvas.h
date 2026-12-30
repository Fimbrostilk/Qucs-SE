#pragma once

#include "qucsse/core/schematic_document.h"
#include "qucsse/core/symbol_library.h"
#include "qucsse/plotting/calculation_engine.h"
#include "qucsse/schematic/code_syntax_highlighter.h"
#include "qucsse/schematic/schematic_appearance.h"
#include "qucsse/simulation/simulation_dataset.h"

#include <QGraphicsView>
#include <QMap>
#include <QPoint>
#include <QPointF>
#include <QSet>
#include <QString>
#include <QUndoStack>

class QGraphicsLineItem;

namespace qucsse::schematic {

class CodeBlockGraphicsItem;
class ComponentGraphicsItem;
class ComponentTextGraphicsItem;
class EmbeddedPlotGraphicsItem;
class NetLabelGraphicsItem;
class NetLabelTagGraphicsItem;
class SymbolicCardGraphicsItem;

enum class EditorMode {
    Select,
    PlaceComponent,
    DrawWire,
    PlaceLabel,
    PlaceCodeBlock,
    PlaceSymbolicCard,
    MoveText,
    Probe,
};

enum class WheelBehavior {
    PanWithCtrlZoom,
    ZoomDirectly,
};

class SchematicCanvas : public QGraphicsView {
    Q_OBJECT

public:
    explicit SchematicCanvas(QWidget *parent = nullptr);
    ~SchematicCanvas() override;

    void setSymbolLibrary(const core::SymbolLibrary *library);
    const core::SymbolLibrary *symbolLibrary() const { return m_symbolLibrary; }

    void setCodeSyntaxProvider(const ICodeSyntaxProvider *provider);
    void refreshCodeBlockThemes();
    void refreshTypographyAndTheme();

    const core::SchematicDocument &document() const { return m_document; }
    core::SchematicDocument &mutableDocument() { return m_document; }
    void setDocument(core::SchematicDocument doc);

    QUndoStack *undoStack() const { return m_undoStack; }
    bool isModified() const;
    void markClean();
    const simulation::SimulationDataset &simulationDataset() const { return m_simulationDataset; }

    EditorMode editorMode() const { return m_mode; }
    double zoomFactor() const { return m_zoomFactor; }
    int gridStep() const { return m_gridStep; }
    void setGridStep(int step);

    WheelBehavior wheelBehavior() const { return m_wheelBehavior; }
    void setWheelBehavior(WheelBehavior behavior);

    bool scrollBarsVisible() const { return m_scrollBarsVisible; }
    void setScrollBarsVisible(bool visible);

    const SchematicAppearance &appearance() const { return m_appearance; }
    void setAppearance(const SchematicAppearance &appearance);

    QString selectedComponentId() const;
    QString selectedLabelId() const;
    QString selectedCodeBlockId() const;
    QString selectedSymbolicCardId() const;

    void updateComponentProperties(const QString &compId,
                                   const QString &designator,
                                   const QMap<QString, QString> &params);
    void updateComponentInstance(const core::ComponentInstance &updated, bool mergeable = false);
    void updateCodeBlockInstance(const core::CodeBlockInstance &updated, bool mergeable = false);
    void updateLabelName(const QString &labelId, const QString &name, bool mergeable = false);
    void updateDocumentMetadata(const QString &title,
                                const QStringList &directives,
                                bool mergeable = false);
    void updateDocumentTitle(const QString &title, bool mergeable = false);
    void setSimulationDataset(const simulation::SimulationDataset &dataset);
    void setSimulationOutput(const simulation::SimulationDataset &dataset, const QString &rawLog);
    void setRawSimulationOutput(const QString &rawLog);
    void addEmbeddedPlot(const QJsonObject &figureJson);
    void resizeEmbeddedPlot(const QString &plotId, const QSizeF &newSize);
    void updateEmbeddedPlotFigure(const QString &plotId, const QJsonObject &newFigureJson);
    void addCodeBlockAtSuggestedPos(core::CodeBlockInstance block);
    void addSymbolicCard(core::SymbolicCardInstance card);
    void addSymbolicCardAtSuggestedPos(core::SymbolicCardInstance card);
    void updateSymbolicCardInstance(const core::SymbolicCardInstance &updated,
                                    bool mergeable = false);
    void setSymbolicCardCachedSvg(const QString &cardId, const QString &svg);
    void setSymbolicCardLiveOutput(const QString &cardId,
                                   const QString &summaryText,
                                   const QString &latex,
                                   const QString &svg,
                                   const QString &runtimeStatus = QString());

    // Called by QUndoCommand subclasses after mutating m_document.
    void notifyDocumentMutated(const QSet<QString> &preserveSelectionIds = {});

public slots:
    void zoomIn();
    void zoomOut();
    void resetView();

    void setSelectMode();
    void startPlaceComponent(const QString &symbolId);
    void startPlaceCodeBlock(const QString &title = QStringLiteral("SPICE Directives"),
                             const QString &initialCode = QStringLiteral(".tran 5u 2m"),
                             core::CodeBlockPlacement placement = core::CodeBlockPlacement::Footer,
                             const QString &kind = QStringLiteral("spice_code"));
    void startPlaceLcapyBlock(const QString &title, const QString &initialCode);
    void startPlaceLiveDisplay(const QString &mode = QStringLiteral("live_raw"),
                               const QString &title = QStringLiteral("Results Display"),
                               const QString &targetFilter = QString(),
                               const QString &variablesText = QString());
    void startPlaceTexBlock();
    void startDrawWire();
    void startPlaceLabel();
    void startMoveTextMode();
    void startProbeMode();

    void rotateSelected();
    void mirrorSelected();
    void deleteSelected();

signals:
    void cursorPositionChanged(const QPointF &scenePos);
    void zoomChanged(double factor);
    void documentChanged();
    void modifiedChanged(bool modified);
    void selectionChanged();
    void editorModeChanged(qucsse::schematic::EditorMode mode, const QString &hint);
    void componentDoubleClicked(const QString &componentId);
    void labelDoubleClicked(const QString &labelId);
    void codeBlockDoubleClicked(const QString &codeBlockId);
    void symbolicCardDoubleClicked(const QString &cardId);
    void texBlockPlacementRequested(const QPointF &scenePos);
    void embeddedPlotDoubleClicked(const QString &embeddedPlotId);
    void netProbed(const QString &netName);
    void componentCurrentProbed(const QString &designator);

protected:
    bool viewportEvent(QEvent *event) override;
    void drawBackground(QPainter *painter, const QRectF &rect) override;
    void drawForeground(QPainter *painter, const QRectF &rect) override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void applyModeCursor();
    bool shouldShowCrosshair() const;
    void applyZoomFactor(double factor);
    QPointF snapToGrid(const QPointF &pt) const;
    QPointF snapToStep(const QPointF &pt, int step) const;
    void rebuildScene(const QSet<QString> &preserveSelectionIds = {});
    void rebuildJunctions();
    void clearInteractivePreviews();
    void updateGhostComponent(const QPointF &scenePos);
    void updateGhostLabel(const QPointF &scenePos);
    void updateGhostCodeBlock(const QPointF &scenePos);
    void updateGhostSymbolicCard(const QPointF &scenePos);
    void updateWirePreview(const QPointF &scenePos);
    void refreshLiveResults();
    void updateLiveVarsCards();
    void updateLiveRawCards();
    QPointF suggestItemPosition(const QPointF &emptyFallback,
                                bool placeBelow = false,
                                qreal offset = 40.0) const;
    QSet<QString> currentSelectedIds() const;
    ComponentTextGraphicsItem *findTextItemByComponentId(const QString &compId) const;
    NetLabelTagGraphicsItem *findTagItemByLabelId(const QString &labelId) const;
    void normalizeMultiSelection();

    core::SchematicDocument m_document;
    const core::SymbolLibrary *m_symbolLibrary = nullptr;
    const ICodeSyntaxProvider *m_codeSyntaxProvider = nullptr;
    simulation::SimulationDataset m_simulationDataset;
    QString m_rawSimulationLog;
    plotting::CalculationContext m_calcContext;
    QUndoStack *m_undoStack = nullptr;

    EditorMode m_mode = EditorMode::Select;
    WheelBehavior m_wheelBehavior = WheelBehavior::PanWithCtrlZoom;
    SchematicAppearance m_appearance;
    bool m_scrollBarsVisible = true;
    int m_gridStep = 20;
    double m_zoomFactor = 1.0;

    bool m_panning = false;
    QPoint m_lastPanPoint;

    // PlaceComponent state
    QString m_placeSymbolId;
    int m_placeRotation = 0;
    bool m_placeMirrorX = false;
    ComponentGraphicsItem *m_ghostItem = nullptr;
    ComponentTextGraphicsItem *m_ghostTextItem = nullptr;

    // PlaceLabel preview state
    NetLabelGraphicsItem *m_ghostLabelAnchor = nullptr;
    NetLabelTagGraphicsItem *m_ghostLabelTag = nullptr;

    // PlaceCodeBlock / PlaceSymbolicCard state
    core::CodeBlockInstance m_placeCodeBlockTemplate;
    CodeBlockGraphicsItem *m_ghostCodeBlock = nullptr;
    core::SymbolicCardInstance m_placeSymbolicCardTemplate;
    SymbolicCardGraphicsItem *m_ghostSymbolicCard = nullptr;

    // Interactive resize state for EmbeddedPlot & SymbolicCard items
    enum class ResizeTarget { None, EmbeddedPlot, SymbolicCard };
    ResizeTarget m_resizeTarget = ResizeTarget::None;
    QString m_resizingItemId;
    QSizeF m_resizeStartSize;
    QPointF m_resizeStartScenePos;
    EmbeddedPlotGraphicsItem *m_resizingPlotItem = nullptr;
    SymbolicCardGraphicsItem *m_resizingCardItem = nullptr;

    // Interactive persistent marker drag state on EmbeddedPlot items
    enum class EmbeddedMarkerDrag { None, Box, Anchor };
    EmbeddedMarkerDrag m_markerDragMode = EmbeddedMarkerDrag::None;
    QString m_markerDragPlotId;
    int m_markerDragIndex = -1;
    QPointF m_markerDragStartLocalPos;
    QPointF m_markerDragStartOffset;
    EmbeddedPlotGraphicsItem *m_markerDragPlotItem = nullptr;

    // DrawWire state
    bool m_wireDrawing = false;
    bool m_wireHorizontalFirst = true;
    QPointF m_wireStart;
    QGraphicsLineItem *m_wirePreview1 = nullptr;
    QGraphicsLineItem *m_wirePreview2 = nullptr;

    // MoveText (Ctrl+K) state (supports both component labels & net label tags)
    QString m_movingTextId;
    bool m_movingIsNetLabel = false;
    QPointF m_movingTextOldOffset;
    ComponentTextGraphicsItem *m_movingCompTextItem = nullptr;
    NetLabelTagGraphicsItem *m_movingLabelTagItem = nullptr;

    // Drag tracking for Undo & full-canvas crosshair guide
    bool m_trackingMove = false;
    bool m_hasCrosshairPos = false;
    QPointF m_crosshairScenePos;
};

} // namespace qucsse::schematic
