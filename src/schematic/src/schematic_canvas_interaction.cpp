#include "qucsse/schematic/schematic_canvas.h"

#include "qucsse/core/netlist_generator.h"
#include "schematic_items.h"
#include "undo_commands.h"

#include <QEnterEvent>
#include <QEvent>
#include <QFocusEvent>
#include <QGesture>
#include <QGestureEvent>
#include <QGraphicsLineItem>
#include <QGraphicsScene>
#include <QInputDialog>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QPen>
#include <QPinchGesture>
#include <QScrollBar>
#include <QWheelEvent>

#include <algorithm>

namespace qucsse::schematic {

namespace {

constexpr double kZoomStepFactor = 1.15;
constexpr int kTextSnapStep = 5;

template <typename T>
void removeAndDelete(QGraphicsScene *scene, T *&ptr) {
    if (ptr) {
        if (scene) {
            scene->removeItem(ptr);
        }
        delete ptr;
        ptr = nullptr;
    }
}

bool rememberDragStartForItem(QGraphicsItem *item) {
    switch (static_cast<ItemKind>(item->type())) {
    case ItemKind::Component:
        static_cast<ComponentGraphicsItem *>(item)->rememberDragStart();
        return true;
    case ItemKind::Wire:
        static_cast<WireGraphicsItem *>(item)->rememberDragStart();
        return true;
    case ItemKind::NetLabel:
        static_cast<NetLabelGraphicsItem *>(item)->rememberDragStart();
        return true;
    case ItemKind::NetLabelTag:
        static_cast<NetLabelTagGraphicsItem *>(item)->rememberDragStart();
        return true;
    case ItemKind::EmbeddedPlot:
        static_cast<EmbeddedPlotGraphicsItem *>(item)->rememberDragStart();
        return true;
    case ItemKind::CodeBlock:
        static_cast<CodeBlockGraphicsItem *>(item)->rememberDragStart();
        return true;
    case ItemKind::SymbolicCard:
        static_cast<SymbolicCardGraphicsItem *>(item)->rememberDragStart();
        return true;
    case ItemKind::Junction:
    case ItemKind::ComponentText:
        return false;
    }
    return false;
}

void collectMovedEntry(QGraphicsItem *item, QList<MoveItemsCommand::Entry> &moved) {
    switch (static_cast<ItemKind>(item->type())) {
    case ItemKind::Component: {
        auto *ci = static_cast<ComponentGraphicsItem *>(item);
        if (ci->pos() != ci->dragStartPos()) {
            moved.push_back({ci->componentId(), MoveItemsCommand::TargetKind::Component,
                             ci->dragStartPos(), ci->pos()});
        }
        break;
    }
    case ItemKind::Wire: {
        auto *wi = static_cast<WireGraphicsItem *>(item);
        if (wi->pos() != wi->dragStartPos()) {
            moved.push_back({wi->wireId(), MoveItemsCommand::TargetKind::Wire,
                             wi->dragStartPos(), wi->pos()});
        }
        break;
    }
    case ItemKind::NetLabel: {
        auto *li = static_cast<NetLabelGraphicsItem *>(item);
        if (li->pos() != li->dragStartPos()) {
            moved.push_back({li->labelId(), MoveItemsCommand::TargetKind::Label,
                             li->dragStartPos(), li->pos()});
        }
        break;
    }
    case ItemKind::NetLabelTag: {
        auto *ti = static_cast<NetLabelTagGraphicsItem *>(item);
        if (ti->pos() != ti->dragStartPos()) {
            const QPointF oldOffset = ti->dragStartPos() - ti->anchorScenePos();
            moved.push_back({ti->labelId(), MoveItemsCommand::TargetKind::LabelTag,
                             oldOffset, ti->currentTextOffset()});
        }
        break;
    }
    case ItemKind::EmbeddedPlot: {
        auto *ep = static_cast<EmbeddedPlotGraphicsItem *>(item);
        if (ep->pos() != ep->dragStartPos()) {
            moved.push_back({ep->plotId(), MoveItemsCommand::TargetKind::EmbeddedPlot,
                             ep->dragStartPos(), ep->pos()});
        }
        break;
    }
    case ItemKind::CodeBlock: {
        auto *cb = static_cast<CodeBlockGraphicsItem *>(item);
        if (cb->pos() != cb->dragStartPos()) {
            moved.push_back({cb->codeBlockId(), MoveItemsCommand::TargetKind::CodeBlock,
                             cb->dragStartPos(), cb->pos()});
        }
        break;
    }
    case ItemKind::SymbolicCard: {
        auto *sc = static_cast<SymbolicCardGraphicsItem *>(item);
        if (sc->pos() != sc->dragStartPos()) {
            moved.push_back({sc->cardId(), MoveItemsCommand::TargetKind::SymbolicCard,
                             sc->dragStartPos(), sc->pos()});
        }
        break;
    }
    case ItemKind::Junction:
    case ItemKind::ComponentText:
        break;
    }
}

QPointF itemCenterInScene(const QGraphicsItem *item) {
    if (!item) {
        return {};
    }
    switch (static_cast<ItemKind>(item->type())) {
    case ItemKind::Component:
    case ItemKind::NetLabel:
        return item->pos();
    case ItemKind::Wire:
    case ItemKind::NetLabelTag:
    case ItemKind::EmbeddedPlot:
    case ItemKind::CodeBlock:
    case ItemKind::SymbolicCard:
    case ItemKind::ComponentText:
    case ItemKind::Junction:
        return item->mapToScene(item->boundingRect().center());
    }
    return item->mapToScene(item->boundingRect().center());
}

bool selectionCenterInScene(const QList<QGraphicsItem *> &selected, QPointF &outCenter) {
    QList<const QGraphicsItem *> movable;
    movable.reserve(selected.size());
    for (const QGraphicsItem *item : selected) {
        const auto kind = static_cast<ItemKind>(item->type());
        if (kind != ItemKind::Junction && kind != ItemKind::ComponentText) {
            movable.push_back(item);
        }
    }
    if (movable.isEmpty()) {
        return false;
    }
    if (movable.size() == 1) {
        outCenter = itemCenterInScene(movable.first());
        return true;
    }
    QRectF bounds;
    for (const QGraphicsItem *item : movable) {
        bounds |= item->sceneBoundingRect();
    }
    outCenter = bounds.center();
    return true;
}

} // namespace

bool SchematicCanvas::viewportEvent(QEvent *event) {
    if (event->type() == QEvent::NativeGesture) {
        auto *native = static_cast<QNativeGestureEvent *>(event);
        if (native->gestureType() == Qt::ZoomNativeGesture) {
            const double factor = 1.0 + native->value();
            if (factor > 0.1 && factor < 10.0) {
                applyZoomFactor(m_zoomFactor * factor);
            }
            event->accept();
            return true;
        }
    } else if (event->type() == QEvent::Gesture) {
        auto *gestureEvent = static_cast<QGestureEvent *>(event);
        if (QGesture *g = gestureEvent->gesture(Qt::PinchGesture)) {
            auto *pinch = static_cast<QPinchGesture *>(g);
            if (pinch->changeFlags() & QPinchGesture::ScaleFactorChanged) {
                const qreal sf = pinch->scaleFactor();
                if (sf > 0.1 && sf < 10.0) {
                    applyZoomFactor(m_zoomFactor * sf);
                }
            }
            event->accept();
            return true;
        }
    }
    return QGraphicsView::viewportEvent(event);
}

void SchematicCanvas::clearInteractivePreviews() {
    QGraphicsScene *s = scene();
    removeAndDelete(s, m_ghostItem);
    removeAndDelete(s, m_ghostTextItem);
    removeAndDelete(s, m_ghostLabelTag);
    removeAndDelete(s, m_ghostLabelAnchor);
    removeAndDelete(s, m_ghostCodeBlock);
    removeAndDelete(s, m_ghostSymbolicCard);
    removeAndDelete(s, m_wirePreview1);
    removeAndDelete(s, m_wirePreview2);
    m_resizeTarget = ResizeTarget::None;
    m_resizingItemId.clear();
    m_resizingPlotItem = nullptr;
    m_resizingCardItem = nullptr;
    m_markerDragMode = EmbeddedMarkerDrag::None;
    m_markerDragPlotId.clear();
    m_markerDragIndex = -1;
    m_markerDragPlotItem = nullptr;

    if (m_movingCompTextItem) {
        m_movingCompTextItem->setPos(m_movingCompTextItem->baseAnchorScenePos() +
                                     m_movingTextOldOffset);
        m_movingCompTextItem = nullptr;
    }
    if (m_movingLabelTagItem) {
        m_movingLabelTagItem->setPos(m_movingLabelTagItem->anchorScenePos() + m_movingTextOldOffset);
        m_movingLabelTagItem = nullptr;
    }
    m_movingTextId.clear();
    m_movingIsNetLabel = false;
    m_wireDrawing = false;
}

void SchematicCanvas::applyModeCursor() {
    if (m_panning) {
        viewport()->setCursor(Qt::ClosedHandCursor);
        setCursor(Qt::ClosedHandCursor);
        return;
    }

    switch (m_mode) {
    case EditorMode::Select:
        viewport()->unsetCursor();
        unsetCursor();
        break;
    case EditorMode::MoveText: {
        const Qt::CursorShape shape = (m_movingCompTextItem || m_movingLabelTagItem)
                                          ? Qt::ClosedHandCursor
                                          : Qt::PointingHandCursor;
        viewport()->setCursor(shape);
        setCursor(shape);
        break;
    }
    case EditorMode::PlaceComponent:
    case EditorMode::DrawWire:
    case EditorMode::PlaceLabel:
    case EditorMode::PlaceCodeBlock:
    case EditorMode::PlaceSymbolicCard:
    case EditorMode::Probe:
        viewport()->setCursor(Qt::CrossCursor);
        setCursor(Qt::CrossCursor);
        break;
    }
}

bool SchematicCanvas::shouldShowCrosshair() const {
    if (!m_hasCrosshairPos || m_panning || m_resizeTarget != ResizeTarget::None ||
        m_markerDragMode != EmbeddedMarkerDrag::None) {
        return false;
    }
    switch (m_mode) {
    case EditorMode::DrawWire:
    case EditorMode::PlaceComponent:
    case EditorMode::PlaceLabel:
    case EditorMode::PlaceCodeBlock:
    case EditorMode::PlaceSymbolicCard:
        return true;
    case EditorMode::Select:
        return m_trackingMove;
    case EditorMode::MoveText:
        return (m_movingCompTextItem != nullptr || m_movingLabelTagItem != nullptr);
    case EditorMode::Probe:
        return false;
    }
    return false;
}

void SchematicCanvas::setSelectMode() {
    clearInteractivePreviews();
    m_mode = EditorMode::Select;
    m_placeSymbolId.clear();
    m_trackingMove = false;
    setDragMode(QGraphicsView::RubberBandDrag);
    applyModeCursor();
    viewport()->update();
    emit editorModeChanged(m_mode, tr("Mode: Select"));
}

void SchematicCanvas::startPlaceComponent(const QString &symbolId) {
    if (!m_symbolLibrary || !m_symbolLibrary->find(symbolId)) {
        return;
    }
    clearInteractivePreviews();
    m_mode = EditorMode::PlaceComponent;
    m_placeSymbolId = symbolId;
    m_placeRotation = 0;
    m_placeMirrorX = false;
    setDragMode(QGraphicsView::NoDrag);
    applyModeCursor();
    setFocus();
    viewport()->update();

    const auto *sym = m_symbolLibrary->find(symbolId);
    emit editorModeChanged(m_mode, tr("Mode: Place %1").arg(sym->name));
}

void SchematicCanvas::startDrawWire() {
    clearInteractivePreviews();
    m_mode = EditorMode::DrawWire;
    m_wireDrawing = false;
    m_wireHorizontalFirst = true;
    setDragMode(QGraphicsView::NoDrag);
    applyModeCursor();
    setFocus();
    viewport()->update();
    emit editorModeChanged(m_mode, tr("Mode: Wire"));
}

void SchematicCanvas::startPlaceLabel() {
    clearInteractivePreviews();
    m_mode = EditorMode::PlaceLabel;
    setDragMode(QGraphicsView::NoDrag);
    applyModeCursor();
    setFocus();
    viewport()->update();
    emit editorModeChanged(m_mode, tr("Mode: Label"));
}

void SchematicCanvas::startPlaceCodeBlock(const QString &title,
                                          const QString &initialCode,
                                          core::CodeBlockPlacement placement,
                                          const QString &kind) {
    clearInteractivePreviews();
    m_mode = EditorMode::PlaceCodeBlock;
    m_placeCodeBlockTemplate = core::CodeBlockInstance{};
    m_placeCodeBlockTemplate.id = QStringLiteral("__ghost_code__");
    m_placeCodeBlockTemplate.title = title;
    m_placeCodeBlockTemplate.kind = kind;
    m_placeCodeBlockTemplate.code = initialCode;
    m_placeCodeBlockTemplate.showCode = true;
    m_placeCodeBlockTemplate.enabled = true;
    m_placeCodeBlockTemplate.placement = placement;
    setDragMode(QGraphicsView::NoDrag);
    applyModeCursor();
    setFocus();
    viewport()->update();
    const QString modeHint = (kind == QStringLiteral("lcapy_code"))
                                 ? tr("Mode: Place Lcapy Script")
                                 : tr("Mode: Place SPICE Code Block");
    emit editorModeChanged(m_mode, modeHint);
}

void SchematicCanvas::startPlaceLcapyBlock(const QString &title, const QString &initialCode) {
    startPlaceCodeBlock(title, initialCode, core::CodeBlockPlacement::Footer,
                        QStringLiteral("lcapy_code"));
}

void SchematicCanvas::startPlaceLiveDisplay(const QString &mode,
                                            const QString &title,
                                            const QString &targetFilter,
                                            const QString &variablesText) {
    clearInteractivePreviews();
    m_mode = EditorMode::PlaceSymbolicCard;
    m_placeSymbolicCardTemplate = core::SymbolicCardInstance{};
    m_placeSymbolicCardTemplate.id = QStringLiteral("__ghost_sym__");
    m_placeSymbolicCardTemplate.analysisType = mode;
    m_placeSymbolicCardTemplate.title = title;
    m_placeSymbolicCardTemplate.targetFilter = targetFilter;
    m_placeSymbolicCardTemplate.variablesText = variablesText;
    m_placeSymbolicCardTemplate.showFrame = true;
    setDragMode(QGraphicsView::NoDrag);
    applyModeCursor();
    setFocus();
    viewport()->update();
    const QString hint =
        (mode == QStringLiteral("live_raw"))
            ? tr("Mode: Place Results Display (Raw Output)")
            : ((mode == QStringLiteral("live_draw"))
                   ? tr("Mode: Place Results Display (Diagram)")
                   : ((mode == QStringLiteral("live_show"))
                          ? tr("Mode: Place Results Display (Lcapy Output)")
                          : tr("Mode: Place Results Display")));
    emit editorModeChanged(m_mode, hint);
}

void SchematicCanvas::startPlaceTexBlock() {
    clearInteractivePreviews();
    m_mode = EditorMode::PlaceSymbolicCard;
    m_placeSymbolicCardTemplate = core::SymbolicCardInstance{};
    m_placeSymbolicCardTemplate.id = QStringLiteral("__ghost_tex__");
    m_placeSymbolicCardTemplate.analysisType = QStringLiteral("tex_block");
    m_placeSymbolicCardTemplate.title = QStringLiteral("TeX");
    m_placeSymbolicCardTemplate.texCode =
        QStringLiteral("Z(j\\omega) = R + \\frac{1}{j\\omega C}");
    m_placeSymbolicCardTemplate.showFrame = true;
    setDragMode(QGraphicsView::NoDrag);
    applyModeCursor();
    setFocus();
    viewport()->update();
    emit editorModeChanged(m_mode, tr("Mode: Place TeX"));
}

void SchematicCanvas::startMoveTextMode() {
    clearInteractivePreviews();
    m_mode = EditorMode::MoveText;
    setDragMode(QGraphicsView::NoDrag);
    applyModeCursor();
    setFocus();
    viewport()->update();
    emit editorModeChanged(m_mode, tr("Mode: Move Label"));
}

void SchematicCanvas::startProbeMode() {
    clearInteractivePreviews();
    m_mode = EditorMode::Probe;
    setDragMode(QGraphicsView::NoDrag);
    applyModeCursor();
    setFocus();
    viewport()->update();
    emit editorModeChanged(m_mode, tr("Mode: Probe"));
}

void SchematicCanvas::updateGhostComponent(const QPointF &scenePos) {
    if (!m_symbolLibrary) {
        return;
    }
    const auto *sym = m_symbolLibrary->find(m_placeSymbolId);
    if (!sym) {
        return;
    }

    QGraphicsScene *s = scene();
    removeAndDelete(s, m_ghostItem);
    removeAndDelete(s, m_ghostTextItem);

    core::ComponentInstance preview;
    preview.id = QStringLiteral("__ghost__");
    preview.designator = m_document.nextDesignator(sym->spice.prefix);
    preview.symbolId = sym->id;
    preview.position = snapToGrid(scenePos);
    preview.rotationDeg = m_placeRotation;
    preview.mirrorX = m_placeMirrorX;
    preview.parameters = sym->spice.defaultParams;
    if (sym->isGround) {
        preview.showDesignator = false;
        preview.showValue = false;
    } else if (sym->isPowerRail) {
        preview.showDesignator = false;
        preview.showValue = true;
    }

    m_ghostItem = new ComponentGraphicsItem(preview, sym, m_gridStep, true);
    s->addItem(m_ghostItem);

    if (!sym->isGround) {
        auto *tItem = new ComponentTextGraphicsItem(preview, sym, true);
        if (tItem->hasVisibleContent()) {
            m_ghostTextItem = tItem;
            s->addItem(m_ghostTextItem);
        } else {
            delete tItem;
        }
    }
}

void SchematicCanvas::updateGhostLabel(const QPointF &scenePos) {
    const QPointF snapped = snapToGrid(scenePos);
    if (!m_ghostLabelAnchor) {
        core::NetLabel preview{QStringLiteral("__ghost_lbl__"), QStringLiteral("net"), snapped,
                               QPointF(14.0, -14.0)};
        m_ghostLabelAnchor = new NetLabelGraphicsItem(preview, m_gridStep, true);
        m_ghostLabelTag = new NetLabelTagGraphicsItem(preview, m_ghostLabelAnchor, kTextSnapStep,
                                                      m_gridStep, true);
        m_ghostLabelAnchor->setCompanionTagItem(m_ghostLabelTag);
        scene()->addItem(m_ghostLabelAnchor);
        scene()->addItem(m_ghostLabelTag);
    } else {
        m_ghostLabelAnchor->setPos(snapped);
        if (m_ghostLabelTag) {
            m_ghostLabelTag->setPos(snapped + QPointF(14.0, -14.0));
            m_ghostLabelAnchor->onTagMoved(m_ghostLabelTag->pos());
        }
    }
}

void SchematicCanvas::updateGhostCodeBlock(const QPointF &scenePos) {
    const QPointF snapped = snapToGrid(scenePos);
    if (!m_ghostCodeBlock) {
        core::CodeBlockInstance preview = m_placeCodeBlockTemplate;
        preview.position = snapped;
        m_ghostCodeBlock = new CodeBlockGraphicsItem(preview, m_codeSyntaxProvider, m_gridStep, true);
        scene()->addItem(m_ghostCodeBlock);
    } else {
        m_ghostCodeBlock->setPos(snapped);
    }
}

void SchematicCanvas::updateGhostSymbolicCard(const QPointF &scenePos) {
    const QPointF snapped = snapToGrid(scenePos);
    if (!m_ghostSymbolicCard) {
        core::SymbolicCardInstance preview = m_placeSymbolicCardTemplate;
        preview.position = snapped;
        m_ghostSymbolicCard = new SymbolicCardGraphicsItem(preview, m_gridStep, true);
        scene()->addItem(m_ghostSymbolicCard);
    } else {
        m_ghostSymbolicCard->setPos(snapped);
    }
}

void SchematicCanvas::updateWirePreview(const QPointF &scenePos) {
    if (!m_wireDrawing) {
        return;
    }

    const QPointF endPt = snapToGrid(scenePos);
    const QPointF corner = m_wireHorizontalFirst ? QPointF(endPt.x(), m_wireStart.y())
                                                 : QPointF(m_wireStart.x(), endPt.y());

    QPen pen(m_appearance.resolvedWireColor(palette()),
             std::clamp(m_appearance.wireWidth, 1.0, 5.0), Qt::DashLine, Qt::RoundCap);
    if (!m_wirePreview1) {
        m_wirePreview1 = scene()->addLine(QLineF(), pen);
        m_wirePreview1->setZValue(9.0);
    }
    if (!m_wirePreview2) {
        m_wirePreview2 = scene()->addLine(QLineF(), pen);
        m_wirePreview2->setZValue(9.0);
    }

    m_wirePreview1->setLine(QLineF(m_wireStart, corner));
    m_wirePreview2->setLine(QLineF(corner, endPt));
}

void SchematicCanvas::wheelEvent(QWheelEvent *event) {
    const bool shouldZoom = (m_wheelBehavior == WheelBehavior::ZoomDirectly) ||
                            (event->modifiers() & Qt::ControlModifier);
    if (!shouldZoom) {
        QGraphicsView::wheelEvent(event);
        return;
    }

    const QPoint angleDelta = event->angleDelta();
    if (angleDelta.y() == 0) {
        QGraphicsView::wheelEvent(event);
        return;
    }

    const double factor = (angleDelta.y() > 0) ? kZoomStepFactor : (1.0 / kZoomStepFactor);
    applyZoomFactor(m_zoomFactor * factor);
    event->accept();
}

void SchematicCanvas::mouseDoubleClickEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton && m_mode == EditorMode::Select) {
        if (QGraphicsItem *hit = itemAt(event->pos())) {
            switch (static_cast<ItemKind>(hit->type())) {
            case ItemKind::Component:
                emit componentDoubleClicked(static_cast<ComponentGraphicsItem *>(hit)->componentId());
                event->accept();
                return;
            case ItemKind::ComponentText:
                emit componentDoubleClicked(
                    static_cast<ComponentTextGraphicsItem *>(hit)->componentId());
                event->accept();
                return;
            case ItemKind::NetLabel:
                emit labelDoubleClicked(static_cast<NetLabelGraphicsItem *>(hit)->labelId());
                event->accept();
                return;
            case ItemKind::NetLabelTag:
                emit labelDoubleClicked(static_cast<NetLabelTagGraphicsItem *>(hit)->labelId());
                event->accept();
                return;
            case ItemKind::EmbeddedPlot:
                emit embeddedPlotDoubleClicked(
                    static_cast<EmbeddedPlotGraphicsItem *>(hit)->plotId());
                event->accept();
                return;
            case ItemKind::CodeBlock:
                emit codeBlockDoubleClicked(
                    static_cast<CodeBlockGraphicsItem *>(hit)->codeBlockId());
                event->accept();
                return;
            case ItemKind::SymbolicCard:
                emit symbolicCardDoubleClicked(
                    static_cast<SymbolicCardGraphicsItem *>(hit)->cardId());
                event->accept();
                return;
            case ItemKind::Wire:
            case ItemKind::Junction:
                break;
            }
        }
    }
    QGraphicsView::mouseDoubleClickEvent(event);
}

