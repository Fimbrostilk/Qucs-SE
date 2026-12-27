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
#include <QPainter>
#include <QPalette>
#include <QPen>
#include <QPinchGesture>
#include <QRegularExpression>
#include <QScrollBar>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace qucsse::schematic {

namespace {
constexpr double kMinZoom = 0.15;
constexpr double kMaxZoom = 8.0;
constexpr double kZoomStepFactor = 1.15;
constexpr qreal kSceneExtent = 10000.0;
constexpr int kTextSnapStep = 5;

struct IntPt {
    int x = 0;
    int y = 0;
    bool operator<(const IntPt &o) const { return (y != o.y) ? (y < o.y) : (x < o.x); }
    bool operator==(const IntPt &o) const = default;
};

size_t qHash(const IntPt &p, size_t seed = 0) noexcept {
    return qHashMulti(seed, p.x, p.y);
}

IntPt toIntPt(const QPointF &p) {
    return {static_cast<int>(std::llround(p.x())), static_cast<int>(std::llround(p.y()))};
}

bool strictlyOnSegment(const IntPt &p, const IntPt &a, const IntPt &b) {
    if (p == a || p == b) {
        return false;
    }
    const long long cross = static_cast<long long>(b.x - a.x) * (p.y - a.y) -
                            static_cast<long long>(b.y - a.y) * (p.x - a.x);
    if (cross != 0) {
        return false;
    }
    return p.x >= std::min(a.x, b.x) && p.x <= std::max(a.x, b.x) && p.y >= std::min(a.y, b.y) &&
           p.y <= std::max(a.y, b.y);
}

} // namespace

SchematicCanvas::SchematicCanvas(QWidget *parent)
    : QGraphicsView(parent), m_undoStack(new QUndoStack(this)) {
    auto *scene = new QGraphicsScene(this);
    scene->setSceneRect(-kSceneExtent, -kSceneExtent, kSceneExtent * 2.0, kSceneExtent * 2.0);
    setScene(scene);

    setRenderHint(QPainter::Antialiasing, true);
    setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    setResizeAnchor(QGraphicsView::AnchorViewCenter);
    setViewportUpdateMode(QGraphicsView::FullViewportUpdate);
    setDragMode(QGraphicsView::RubberBandDrag);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);

    viewport()->grabGesture(Qt::PinchGesture);

    connect(scene, &QGraphicsScene::selectionChanged, this, &SchematicCanvas::selectionChanged);
    connect(m_undoStack, &QUndoStack::cleanChanged, this,
            [this](bool clean) { emit modifiedChanged(!clean); });

    centerOn(0.0, 0.0);
}

SchematicCanvas::~SchematicCanvas() {
    if (QGraphicsScene *s = scene()) {
        s->blockSignals(true);
        s->disconnect(this);
        clearInteractivePreviews();
        s->clear();
    }
}

void SchematicCanvas::setSymbolLibrary(const core::SymbolLibrary *library) {
    m_symbolLibrary = library;
    rebuildScene();
}

void SchematicCanvas::setCodeSyntaxProvider(const ICodeSyntaxProvider *provider) {
    m_codeSyntaxProvider = provider;
    refreshCodeBlockThemes();
}

void SchematicCanvas::refreshCodeBlockThemes() {
    for (QGraphicsItem *item : scene()->items()) {
        if (item->type() == static_cast<int>(ItemKind::CodeBlock)) {
            static_cast<CodeBlockGraphicsItem *>(item)->setSyntaxProvider(m_codeSyntaxProvider);
        }
    }
    viewport()->update();
}

void SchematicCanvas::refreshTypographyAndTheme() {
    rebuildScene();
    refreshCodeBlockThemes();
    viewport()->update();
}

bool SchematicCanvas::isModified() const {
    return m_undoStack && !m_undoStack->isClean();
}

void SchematicCanvas::markClean() {
    if (m_undoStack) {
        m_undoStack->setClean();
    }
}

void SchematicCanvas::setDocument(core::SchematicDocument doc) {
    setSelectMode();
    m_document = std::move(doc);
    m_gridStep = m_document.gridStep();
    m_undoStack->clear();
    m_undoStack->setClean();
    rebuildScene();
    centerOn(0.0, 0.0);
    emit documentChanged();
    emit selectionChanged();
}

void SchematicCanvas::setGridStep(int step) {
    if (step < 5 || step == m_gridStep) {
        return;
    }
    m_gridStep = step;
    m_document.setGridStep(step);
    rebuildScene();
    viewport()->update();
}

void SchematicCanvas::setWheelBehavior(WheelBehavior behavior) {
    m_wheelBehavior = behavior;
}

void SchematicCanvas::setScrollBarsVisible(bool visible) {
    m_scrollBarsVisible = visible;
    const Qt::ScrollBarPolicy policy =
        visible ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff;
    setHorizontalScrollBarPolicy(policy);
    setVerticalScrollBarPolicy(policy);
}

void SchematicCanvas::setAppearance(const SchematicAppearance &appearance) {
    if (m_appearance == appearance) {
        return;
    }
    m_appearance = appearance;
    if (scene()) {
        scene()->update();
    }
    viewport()->update();
}

QPointF SchematicCanvas::snapToStep(const QPointF &pt, int step) const {
    const double s = static_cast<double>(step);
    return QPointF(std::round(pt.x() / s) * s, std::round(pt.y() / s) * s);
}

QPointF SchematicCanvas::snapToGrid(const QPointF &pt) const {
    return snapToStep(pt, m_gridStep);
}

void SchematicCanvas::zoomIn() {
    applyZoomFactor(m_zoomFactor * kZoomStepFactor);
}

void SchematicCanvas::zoomOut() {
    applyZoomFactor(m_zoomFactor / kZoomStepFactor);
}

void SchematicCanvas::resetView() {
    applyZoomFactor(1.0);
    centerOn(0.0, 0.0);
}