void SchematicCanvas::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::MiddleButton) {
        m_panning = true;
        m_lastPanPoint = event->pos();
        applyModeCursor();
        event->accept();
        return;
    }

    if (event->button() == Qt::RightButton && m_mode != EditorMode::Select) {
        if (m_mode == EditorMode::DrawWire && m_wireDrawing) {
            clearInteractivePreviews();
        } else {
            setSelectMode();
        }
        event->accept();
        return;
    }

    const QPointF scenePos = mapToScene(event->pos());
    const QPointF snapped = snapToGrid(scenePos);

    if (event->button() == Qt::LeftButton) {
        if (m_mode == EditorMode::PlaceComponent) {
            const auto *sym = m_symbolLibrary ? m_symbolLibrary->find(m_placeSymbolId) : nullptr;
            if (sym) {
                core::ComponentInstance comp;
                comp.id = core::SchematicDocument::generateId(QStringLiteral("comp"));
                comp.designator = m_document.nextDesignator(sym->spice.prefix);
                comp.symbolId = sym->id;
                comp.position = snapped;
                comp.rotationDeg = m_placeRotation;
                comp.mirrorX = m_placeMirrorX;
                comp.parameters = sym->spice.defaultParams;
                if (sym->isGround) {
                    comp.showDesignator = false;
                    comp.showValue = false;
                } else if (sym->isPowerRail) {
                    comp.showDesignator = false;
                    comp.showValue = true;
                }
                m_undoStack->push(new AddComponentCommand(this, std::move(comp)));
                updateGhostComponent(snapped);
            }
            event->accept();
            return;
        }

        if (m_mode == EditorMode::PlaceCodeBlock) {
            core::CodeBlockInstance cb = m_placeCodeBlockTemplate;
            cb.id = core::SchematicDocument::generateId(QStringLiteral("code"));
            cb.position = snapped;
            setSelectMode();
            m_undoStack->push(new AddCodeBlockCommand(this, std::move(cb)));
            event->accept();
            return;
        }

        if (m_mode == EditorMode::PlaceSymbolicCard) {
            core::SymbolicCardInstance card = m_placeSymbolicCardTemplate;
            setSelectMode();
            if (card.isTexBlock()) {
                emit texBlockPlacementRequested(snapped);
            } else {
                card.id = core::SchematicDocument::generateId(QStringLiteral("sym"));
                card.position = snapped;
                m_undoStack->push(new AddSymbolicCardCommand(this, std::move(card)));
            }
            event->accept();
            return;
        }

        if (m_mode == EditorMode::DrawWire) {
            if (!m_wireDrawing) {
                m_wireDrawing = true;
                m_wireStart = snapped;
                updateWirePreview(snapped);
            } else {
                const QPointF corner = m_wireHorizontalFirst ? QPointF(snapped.x(), m_wireStart.y())
                                                             : QPointF(m_wireStart.x(), snapped.y());
                QList<core::WireSegment> segs;
                if (m_wireStart != corner) {
                    segs.push_back({core::SchematicDocument::generateId(QStringLiteral("wire")),
                                    m_wireStart, corner});
                }
                if (corner != snapped) {
                    segs.push_back({core::SchematicDocument::generateId(QStringLiteral("wire")),
                                    corner, snapped});
                }
                if (!segs.isEmpty()) {
                    m_undoStack->push(new AddWiresCommand(this, std::move(segs)));
                }
                m_wireDrawing = true;
                m_wireStart = snapped;
                updateWirePreview(snapped);
            }
            event->accept();
            return;
        }

        if (m_mode == EditorMode::PlaceLabel) {
            updateGhostLabel(snapped);

            bool ok = false;
            const QString name = QInputDialog::getText(
                this, tr("Place Net Label"), tr("Net name (e.g. in, out, vcc, 0):"),
                QLineEdit::Normal, QStringLiteral("net1"), &ok);
            if (ok && !name.trimmed().isEmpty()) {
                core::NetLabel lbl;
                lbl.id = core::SchematicDocument::generateId(QStringLiteral("lbl"));
                lbl.name = name.trimmed();
                lbl.position = snapped;
                lbl.textOffset = QPointF(14.0, -14.0);
                m_undoStack->push(new AddNetLabelCommand(this, std::move(lbl)));
            }
            updateGhostLabel(snapped);
            setFocus();
            event->accept();
            return;
        }

        if (m_mode == EditorMode::Probe) {
            if (m_symbolLibrary) {
                const QString netName = core::NetlistGenerator::resolveNetAtPoint(
                    m_document, *m_symbolLibrary, scenePos, 14.0);
                if (!netName.isEmpty() && netName != QStringLiteral("0") &&
                    netName != QStringLiteral("NC")) {
                    emit netProbed(netName);
                    event->accept();
                    return;
                }
            }
            if (QGraphicsItem *hit = itemAt(event->pos());
                hit && hit->type() == static_cast<int>(ItemKind::Component)) {
                emit componentCurrentProbed(
                    static_cast<ComponentGraphicsItem *>(hit)->instance().designator);
            }
            event->accept();
            return;
        }

        if (m_mode == EditorMode::MoveText) {
            if (!m_movingCompTextItem && !m_movingLabelTagItem) {
                if (QGraphicsItem *hit = itemAt(event->pos())) {
                    if (hit->type() == static_cast<int>(ItemKind::ComponentText) ||
                        hit->type() == static_cast<int>(ItemKind::Component)) {
                        const QString compId =
                            (hit->type() == static_cast<int>(ItemKind::ComponentText))
                                ? static_cast<ComponentTextGraphicsItem *>(hit)->componentId()
                                : static_cast<ComponentGraphicsItem *>(hit)->componentId();
                        if (auto *ti = findTextItemByComponentId(compId)) {
                            m_movingCompTextItem = ti;
                            m_movingTextId = compId;
                            m_movingIsNetLabel = false;
                            m_movingTextOldOffset = ti->currentTextOffset();
                            applyModeCursor();
                        }
                    } else if (hit->type() == static_cast<int>(ItemKind::NetLabelTag) ||
                               hit->type() == static_cast<int>(ItemKind::NetLabel)) {
                        const QString lblId =
                            (hit->type() == static_cast<int>(ItemKind::NetLabelTag))
                                ? static_cast<NetLabelTagGraphicsItem *>(hit)->labelId()
                                : static_cast<NetLabelGraphicsItem *>(hit)->labelId();
                        if (auto *ti = findTagItemByLabelId(lblId)) {
                            m_movingLabelTagItem = ti;
                            m_movingTextId = lblId;
                            m_movingIsNetLabel = true;
                            m_movingTextOldOffset = ti->currentTextOffset();
                            applyModeCursor();
                        }
                    }
                }
            } else {
                const QString id = m_movingTextId;
                const QPointF oldOffset = m_movingTextOldOffset;
                const bool isLabel = m_movingIsNetLabel;
                QPointF newOffset = oldOffset;

                if (m_movingCompTextItem) {
                    newOffset = m_movingCompTextItem->currentTextOffset();
                    m_movingCompTextItem = nullptr;
                } else if (m_movingLabelTagItem) {
                    newOffset = m_movingLabelTagItem->currentTextOffset();
                    m_movingLabelTagItem = nullptr;
                }
                m_movingTextId.clear();
                m_movingIsNetLabel = false;
                applyModeCursor();

                if (newOffset != oldOffset) {
                    if (isLabel) {
                        m_undoStack->push(new MoveLabelTextCommand(this, id, oldOffset, newOffset));
                    } else {
                        m_undoStack->push(
                            new MoveComponentTextCommand(this, id, oldOffset, newOffset));
                    }
                }
            }
            event->accept();
            return;
        }
    }

    // Check bottom-right resize handles on EmbeddedPlot & SymbolicCard before normal drag
    if (event->button() == Qt::LeftButton && m_mode == EditorMode::Select) {
        if (QGraphicsItem *hit = itemAt(event->pos())) {
            if (hit->type() == static_cast<int>(ItemKind::EmbeddedPlot)) {
                auto *ep = static_cast<EmbeddedPlotGraphicsItem *>(hit);
                const QPointF localPos = ep->mapFromScene(scenePos);
                if (ep->resizeHandleRect().adjusted(-4.0, -4.0, 4.0, 4.0).contains(localPos)) {
                    scene()->clearSelection();
                    ep->setSelected(true);
                    m_resizeTarget = ResizeTarget::EmbeddedPlot;
                    m_resizingItemId = ep->plotId();
                    m_resizeStartSize = ep->displaySize();
                    m_resizeStartScenePos = scenePos;
                    m_resizingPlotItem = ep;
                    viewport()->setCursor(Qt::SizeFDiagCursor);
                    event->accept();
                    return;
                }
                const int hitAnchor = ep->hitTestMarkerAnchor(localPos);
                if (hitAnchor >= 0) {
                    scene()->clearSelection();
                    ep->setSelected(true);
                    m_markerDragMode = EmbeddedMarkerDrag::Anchor;
                    m_markerDragPlotId = ep->plotId();
                    m_markerDragIndex = hitAnchor;
                    m_markerDragStartLocalPos = localPos;
                    m_markerDragPlotItem = ep;
                    viewport()->setCursor(Qt::SizeHorCursor);
                    event->accept();
                    return;
                }
                const int hitBox = ep->hitTestMarkerBox(localPos);
                if (hitBox >= 0) {
                    scene()->clearSelection();
                    ep->setSelected(true);
                    m_markerDragMode = EmbeddedMarkerDrag::Box;
                    m_markerDragPlotId = ep->plotId();
                    m_markerDragIndex = hitBox;
                    m_markerDragStartLocalPos = localPos;
                    m_markerDragStartOffset = ep->markerLabelOffset(hitBox);
                    m_markerDragPlotItem = ep;
                    viewport()->setCursor(Qt::ClosedHandCursor);
                    event->accept();
                    return;
                }
            } else if (hit->type() == static_cast<int>(ItemKind::SymbolicCard)) {
                auto *sc = static_cast<SymbolicCardGraphicsItem *>(hit);
                const QRectF grip = sc->resizeHandleRect();
                if (!grip.isEmpty() && grip.adjusted(-4.0, -4.0, 4.0, 4.0)
                                           .contains(sc->mapFromScene(scenePos))) {
                    scene()->clearSelection();
                    sc->setSelected(true);
                    m_resizeTarget = ResizeTarget::SymbolicCard;
                    m_resizingItemId = sc->cardId();
                    m_resizeStartSize = sc->displaySize();
                    m_resizeStartScenePos = scenePos;
                    m_resizingCardItem = sc;
                    viewport()->setCursor(Qt::SizeFDiagCursor);
                    event->accept();
                    return;
                }
            }
        }
    }

    QGraphicsView::mousePressEvent(event);

    if (event->button() == Qt::LeftButton && m_mode == EditorMode::Select) {
        normalizeMultiSelection();

        m_trackingMove = false;
        for (QGraphicsItem *item : scene()->selectedItems()) {
            if (rememberDragStartForItem(item)) {
                m_trackingMove = true;
            }
        }
        if (m_trackingMove) {
            m_hasCrosshairPos = true;
            QPointF centerPos = snapped;
            if (selectionCenterInScene(scene()->selectedItems(), centerPos)) {
                m_crosshairScenePos = centerPos;
            } else {
                m_crosshairScenePos = snapped;
            }
            viewport()->update();
        }
    }
}

void SchematicCanvas::mouseMoveEvent(QMouseEvent *event) {
    if (m_panning) {
        const QPoint delta = event->pos() - m_lastPanPoint;
        m_lastPanPoint = event->pos();
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - delta.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value() - delta.y());
        event->accept();
        return;
    }

    const QPointF scenePos = mapToScene(event->pos());
    const QPointF snapped = snapToGrid(scenePos);
    m_hasCrosshairPos = true;
    m_crosshairScenePos = (m_mode == EditorMode::MoveText) ? snapToStep(scenePos, kTextSnapStep)
                                                           : snapped;

    if (m_markerDragMode != EmbeddedMarkerDrag::None && m_markerDragPlotItem) {
        const QPointF localPos = m_markerDragPlotItem->mapFromScene(scenePos);
        if (m_markerDragMode == EmbeddedMarkerDrag::Box) {
            m_markerDragPlotItem->setMarkerLabelOffset(
                m_markerDragIndex,
                m_markerDragStartOffset + (localPos - m_markerDragStartLocalPos));
        } else if (m_markerDragMode == EmbeddedMarkerDrag::Anchor) {
            m_markerDragPlotItem->moveMarkerAnchorToLocalPos(m_markerDragIndex, localPos);
        }
        event->accept();
        return;
    }

    if (m_resizeTarget != ResizeTarget::None) {
        const QPointF delta = scenePos - m_resizeStartScenePos;
        const int step = std::max(5, m_gridStep / 2);
        const qreal newW = std::round((m_resizeStartSize.width() + delta.x()) / step) * step;
        const qreal newH = std::round((m_resizeStartSize.height() + delta.y()) / step) * step;
        if (m_resizeTarget == ResizeTarget::EmbeddedPlot && m_resizingPlotItem) {
            m_resizingPlotItem->setDisplaySize(QSizeF(newW, newH));
        } else if (m_resizeTarget == ResizeTarget::SymbolicCard && m_resizingCardItem) {
            m_resizingCardItem->setDisplaySize(QSizeF(newW, newH));
        }
        event->accept();
        return;
    }

    if (m_mode == EditorMode::PlaceComponent) {
        updateGhostComponent(scenePos);
    } else if (m_mode == EditorMode::PlaceLabel) {
        updateGhostLabel(scenePos);
    } else if (m_mode == EditorMode::PlaceCodeBlock) {
        updateGhostCodeBlock(scenePos);
    } else if (m_mode == EditorMode::PlaceSymbolicCard) {
        updateGhostSymbolicCard(scenePos);
    } else if (m_mode == EditorMode::DrawWire && m_wireDrawing) {
        updateWirePreview(scenePos);
    } else if (m_mode == EditorMode::MoveText) {
        if (m_movingCompTextItem) {
            m_movingCompTextItem->setPos(snapToStep(scenePos, kTextSnapStep));
            m_crosshairScenePos = itemCenterInScene(m_movingCompTextItem);
        } else if (m_movingLabelTagItem) {
            m_movingLabelTagItem->setPos(snapToStep(scenePos, kTextSnapStep));
            m_crosshairScenePos = itemCenterInScene(m_movingLabelTagItem);
        }
    } else {
        QGraphicsView::mouseMoveEvent(event);
        if (m_mode == EditorMode::Select && m_trackingMove) {
            QPointF centerPos;
            if (selectionCenterInScene(scene()->selectedItems(), centerPos)) {
                m_crosshairScenePos = centerPos;
            }
        }
        if (m_mode == EditorMode::Select && !m_trackingMove) {
            Qt::CursorShape hoverCursor = Qt::ArrowCursor;
            bool hasHoverCursor = false;
            if (QGraphicsItem *hit = itemAt(event->pos())) {
                if (hit->type() == static_cast<int>(ItemKind::EmbeddedPlot)) {
                    auto *ep = static_cast<EmbeddedPlotGraphicsItem *>(hit);
                    const QPointF localPos = ep->mapFromScene(scenePos);
                    if (ep->resizeHandleRect()
                            .adjusted(-4.0, -4.0, 4.0, 4.0)
                            .contains(localPos)) {
                        hoverCursor = Qt::SizeFDiagCursor;
                        hasHoverCursor = true;
                    } else if (ep->hitTestMarkerAnchor(localPos) >= 0) {
                        hoverCursor = Qt::SizeHorCursor;
                        hasHoverCursor = true;
                    } else if (ep->hitTestMarkerBox(localPos) >= 0) {
                        hoverCursor = Qt::OpenHandCursor;
                        hasHoverCursor = true;
                    }
                } else if (hit->type() == static_cast<int>(ItemKind::SymbolicCard)) {
                    auto *sc = static_cast<SymbolicCardGraphicsItem *>(hit);
                    const QRectF grip = sc->resizeHandleRect();
                    if (!grip.isEmpty() && grip.adjusted(-4.0, -4.0, 4.0, 4.0)
                                               .contains(sc->mapFromScene(scenePos))) {
                        hoverCursor = Qt::SizeFDiagCursor;
                        hasHoverCursor = true;
                    }
                }
            }
            if (hasHoverCursor) {
                viewport()->setCursor(hoverCursor);
            } else {
                viewport()->unsetCursor();
            }
        }
    }

    if (m_mode != EditorMode::Select) {
        applyModeCursor();
    }
    if (shouldShowCrosshair()) {
        viewport()->update();
    }

    emit cursorPositionChanged(snapped);
}