void SchematicCanvas::applyZoomFactor(double factor) {
    const double clamped = std::clamp(factor, kMinZoom, kMaxZoom);
    if (std::abs(clamped - m_zoomFactor) < 1e-6) {
        return;
    }
    const double scaleRatio = clamped / m_zoomFactor;
    m_zoomFactor = clamped;
    scale(scaleRatio, scaleRatio);
    emit zoomChanged(m_zoomFactor);
}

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
    if (m_ghostItem) {
        scene()->removeItem(m_ghostItem);
        delete m_ghostItem;
        m_ghostItem = nullptr;
    }
    if (m_ghostTextItem) {
        scene()->removeItem(m_ghostTextItem);
        delete m_ghostTextItem;
        m_ghostTextItem = nullptr;
    }
    if (m_ghostLabelTag) {
        scene()->removeItem(m_ghostLabelTag);
        delete m_ghostLabelTag;
        m_ghostLabelTag = nullptr;
    }
    if (m_ghostLabelAnchor) {
        scene()->removeItem(m_ghostLabelAnchor);
        delete m_ghostLabelAnchor;
        m_ghostLabelAnchor = nullptr;
    }
    if (m_ghostCodeBlock) {
        scene()->removeItem(m_ghostCodeBlock);
        delete m_ghostCodeBlock;
        m_ghostCodeBlock = nullptr;
    }
    if (m_ghostResultTable) {
        scene()->removeItem(m_ghostResultTable);
        delete m_ghostResultTable;
        m_ghostResultTable = nullptr;
    }
    if (m_ghostSymbolicCard) {
        scene()->removeItem(m_ghostSymbolicCard);
        delete m_ghostSymbolicCard;
        m_ghostSymbolicCard = nullptr;
    }
    if (m_wirePreview1) {
        scene()->removeItem(m_wirePreview1);
        delete m_wirePreview1;
        m_wirePreview1 = nullptr;
    }
    if (m_wirePreview2) {
        scene()->removeItem(m_wirePreview2);
        delete m_wirePreview2;
        m_wirePreview2 = nullptr;
    }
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
    case EditorMode::PlaceResultTable:
    case EditorMode::PlaceSymbolicCard:
    case EditorMode::Probe:
        viewport()->setCursor(Qt::CrossCursor);
        setCursor(Qt::CrossCursor);
        break;
    }
}

bool SchematicCanvas::shouldShowCrosshair() const {
    if (!m_hasCrosshairPos || m_panning) {
        return false;
    }
    switch (m_mode) {
    case EditorMode::DrawWire:
    case EditorMode::PlaceComponent:
    case EditorMode::PlaceLabel:
    case EditorMode::PlaceCodeBlock:
    case EditorMode::PlaceResultTable:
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
    const QString modeHint =
        (kind == QStringLiteral("equations"))
            ? tr("Mode: Place Equations Block")
            : ((kind == QStringLiteral("lcapy_code")) ? tr("Mode: Place Lcapy Box")
                                                      : tr("Mode: Place Code Block"));
    emit editorModeChanged(m_mode, modeHint);
}

void SchematicCanvas::startPlaceEquationsBlock() {
    startPlaceCodeBlock(QStringLiteral("Equations"),
                        QStringLiteral("I_tot = ac.v(ch2) / 100\nZ = ac.v(ch1) / I_tot"),
                        core::CodeBlockPlacement::Footer, QStringLiteral("equations"));
}

void SchematicCanvas::startPlaceLcapyBlock(const QString &title, const QString &initialCode) {
    startPlaceCodeBlock(title, initialCode, core::CodeBlockPlacement::Footer,
                        QStringLiteral("lcapy_code"));
}

void SchematicCanvas::startPlaceResultTable() {
    clearInteractivePreviews();
    m_mode = EditorMode::PlaceResultTable;
    m_placeResultTableTemplate = core::ResultTableInstance{};
    m_placeResultTableTemplate.id = QStringLiteral("__ghost_table__");
    m_placeResultTableTemplate.title = QStringLiteral("Calculations");
    m_placeResultTableTemplate.complexFormat = core::ComplexFormat::Both;
    m_placeResultTableTemplate.precision = 4;
    setDragMode(QGraphicsView::NoDrag);
    applyModeCursor();
    setFocus();
    viewport()->update();
    emit editorModeChanged(m_mode, tr("Mode: Place Results Table"));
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
        (mode == QStringLiteral("live_draw"))
            ? tr("Mode: Place Live Diagram (draw)")
            : ((mode == QStringLiteral("live_show")) ? tr("Mode: Place Live Lcapy Output")
                                                     : tr("Mode: Place Live Variable Display"));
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

void SchematicCanvas::setSimulationDataset(const simulation::SimulationDataset &dataset) {
    m_simulationDataset = dataset;
    refreshCalculatedTables();
    for (QGraphicsItem *item : scene()->items()) {
        if (item->type() == static_cast<int>(ItemKind::EmbeddedPlot)) {
            static_cast<EmbeddedPlotGraphicsItem *>(item)->refreshDataset(&m_simulationDataset);
        }
    }
}

void SchematicCanvas::refreshCalculatedTables() {
    m_calcContext =
        plotting::CalculationEngine::evaluateEquations(m_simulationDataset, m_document.codeBlocks());
    for (QGraphicsItem *item : scene()->items()) {
        if (item->type() == static_cast<int>(ItemKind::ResultTable)) {
            static_cast<ResultTableGraphicsItem *>(item)->refreshResults(&m_simulationDataset,
                                                                         &m_calcContext);
        }
    }

    // Update cross-simulator live_vars cards when running SPICE engines
    if (m_document.simulationEngine() == QStringLiteral("lcapy") ||
        m_simulationDataset.isEmpty()) {
        return;
    }

    static const QRegularExpression assignRe(
        QStringLiteral("^([^=<>!]+?)\\s*=\\s*(?!=)(.+)$"));

    for (const auto &card : m_document.symbolicCards()) {
        if (card.analysisType != QStringLiteral("live_vars")) {
            continue;
        }
        core::ResultTableInstance tempTable;
        tempTable.title = card.title;
        tempTable.complexFormat = card.complexFormat;
        tempTable.precision = card.precision;
        tempTable.maxSweepRows = 8;

        const QStringList rawLines =
            card.variablesText.split(QRegularExpression(QStringLiteral("[\\r\\n]+")),
                                     Qt::SkipEmptyParts);
        for (const QString &rawLine : rawLines) {
            const QString trimmed = rawLine.trimmed();
            if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('#')) ||
                trimmed.startsWith(QLatin1Char('*')) || trimmed.startsWith(QStringLiteral("//"))) {
                continue;
            }
            const auto m = assignRe.match(trimmed);
            core::ResultTableRow row;
            if (m.hasMatch()) {
                row.label = m.captured(1).trimmed();
                row.expression = m.captured(2).trimmed();
            } else {
                row.label = trimmed;
                row.expression = trimmed;
            }
            tempTable.rows.push_back(std::move(row));
        }

        const plotting::EvaluatedResultTable eval = plotting::CalculationEngine::evaluateResultTable(
            tempTable, m_simulationDataset, m_calcContext, true);

        QStringList outLines;
        if (!eval.isSweepTable) {
            for (const auto &r : eval.rows) {
                if (r.size() >= 2) {
                    outLines << QStringLiteral("%1 = %2").arg(r.at(0), r.at(1));
                } else if (!r.isEmpty()) {
                    outLines << r.at(0);
                }
            }
        } else if (!eval.rows.isEmpty()) {
            outLines << eval.columnHeaders.join(QStringLiteral("  |  "));
            for (const auto &r : eval.rows) {
                outLines << r.join(QStringLiteral("  |  "));
            }
        }

        const QString status = eval.errors.isEmpty() ? QString() : eval.errors.join(QStringLiteral("; "));
        setSymbolicCardLiveOutput(card.id, outLines.join(QLatin1Char('\n')), QString(), QString(),
                                  status);
    }
}