void SchematicCanvas::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() == Qt::MiddleButton && m_panning) {
        m_panning = false;
        applyModeCursor();
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton && m_markerDragMode != EmbeddedMarkerDrag::None) {
        const QString plotId = m_markerDragPlotId;
        const QJsonObject updatedJson =
            m_markerDragPlotItem ? m_markerDragPlotItem->serializedFigureJson() : QJsonObject{};
        m_markerDragMode = EmbeddedMarkerDrag::None;
        m_markerDragPlotId.clear();
        m_markerDragIndex = -1;
        m_markerDragPlotItem = nullptr;
        viewport()->unsetCursor();

        if (!updatedJson.isEmpty()) {
            updateEmbeddedPlotFigure(plotId, updatedJson);
        }
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton && m_resizeTarget != ResizeTarget::None) {
        const ResizeTarget target = m_resizeTarget;
        const QString id = m_resizingItemId;
        const QSizeF startSize = m_resizeStartSize;
        QSizeF endSize = startSize;
        if (target == ResizeTarget::EmbeddedPlot && m_resizingPlotItem) {
            endSize = m_resizingPlotItem->displaySize();
        } else if (target == ResizeTarget::SymbolicCard && m_resizingCardItem) {
            endSize = m_resizingCardItem->displaySize();
        }
        m_resizeTarget = ResizeTarget::None;
        m_resizingItemId.clear();
        m_resizingPlotItem = nullptr;
        m_resizingCardItem = nullptr;
        viewport()->unsetCursor();

        if (endSize != startSize) {
            if (target == ResizeTarget::EmbeddedPlot) {
                resizeEmbeddedPlot(id, endSize);
            } else if (target == ResizeTarget::SymbolicCard) {
                if (const auto *sc = m_document.findSymbolicCard(id)) {
                    core::SymbolicCardInstance updated = *sc;
                    updated.size = endSize;
                    updateSymbolicCardInstance(updated, false);
                }
            }
        }
        event->accept();
        return;
    }

    QGraphicsView::mouseReleaseEvent(event);

    if (event->button() == Qt::LeftButton && m_mode == EditorMode::Select) {
        if (!m_trackingMove) {
            normalizeMultiSelection();
            return;
        }
        m_trackingMove = false;
        viewport()->update();
        QList<MoveItemsCommand::Entry> moved;

        for (QGraphicsItem *item : scene()->selectedItems()) {
            collectMovedEntry(item, moved);
        }

        if (!moved.isEmpty()) {
            m_undoStack->push(new MoveItemsCommand(this, std::move(moved)));
        }
    }
}

void SchematicCanvas::keyPressEvent(QKeyEvent *event) {
    if (event->modifiers() == Qt::NoModifier) {
        switch (event->key()) {
        case Qt::Key_Escape:
            if (m_mode == EditorMode::DrawWire && m_wireDrawing) {
                clearInteractivePreviews();
            } else {
                setSelectMode();
            }
            event->accept();
            return;
        case Qt::Key_W:
            startDrawWire();
            event->accept();
            return;
        case Qt::Key_L:
            startPlaceLabel();
            event->accept();
            return;
        case Qt::Key_G:
            startPlaceComponent(QStringLiteral("circuitikz:ground"));
            event->accept();
            return;
        case Qt::Key_K:
            startMoveTextMode();
            event->accept();
            return;
        case Qt::Key_P:
            startProbeMode();
            event->accept();
            return;
        case Qt::Key_R:
            rotateSelected();
            event->accept();
            return;
        case Qt::Key_M:
            mirrorSelected();
            event->accept();
            return;
        case Qt::Key_Space:
            if (m_mode == EditorMode::DrawWire && m_wireDrawing) {
                m_wireHorizontalFirst = !m_wireHorizontalFirst;
                updateWirePreview(mapToScene(mapFromGlobal(QCursor::pos())));
                event->accept();
                return;
            }
            break;
        case Qt::Key_Delete:
        case Qt::Key_Backspace:
            deleteSelected();
            event->accept();
            return;
        default:
            break;
        }
    }
    QGraphicsView::keyPressEvent(event);
}

void SchematicCanvas::enterEvent(QEnterEvent *event) {
    QGraphicsView::enterEvent(event);
    applyModeCursor();
}

void SchematicCanvas::leaveEvent(QEvent *event) {
    m_hasCrosshairPos = false;
    viewport()->update();
    QGraphicsView::leaveEvent(event);
}

void SchematicCanvas::focusInEvent(QFocusEvent *event) {
    QGraphicsView::focusInEvent(event);
    applyModeCursor();
}

void SchematicCanvas::focusOutEvent(QFocusEvent *event) {
    if (m_panning) {
        m_panning = false;
        applyModeCursor();
    }
    QGraphicsView::focusOutEvent(event);
}

void SchematicCanvas::changeEvent(QEvent *event) {
    QGraphicsView::changeEvent(event);
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::ApplicationPaletteChange) {
        viewport()->update();
    } else if (event->type() == QEvent::ActivationChange) {
        applyModeCursor();
    }
}

} // namespace qucsse::schematic