void SchematicCanvas::addEmbeddedPlot(const QJsonObject &figureJson) {
    core::EmbeddedPlotInstance ep;
    ep.id = core::SchematicDocument::generateId(QStringLiteral("eplot"));
    // Place cleanly to the right of existing circuit content (snapped to grid)
    const QRectF used = scene()->itemsBoundingRect();
    const QPointF placePt = used.isEmpty() ? QPointF(160.0, -120.0)
                                           : snapToGrid(QPointF(used.right() + 60.0, used.top()));
    ep.position = placePt;
    ep.size = QSizeF(380.0, 260.0);
    ep.figureJson = figureJson;
    m_undoStack->push(new AddEmbeddedPlotCommand(this, std::move(ep)));
}

void SchematicCanvas::addCodeBlockAtSuggestedPos(core::CodeBlockInstance block) {
    if (block.id.isEmpty()) {
        block.id = core::SchematicDocument::generateId(QStringLiteral("code"));
    }
    const QRectF used = scene()->itemsBoundingRect();
    block.position = used.isEmpty() ? QPointF(-120.0, 120.0)
                                    : snapToGrid(QPointF(used.left(), used.bottom() + 40.0));
    m_undoStack->push(new AddCodeBlockCommand(this, std::move(block)));
}

void SchematicCanvas::addResultTableAtSuggestedPos(core::ResultTableInstance table) {
    if (table.id.isEmpty()) {
        table.id = core::SchematicDocument::generateId(QStringLiteral("table"));
    }
    const QRectF used = scene()->itemsBoundingRect();
    table.position = used.isEmpty() ? QPointF(160.0, 80.0)
                                    : snapToGrid(QPointF(used.right() + 40.0, used.top()));
    m_undoStack->push(new AddResultTableCommand(this, std::move(table)));
}

void SchematicCanvas::addSymbolicCard(core::SymbolicCardInstance card) {
    if (card.id.isEmpty()) {
        card.id = core::SchematicDocument::generateId(QStringLiteral("sym"));
    }
    card.position = snapToGrid(card.position);
    m_undoStack->push(new AddSymbolicCardCommand(this, std::move(card)));
}

void SchematicCanvas::addSymbolicCardAtSuggestedPos(core::SymbolicCardInstance card) {
    if (card.id.isEmpty()) {
        card.id = core::SchematicDocument::generateId(QStringLiteral("sym"));
    }
    const QRectF used = scene()->itemsBoundingRect();
    card.position = used.isEmpty() ? QPointF(160.0, -80.0)
                                   : snapToGrid(QPointF(used.right() + 40.0, used.top()));
    m_undoStack->push(new AddSymbolicCardCommand(this, std::move(card)));
}

void SchematicCanvas::updateSymbolicCardInstance(const core::SymbolicCardInstance &updated,
                                                 bool mergeable) {
    const auto *existing = m_document.findSymbolicCard(updated.id);
    if (!existing) {
        return;
    }
    core::SymbolicCardInstance next = updated;
    if (next.cachedSvg.isEmpty() && !existing->cachedSvg.isEmpty() &&
        next.analysisType == existing->analysisType && next.texCode == existing->texCode &&
        next.texAdvancedMode == existing->texAdvancedMode &&
        next.texPreamble == existing->texPreamble && next.latex == existing->latex &&
        next.targetFilter == existing->targetFilter &&
        next.variablesText == existing->variablesText) {
        next.cachedSvg = existing->cachedSvg;
        next.cachedSvgHash = existing->cachedSvgHash;
    }
    m_undoStack->push(
        new EditSymbolicCardCommand(this, updated.id, *existing, next, mergeable));
}

void SchematicCanvas::setSymbolicCardCachedSvg(const QString &cardId, const QString &svg) {
    if (auto *sc = m_document.findSymbolicCard(cardId)) {
        sc->cachedSvg = svg;
        if (!svg.isEmpty()) {
            sc->cachedSvgHash = sc->computeSourceHash();
            sc->runtimeStatus.clear();
        }
    }
    for (QGraphicsItem *item : scene()->items()) {
        if (item->type() == static_cast<int>(ItemKind::SymbolicCard)) {
            auto *sci = static_cast<SymbolicCardGraphicsItem *>(item);
            if (sci->cardId() == cardId) {
                sci->setCachedSvg(svg);
                break;
            }
        }
    }
}

void SchematicCanvas::setSymbolicCardLiveOutput(const QString &cardId,
                                                const QString &summaryText,
                                                const QString &latex,
                                                const QString &svg,
                                                const QString &runtimeStatus) {
    if (auto *sc = m_document.findSymbolicCard(cardId)) {
        sc->summaryText = summaryText;
        sc->latex = latex;
        sc->cachedSvg = svg;
        sc->cachedSvgHash = svg.isEmpty() ? QString() : sc->computeSourceHash();
        sc->runtimeStatus = runtimeStatus;
    }
    for (QGraphicsItem *item : scene()->items()) {
        if (item->type() == static_cast<int>(ItemKind::SymbolicCard)) {
            auto *sci = static_cast<SymbolicCardGraphicsItem *>(item);
            if (sci->cardId() == cardId) {
                sci->updateLiveContent(summaryText, latex, svg, runtimeStatus);
                break;
            }
        }
    }
}

QString SchematicCanvas::selectedComponentId() const {
    for (QGraphicsItem *item : scene()->selectedItems()) {
        if (item->type() == static_cast<int>(ItemKind::Component)) {
            return static_cast<ComponentGraphicsItem *>(item)->componentId();
        }
    }
    return {};
}

QString SchematicCanvas::selectedLabelId() const {
    for (QGraphicsItem *item : scene()->selectedItems()) {
        if (item->type() == static_cast<int>(ItemKind::NetLabel)) {
            return static_cast<NetLabelGraphicsItem *>(item)->labelId();
        }
        if (item->type() == static_cast<int>(ItemKind::NetLabelTag)) {
            return static_cast<NetLabelTagGraphicsItem *>(item)->labelId();
        }
    }
    return {};
}

QString SchematicCanvas::selectedCodeBlockId() const {
    for (QGraphicsItem *item : scene()->selectedItems()) {
        if (item->type() == static_cast<int>(ItemKind::CodeBlock)) {
            return static_cast<CodeBlockGraphicsItem *>(item)->codeBlockId();
        }
    }
    return {};
}

QString SchematicCanvas::selectedResultTableId() const {
    for (QGraphicsItem *item : scene()->selectedItems()) {
        if (item->type() == static_cast<int>(ItemKind::ResultTable)) {
            return static_cast<ResultTableGraphicsItem *>(item)->tableId();
        }
    }
    return {};
}

QString SchematicCanvas::selectedSymbolicCardId() const {
    for (QGraphicsItem *item : scene()->selectedItems()) {
        if (item->type() == static_cast<int>(ItemKind::SymbolicCard)) {
            return static_cast<SymbolicCardGraphicsItem *>(item)->cardId();
        }
    }
    return {};
}

void SchematicCanvas::rotateSelected() {
    if (m_mode == EditorMode::PlaceComponent) {
        m_placeRotation = (m_placeRotation + 90) % 360;
        if (m_ghostItem) {
            updateGhostComponent(m_ghostItem->pos());
        }
        return;
    }

    QList<TransformComponentsCommand::Entry> entries;
    for (QGraphicsItem *item : scene()->selectedItems()) {
        if (item->type() == static_cast<int>(ItemKind::Component)) {
            const auto *ci = static_cast<ComponentGraphicsItem *>(item);
            const auto &inst = ci->instance();
            entries.push_back({inst.id, inst.rotationDeg, inst.mirrorX,
                               (inst.rotationDeg + 90) % 360, inst.mirrorX});
        }
    }
    if (!entries.isEmpty()) {
        m_undoStack->push(new TransformComponentsCommand(this, std::move(entries), tr("Rotate")));
    }
}

void SchematicCanvas::mirrorSelected() {
    if (m_mode == EditorMode::PlaceComponent) {
        m_placeMirrorX = !m_placeMirrorX;
        if (m_ghostItem) {
            updateGhostComponent(m_ghostItem->pos());
        }
        return;
    }

    QList<TransformComponentsCommand::Entry> entries;
    for (QGraphicsItem *item : scene()->selectedItems()) {
        if (item->type() == static_cast<int>(ItemKind::Component)) {
            const auto *ci = static_cast<ComponentGraphicsItem *>(item);
            const auto &inst = ci->instance();
            entries.push_back({inst.id, inst.rotationDeg, inst.mirrorX, inst.rotationDeg,
                               !inst.mirrorX});
        }
    }
    if (!entries.isEmpty()) {
        m_undoStack->push(new TransformComponentsCommand(this, std::move(entries), tr("Mirror")));
    }
}

void SchematicCanvas::deleteSelected() {
    QList<core::ComponentInstance> comps;
    QList<core::WireSegment> wires;
    QList<core::NetLabel> labels;
    QList<core::EmbeddedPlotInstance> embeddedPlots;
    QList<core::CodeBlockInstance> codeBlocks;
    QList<core::ResultTableInstance> resultTables;
    QList<core::SymbolicCardInstance> symbolicCards;
    QSet<QString> seenLabelIds;

    for (QGraphicsItem *item : scene()->selectedItems()) {
        switch (static_cast<ItemKind>(item->type())) {
        case ItemKind::Component:
            comps.push_back(static_cast<ComponentGraphicsItem *>(item)->instance());
            break;
        case ItemKind::Wire:
            wires.push_back(static_cast<WireGraphicsItem *>(item)->segment());
            break;
        case ItemKind::NetLabel: {
            const auto &lbl = static_cast<NetLabelGraphicsItem *>(item)->label();
            if (!seenLabelIds.contains(lbl.id)) {
                seenLabelIds.insert(lbl.id);
                labels.push_back(lbl);
            }
            break;
        }
        case ItemKind::NetLabelTag: {
            const QString id = static_cast<NetLabelTagGraphicsItem *>(item)->labelId();
            if (!seenLabelIds.contains(id)) {
                if (const auto *lbl = m_document.findLabel(id)) {
                    seenLabelIds.insert(id);
                    labels.push_back(*lbl);
                }
            }
            break;
        }
        case ItemKind::EmbeddedPlot:
            embeddedPlots.push_back(static_cast<EmbeddedPlotGraphicsItem *>(item)->instance());
            break;
        case ItemKind::CodeBlock:
            codeBlocks.push_back(static_cast<CodeBlockGraphicsItem *>(item)->instance());
            break;
        case ItemKind::ResultTable:
            resultTables.push_back(static_cast<ResultTableGraphicsItem *>(item)->instance());
            break;
        case ItemKind::SymbolicCard:
            symbolicCards.push_back(static_cast<SymbolicCardGraphicsItem *>(item)->instance());
            break;
        case ItemKind::Junction:
        case ItemKind::ComponentText:
            break;
        }
    }

    if (!comps.isEmpty() || !wires.isEmpty() || !labels.isEmpty() || !embeddedPlots.isEmpty() ||
        !codeBlocks.isEmpty() || !resultTables.isEmpty() || !symbolicCards.isEmpty()) {
        m_undoStack->push(new DeleteItemsCommand(this, std::move(comps), std::move(wires),
                                                 std::move(labels), std::move(embeddedPlots),
                                                 std::move(codeBlocks), std::move(resultTables),
                                                 std::move(symbolicCards)));
    }
}

void SchematicCanvas::updateComponentProperties(const QString &compId,
                                                const QString &designator,
                                                const QMap<QString, QString> &params) {
    const auto *comp = m_document.findComponent(compId);
    if (!comp) {
        return;
    }
    core::ComponentInstance updated = *comp;
    updated.designator = designator;
    updated.parameters = params;
    updateComponentInstance(updated, false);
}

void SchematicCanvas::updateComponentInstance(const core::ComponentInstance &updated,
                                              bool mergeable) {
    const auto *comp = m_document.findComponent(updated.id);
    if (!comp) {
        return;
    }
    if (comp->designator == updated.designator && comp->parameters == updated.parameters &&
        comp->rotationDeg == updated.rotationDeg && comp->mirrorX == updated.mirrorX &&
        comp->textOffset == updated.textOffset && comp->showDesignator == updated.showDesignator &&
        comp->showValue == updated.showValue && comp->showAnnotation == updated.showAnnotation &&
        comp->annotation == updated.annotation && comp->waveformBadge == updated.waveformBadge) {
        return;
    }
    m_undoStack->push(
        new EditComponentPropertiesCommand(this, updated.id, *comp, updated, mergeable));
}

void SchematicCanvas::updateCodeBlockInstance(const core::CodeBlockInstance &updated,
                                              bool mergeable) {
    const auto *cb = m_document.findCodeBlock(updated.id);
    if (!cb) {
        return;
    }
    if (cb->title == updated.title && cb->kind == updated.kind && cb->code == updated.code &&
        cb->wrapperParams == updated.wrapperParams && cb->showCode == updated.showCode &&
        cb->enabled == updated.enabled && cb->placement == updated.placement &&
        cb->order == updated.order) {
        return;
    }
    m_undoStack->push(new EditCodeBlockCommand(this, updated.id, *cb, updated, mergeable));
}

void SchematicCanvas::updateResultTableInstance(const core::ResultTableInstance &updated,
                                                bool mergeable) {
    const auto *rt = m_document.findResultTable(updated.id);
    if (!rt) {
        return;
    }
    m_undoStack->push(new EditResultTableCommand(this, updated.id, *rt, updated, mergeable));
}

void SchematicCanvas::updateLabelName(const QString &labelId, const QString &name, bool mergeable) {
    const auto *lbl = m_document.findLabel(labelId);
    if (!lbl || lbl->name == name || name.trimmed().isEmpty()) {
        return;
    }
    m_undoStack->push(new EditLabelCommand(this, labelId, lbl->name, name.trimmed(), mergeable));
}

void SchematicCanvas::updateDocumentMetadata(const QString &title,
                                             const QStringList &directives,
                                             bool mergeable) {
    if (m_document.title() == title && m_document.spiceDirectives() == directives) {
        return;
    }
    m_undoStack->push(new EditDocumentMetadataCommand(this, m_document.title(),
                                                      m_document.spiceDirectives(), title,
                                                      directives, mergeable));
}

void SchematicCanvas::updateDocumentTitle(const QString &title, bool mergeable) {
    updateDocumentMetadata(title, m_document.spiceDirectives(), mergeable);
}

void SchematicCanvas::notifyDocumentMutated(const QSet<QString> &preserveSelectionIds) {
    rebuildScene(preserveSelectionIds);
    emit documentChanged();
    emit selectionChanged();
}

void SchematicCanvas::rebuildScene(const QSet<QString> &preserveSelectionIds) {
    const bool hadGhost = (m_ghostItem != nullptr);
    const QPointF ghostPos = hadGhost ? m_ghostItem->pos() : QPointF();
    clearInteractivePreviews();

    scene()->blockSignals(true);
    scene()->clear();

    for (const auto &wire : m_document.wires()) {
        auto *wItem = new WireGraphicsItem(wire, m_gridStep);
        scene()->addItem(wItem);
        if (preserveSelectionIds.contains(wire.id)) {
            wItem->setSelected(true);
        }
    }

    for (const auto &comp : m_document.components()) {
        const core::SymbolDefinition *sym =
            m_symbolLibrary ? m_symbolLibrary->find(comp.symbolId) : nullptr;
        auto *cItem = new ComponentGraphicsItem(comp, sym, m_gridStep, false);
        scene()->addItem(cItem);

        if (!sym || !sym->isGround) {
            auto *tItem =
                new ComponentTextGraphicsItem(comp, sym, kTextSnapStep, m_gridStep, false);
            if (tItem->hasVisibleContent()) {
                cItem->setCompanionTextItem(tItem);
                scene()->addItem(tItem);
            } else {
                delete tItem;
            }
        }

        if (preserveSelectionIds.contains(comp.id)) {
            cItem->setSelected(true);
        }
    }

    for (const auto &lbl : m_document.labels()) {
        auto *lAnchor = new NetLabelGraphicsItem(lbl, m_gridStep, false);
        auto *lTag =
            new NetLabelTagGraphicsItem(lbl, lAnchor, kTextSnapStep, m_gridStep, false);
        lAnchor->setCompanionTagItem(lTag);
        scene()->addItem(lAnchor);
        scene()->addItem(lTag);
        if (preserveSelectionIds.contains(lbl.id)) {
            lAnchor->setSelected(true);
        }
    }

    for (const auto &ep : m_document.embeddedPlots()) {
        auto *epItem = new EmbeddedPlotGraphicsItem(ep, &m_simulationDataset, m_gridStep);
        scene()->addItem(epItem);
        if (preserveSelectionIds.contains(ep.id)) {
            epItem->setSelected(true);
        }
    }

    m_calcContext =
        plotting::CalculationEngine::evaluateEquations(m_simulationDataset, m_document.codeBlocks());

    for (const auto &cb : m_document.codeBlocks()) {
        auto *cbItem = new CodeBlockGraphicsItem(cb, m_codeSyntaxProvider, m_gridStep, false);
        scene()->addItem(cbItem);
        if (preserveSelectionIds.contains(cb.id)) {
            cbItem->setSelected(true);
        }
    }

    for (const auto &rt : m_document.resultTables()) {
        auto *rtItem =
            new ResultTableGraphicsItem(rt, &m_simulationDataset, &m_calcContext, m_gridStep, false);
        scene()->addItem(rtItem);
        if (preserveSelectionIds.contains(rt.id)) {
            rtItem->setSelected(true);
        }
    }

    for (const auto &sc : m_document.symbolicCards()) {
        auto *scItem = new SymbolicCardGraphicsItem(sc, m_gridStep, false);
        scene()->addItem(scItem);
        if (preserveSelectionIds.contains(sc.id)) {
            scItem->setSelected(true);
        }
    }

    rebuildJunctions();
    scene()->blockSignals(false);
    refreshCalculatedTables();

    if (hadGhost && m_mode == EditorMode::PlaceComponent) {
        updateGhostComponent(ghostPos);
    }
}

void SchematicCanvas::rebuildJunctions() {
    QMap<IntPt, int> endpointDegree;
    QSet<IntPt> tJunctionPoints;

    for (const auto &w : m_document.wires()) {
        endpointDegree[toIntPt(w.start)] += 1;
        endpointDegree[toIntPt(w.end)] += 1;
    }

    if (m_symbolLibrary) {
        for (const auto &comp : m_document.components()) {
            const auto *sym = m_symbolLibrary->find(comp.symbolId);
            if (!sym) {
                continue;
            }
            for (const auto &pin : sym->pins) {
                const QPointF sp = core::transformSymbolPoint(
                    pin.position, comp.position, comp.rotationDeg, comp.mirrorX);
                endpointDegree[toIntPt(sp)] += 1;
            }
        }
    }

    const QList<IntPt> allNodes = endpointDegree.keys();
    for (const auto &w : m_document.wires()) {
        const IntPt a = toIntPt(w.start);
        const IntPt b = toIntPt(w.end);
        for (const IntPt &pt : allNodes) {
            if (strictlyOnSegment(pt, a, b)) {
                tJunctionPoints.insert(pt);
            }
        }
    }

    QSet<IntPt> junctionPositions = tJunctionPoints;
    for (auto it = endpointDegree.cbegin(); it != endpointDegree.cend(); ++it) {
        if (it.value() >= 3) {
            junctionPositions.insert(it.key());
        }
    }

    for (const IntPt &jp : junctionPositions) {
        scene()->addItem(new JunctionGraphicsItem(QPointF(jp.x, jp.y)));
    }
}

void SchematicCanvas::updateGhostComponent(const QPointF &scenePos) {
    if (!m_symbolLibrary) {
        return;
    }
    const auto *sym = m_symbolLibrary->find(m_placeSymbolId);
    if (!sym) {
        return;
    }

    if (m_ghostItem) {
        scene()->removeItem(m_ghostItem);
        delete m_ghostItem;
        m_ghostItem = nullptr;
    }
    if (m_ghostTextItem) {
        scene()->removeItem(m_ghostTextItem);
        delete m_ghostTextItem;
        m_ghostTextItem = nullptr;
    }

    core::ComponentInstance preview;
    preview.id = QStringLiteral("__ghost__");
    preview.designator = m_document.nextDesignator(sym->spice.prefix);
    preview.symbolId = sym->id;
    preview.position = snapToGrid(scenePos);
    preview.rotationDeg = m_placeRotation;
    preview.mirrorX = m_placeMirrorX;
    preview.parameters = sym->spice.defaultParams;

    m_ghostItem = new ComponentGraphicsItem(preview, sym, m_gridStep, true);
    scene()->addItem(m_ghostItem);

    if (!sym->isGround) {
        m_ghostTextItem =
            new ComponentTextGraphicsItem(preview, sym, kTextSnapStep, m_gridStep, true);
        scene()->addItem(m_ghostTextItem);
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

void SchematicCanvas::updateGhostResultTable(const QPointF &scenePos) {
    const QPointF snapped = snapToGrid(scenePos);
    if (!m_ghostResultTable) {
        core::ResultTableInstance preview = m_placeResultTableTemplate;
        preview.position = snapped;
        m_ghostResultTable = new ResultTableGraphicsItem(
            preview, &m_simulationDataset, &m_calcContext, m_gridStep, true);
        scene()->addItem(m_ghostResultTable);
    } else {
        m_ghostResultTable->setPos(snapped);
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

ComponentTextGraphicsItem *SchematicCanvas::findTextItemByComponentId(const QString &compId) const {
    for (QGraphicsItem *item : scene()->items()) {
        if (item->type() == static_cast<int>(ItemKind::ComponentText)) {
            auto *ti = static_cast<ComponentTextGraphicsItem *>(item);
            if (ti->componentId() == compId) {
                return ti;
            }
        }
    }
    return nullptr;
}

NetLabelTagGraphicsItem *SchematicCanvas::findTagItemByLabelId(const QString &labelId) const {
    for (QGraphicsItem *item : scene()->items()) {
        if (item->type() == static_cast<int>(ItemKind::NetLabelTag)) {
            auto *ti = static_cast<NetLabelTagGraphicsItem *>(item);
            if (ti->labelId() == labelId) {
                return ti;
            }
        }
    }
    return nullptr;
}

void SchematicCanvas::normalizeMultiSelection() {
    QSet<QString> selectedCompIds;
    QSet<QString> selectedLabelIds;
    for (QGraphicsItem *item : scene()->selectedItems()) {
        if (item->type() == static_cast<int>(ItemKind::Component)) {
            selectedCompIds.insert(static_cast<ComponentGraphicsItem *>(item)->componentId());
        } else if (item->type() == static_cast<int>(ItemKind::NetLabel)) {
            selectedLabelIds.insert(static_cast<NetLabelGraphicsItem *>(item)->labelId());
        }
    }
    if (selectedCompIds.isEmpty() && selectedLabelIds.isEmpty()) {
        return;
    }
    for (QGraphicsItem *item : scene()->selectedItems()) {
        if (item->type() == static_cast<int>(ItemKind::ComponentText)) {
            if (selectedCompIds.contains(
                    static_cast<ComponentTextGraphicsItem *>(item)->componentId())) {
                item->setSelected(false);
            }
        } else if (item->type() == static_cast<int>(ItemKind::NetLabelTag)) {
            if (selectedLabelIds.contains(
                    static_cast<NetLabelTagGraphicsItem *>(item)->labelId())) {
                item->setSelected(false);
            }
        }
    }
}

void SchematicCanvas::drawBackground(QPainter *painter, const QRectF &rect) {
    const QPalette pal = palette();
    painter->fillRect(rect, m_appearance.resolvedBackground(pal));

    const QColor baseGridColor = m_appearance.resolvedGridColor(pal);
    QColor minorGridColor = baseGridColor;
    minorGridColor.setAlphaF(m_appearance.gridStyle == GridStyle::Lines ? 0.14 : 0.22);

    QColor majorGridColor = baseGridColor;
    majorGridColor.setAlphaF(m_appearance.gridStyle == GridStyle::Lines ? 0.28 : 0.40);

    QColor axisColor = m_appearance.resolvedSelectionColor(pal);
    axisColor.setAlphaF(0.42);

    const qreal step = static_cast<qreal>(m_gridStep);
    const qreal majorStep = step * 5.0;
    const qreal effectiveStep = (m_zoomFactor < 0.45) ? majorStep : step;

    const qreal left = std::floor(rect.left() / effectiveStep) * effectiveStep;
    const qreal top = std::floor(rect.top() / effectiveStep) * effectiveStep;

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, false);

    if (m_appearance.gridStyle == GridStyle::Dots) {
        QList<QPointF> minorPoints;
        QList<QPointF> majorPoints;

        for (qreal x = left; x <= rect.right(); x += effectiveStep) {
            const bool isMajorX = std::abs(std::fmod(x, majorStep)) < 1e-3;
            for (qreal y = top; y <= rect.bottom(); y += effectiveStep) {
                const bool isMajorY = std::abs(std::fmod(y, majorStep)) < 1e-3;
                if (isMajorX && isMajorY) {
                    majorPoints.append(QPointF(x, y));
                } else {
                    minorPoints.append(QPointF(x, y));
                }
            }
        }

        if (!minorPoints.isEmpty()) {
            QPen minorPen(minorGridColor);
            minorPen.setCosmetic(true);
            minorPen.setWidthF(1.0);
            painter->setPen(minorPen);
            painter->drawPoints(minorPoints.constData(), static_cast<int>(minorPoints.size()));
        }

        if (!majorPoints.isEmpty()) {
            QPen majorPen(majorGridColor);
            majorPen.setCosmetic(true);
            majorPen.setWidthF(2.0);
            painter->setPen(majorPen);
            painter->drawPoints(majorPoints.constData(), static_cast<int>(majorPoints.size()));
        }
    } else if (m_appearance.gridStyle == GridStyle::Lines) {
        QPen minorPen(minorGridColor);
        minorPen.setCosmetic(true);
        minorPen.setWidthF(1.0);
        QPen majorPen(majorGridColor);
        majorPen.setCosmetic(true);
        majorPen.setWidthF(1.0);

        for (qreal x = left; x <= rect.right(); x += effectiveStep) {
            const bool isMajor = std::abs(std::fmod(x, majorStep)) < 1e-3;
            painter->setPen(isMajor ? majorPen : minorPen);
            painter->drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom()));
        }
        for (qreal y = top; y <= rect.bottom(); y += effectiveStep) {
            const bool isMajor = std::abs(std::fmod(y, majorStep)) < 1e-3;
            painter->setPen(isMajor ? majorPen : minorPen);
            painter->drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));
        }
    }

    QPen axisPen(axisColor);
    axisPen.setCosmetic(true);
    axisPen.setWidthF(1.0);
    painter->setPen(axisPen);
    const qreal crossHalf = step * 1.5;
    painter->drawLine(QPointF(-crossHalf, 0.0), QPointF(crossHalf, 0.0));
    painter->drawLine(QPointF(0.0, -crossHalf), QPointF(0.0, crossHalf));

    painter->restore();
}

void SchematicCanvas::drawForeground(QPainter *painter, const QRectF &rect) {
    QGraphicsView::drawForeground(painter, rect);
    if (!shouldShowCrosshair()) {
        return;
    }

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, false);

    QColor guideColor = m_appearance.resolvedCrosshairColor(palette());
    guideColor.setAlphaF(0.55);
    QPen guidePen(guideColor, 1.0, Qt::DashLine);
    guidePen.setCosmetic(true);
    painter->setPen(guidePen);

    const qreal x = m_crosshairScenePos.x();
    const qreal y = m_crosshairScenePos.y();
    painter->drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));
    painter->drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom()));

    // Subtle crisp intersection tick
    QColor centerColor = m_appearance.resolvedCrosshairColor(palette());
    centerColor.setAlphaF(0.9);
    QPen centerPen(centerColor, 1.4, Qt::SolidLine);
    centerPen.setCosmetic(true);
    painter->setPen(centerPen);
    const qreal half = 6.0 / std::max(0.25, m_zoomFactor);
    painter->drawLine(QPointF(x - half, y), QPointF(x + half, y));
    painter->drawLine(QPointF(x, y - half), QPointF(x, y + half));

    painter->restore();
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
        QGraphicsItem *hit = itemAt(event->pos());
        if (hit) {
            if (hit->type() == static_cast<int>(ItemKind::Component)) {
                emit componentDoubleClicked(static_cast<ComponentGraphicsItem *>(hit)->componentId());
                event->accept();
                return;
            }
            if (hit->type() == static_cast<int>(ItemKind::ComponentText)) {
                emit componentDoubleClicked(
                    static_cast<ComponentTextGraphicsItem *>(hit)->componentId());
                event->accept();
                return;
            }
            if (hit->type() == static_cast<int>(ItemKind::NetLabel)) {
                emit labelDoubleClicked(static_cast<NetLabelGraphicsItem *>(hit)->labelId());
                event->accept();
                return;
            }
            if (hit->type() == static_cast<int>(ItemKind::NetLabelTag)) {
                emit labelDoubleClicked(static_cast<NetLabelTagGraphicsItem *>(hit)->labelId());
                event->accept();
                return;
            }
            if (hit->type() == static_cast<int>(ItemKind::EmbeddedPlot)) {
                emit embeddedPlotDoubleClicked(
                    static_cast<EmbeddedPlotGraphicsItem *>(hit)->plotId());
                event->accept();
                return;
            }
            if (hit->type() == static_cast<int>(ItemKind::CodeBlock)) {
                emit codeBlockDoubleClicked(
                    static_cast<CodeBlockGraphicsItem *>(hit)->codeBlockId());
                event->accept();
                return;
            }
            if (hit->type() == static_cast<int>(ItemKind::ResultTable)) {
                emit resultTableDoubleClicked(
                    static_cast<ResultTableGraphicsItem *>(hit)->tableId());
                event->accept();
                return;
            }
            if (hit->type() == static_cast<int>(ItemKind::SymbolicCard)) {
                emit symbolicCardDoubleClicked(
                    static_cast<SymbolicCardGraphicsItem *>(hit)->cardId());
                event->accept();
                return;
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

        if (m_mode == EditorMode::PlaceResultTable) {
            core::ResultTableInstance rt = m_placeResultTableTemplate;
            rt.id = core::SchematicDocument::generateId(QStringLiteral("table"));
            rt.position = snapped;
            setSelectMode();
            m_undoStack->push(new AddResultTableCommand(this, std::move(rt)));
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
            // Stay in PlaceLabel mode until the user presses Esc or right-clicks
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
                QGraphicsItem *hit = itemAt(event->pos());
                if (hit) {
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

    QGraphicsView::mousePressEvent(event);

    if (event->button() == Qt::LeftButton && m_mode == EditorMode::Select) {
        normalizeMultiSelection();

        m_trackingMove = false;
        for (QGraphicsItem *item : scene()->selectedItems()) {
            if (item->type() == static_cast<int>(ItemKind::Component)) {
                static_cast<ComponentGraphicsItem *>(item)->rememberDragStart();
                m_trackingMove = true;
            } else if (item->type() == static_cast<int>(ItemKind::Wire)) {
                static_cast<WireGraphicsItem *>(item)->rememberDragStart();
                m_trackingMove = true;
            } else if (item->type() == static_cast<int>(ItemKind::NetLabel)) {
                static_cast<NetLabelGraphicsItem *>(item)->rememberDragStart();
                m_trackingMove = true;
            } else if (item->type() == static_cast<int>(ItemKind::ComponentText)) {
                static_cast<ComponentTextGraphicsItem *>(item)->rememberDragStart();
                m_trackingMove = true;
            } else if (item->type() == static_cast<int>(ItemKind::NetLabelTag)) {
                static_cast<NetLabelTagGraphicsItem *>(item)->rememberDragStart();
                m_trackingMove = true;
            } else if (item->type() == static_cast<int>(ItemKind::EmbeddedPlot)) {
                static_cast<EmbeddedPlotGraphicsItem *>(item)->rememberDragStart();
                m_trackingMove = true;
            } else if (item->type() == static_cast<int>(ItemKind::CodeBlock)) {
                static_cast<CodeBlockGraphicsItem *>(item)->rememberDragStart();
                m_trackingMove = true;
            } else if (item->type() == static_cast<int>(ItemKind::ResultTable)) {
                static_cast<ResultTableGraphicsItem *>(item)->rememberDragStart();
                m_trackingMove = true;
            } else if (item->type() == static_cast<int>(ItemKind::SymbolicCard)) {
                static_cast<SymbolicCardGraphicsItem *>(item)->rememberDragStart();
                m_trackingMove = true;
            }
        }
        if (m_trackingMove) {
            m_hasCrosshairPos = true;
            m_crosshairScenePos = snapped;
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

    if (m_mode == EditorMode::PlaceComponent) {
        updateGhostComponent(scenePos);
    } else if (m_mode == EditorMode::PlaceLabel) {
        updateGhostLabel(scenePos);
    } else if (m_mode == EditorMode::PlaceCodeBlock) {
        updateGhostCodeBlock(scenePos);
    } else if (m_mode == EditorMode::PlaceResultTable) {
        updateGhostResultTable(scenePos);
    } else if (m_mode == EditorMode::PlaceSymbolicCard) {
        updateGhostSymbolicCard(scenePos);
    } else if (m_mode == EditorMode::DrawWire && m_wireDrawing) {
        updateWirePreview(scenePos);
    } else if (m_mode == EditorMode::MoveText) {
        if (m_movingCompTextItem) {
            m_movingCompTextItem->setPos(snapToStep(scenePos, kTextSnapStep));
        } else if (m_movingLabelTagItem) {
            m_movingLabelTagItem->setPos(snapToStep(scenePos, kTextSnapStep));
        }
    } else {
        QGraphicsView::mouseMoveEvent(event);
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
            if (item->type() == static_cast<int>(ItemKind::Component)) {
                auto *ci = static_cast<ComponentGraphicsItem *>(item);
                if (ci->pos() != ci->dragStartPos()) {
                    moved.push_back({ci->componentId(), MoveItemsCommand::TargetKind::Component,
                                     ci->dragStartPos(), ci->pos()});
                }
            } else if (item->type() == static_cast<int>(ItemKind::Wire)) {
                auto *wi = static_cast<WireGraphicsItem *>(item);
                if (wi->pos() != wi->dragStartPos()) {
                    moved.push_back({wi->wireId(), MoveItemsCommand::TargetKind::Wire,
                                     wi->dragStartPos(), wi->pos()});
                }
            } else if (item->type() == static_cast<int>(ItemKind::NetLabel)) {
                auto *li = static_cast<NetLabelGraphicsItem *>(item);
                if (li->pos() != li->dragStartPos()) {
                    moved.push_back({li->labelId(), MoveItemsCommand::TargetKind::Label,
                                     li->dragStartPos(), li->pos()});
                }
            } else if (item->type() == static_cast<int>(ItemKind::ComponentText)) {
                auto *ti = static_cast<ComponentTextGraphicsItem *>(item);
                if (ti->pos() != ti->dragStartPos()) {
                    const QPointF oldOffset = ti->dragStartPos() - ti->baseAnchorScenePos();
                    const QPointF newOffset = ti->currentTextOffset();
                    moved.push_back({ti->componentId(), MoveItemsCommand::TargetKind::ComponentText,
                                     oldOffset, newOffset});
                }
            } else if (item->type() == static_cast<int>(ItemKind::NetLabelTag)) {
                auto *ti = static_cast<NetLabelTagGraphicsItem *>(item);
                if (ti->pos() != ti->dragStartPos()) {
                    const QPointF oldOffset = ti->dragStartPos() - ti->anchorScenePos();
                    const QPointF newOffset = ti->currentTextOffset();
                    moved.push_back({ti->labelId(), MoveItemsCommand::TargetKind::LabelTag,
                                     oldOffset, newOffset});
                }
            } else if (item->type() == static_cast<int>(ItemKind::EmbeddedPlot)) {
                auto *ep = static_cast<EmbeddedPlotGraphicsItem *>(item);
                if (ep->pos() != ep->dragStartPos()) {
                    moved.push_back({ep->plotId(), MoveItemsCommand::TargetKind::EmbeddedPlot,
                                     ep->dragStartPos(), ep->pos()});
                }
            } else if (item->type() == static_cast<int>(ItemKind::CodeBlock)) {
                auto *cb = static_cast<CodeBlockGraphicsItem *>(item);
                if (cb->pos() != cb->dragStartPos()) {
                    moved.push_back({cb->codeBlockId(), MoveItemsCommand::TargetKind::CodeBlock,
                                     cb->dragStartPos(), cb->pos()});
                }
            } else if (item->type() == static_cast<int>(ItemKind::ResultTable)) {
                auto *rt = static_cast<ResultTableGraphicsItem *>(item);
                if (rt->pos() != rt->dragStartPos()) {
                    moved.push_back({rt->tableId(), MoveItemsCommand::TargetKind::ResultTable,
                                     rt->dragStartPos(), rt->pos()});
                }
            } else if (item->type() == static_cast<int>(ItemKind::SymbolicCard)) {
                auto *sc = static_cast<SymbolicCardGraphicsItem *>(item);
                if (sc->pos() != sc->dragStartPos()) {
                    moved.push_back({sc->cardId(), MoveItemsCommand::TargetKind::SymbolicCard,
                                     sc->dragStartPos(), sc->pos()});
                }
            }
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
