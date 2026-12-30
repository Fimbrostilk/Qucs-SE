#include "qucsse/schematic/schematic_canvas.h"

#include "qucsse/plotting/si_formatter.h"
#include "schematic_items.h"
#include "schematic_items_internal.h"
#include "undo_commands.h"

#include <QGraphicsScene>
#include <QPainter>
#include <QPalette>
#include <QPen>
#include <QRegularExpression>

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

QString itemDocumentId(const QGraphicsItem *item) {
    if (!item) {
        return {};
    }
    switch (static_cast<ItemKind>(item->type())) {
    case ItemKind::Component:
        return static_cast<const ComponentGraphicsItem *>(item)->componentId();
    case ItemKind::Wire:
        return static_cast<const WireGraphicsItem *>(item)->wireId();
    case ItemKind::NetLabel:
        return static_cast<const NetLabelGraphicsItem *>(item)->labelId();
    case ItemKind::NetLabelTag:
        return static_cast<const NetLabelTagGraphicsItem *>(item)->labelId();
    case ItemKind::EmbeddedPlot:
        return static_cast<const EmbeddedPlotGraphicsItem *>(item)->plotId();
    case ItemKind::CodeBlock:
        return static_cast<const CodeBlockGraphicsItem *>(item)->codeBlockId();
    case ItemKind::SymbolicCard:
        return static_cast<const SymbolicCardGraphicsItem *>(item)->cardId();
    case ItemKind::Junction:
    case ItemKind::ComponentText:
        return {};
    }
    return {};
}

QString formatEvaluatedValue(const plotting::EvaluatedTrace &tr,
                             qsizetype idx,
                             core::ComplexFormat fmt,
                             int precision) {
    if (!tr.valid) {
        return tr.error.isEmpty() ? QStringLiteral("--") : QStringLiteral("Err");
    }
    if (tr.isComplex && !tr.complexY.isEmpty()) {
        const qsizetype safeIdx = std::clamp<qsizetype>(idx, 0, tr.complexY.size() - 1);
        return plotting::SiFormatter::formatComplex(tr.complexY.at(safeIdx), fmt, tr.yUnit,
                                                    precision);
    }
    if (!tr.y.isEmpty()) {
        const qsizetype safeIdx = std::clamp<qsizetype>(idx, 0, tr.y.size() - 1);
        return plotting::SiFormatter::format(tr.y.at(safeIdx), tr.yUnit, precision);
    }
    return QStringLiteral("--");
}

QString filterRawOutput(const QString &rawLog, const QString &filter) {
    const QString f = filter.trimmed();
    if (f.isEmpty() || rawLog.isEmpty()) {
        return rawLog;
    }
    static const QRegularExpression lineSplitRe(QStringLiteral("\\r?\\n"));
    const QStringList lines = rawLog.split(lineSplitRe);
    QStringList matched;
    for (const QString &ln : lines) {
        if (ln.contains(f, Qt::CaseInsensitive)) {
            matched << ln;
        }
    }
    return matched.join(QLatin1Char('\n'));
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
    rebuildScene(currentSelectedIds());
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
    rebuildScene(currentSelectedIds());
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
    m_simulationDataset = simulation::SimulationDataset{};
    m_rawSimulationLog.clear();
    m_calcContext = plotting::CalculationContext{};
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
    rebuildScene(currentSelectedIds());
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
    return detail::snapToStep(pt, step);
}

QPointF SchematicCanvas::snapToGrid(const QPointF &pt) const {
    return detail::snapToStep(pt, m_gridStep);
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

void SchematicCanvas::setSimulationDataset(const simulation::SimulationDataset &dataset) {
    setSimulationOutput(dataset, m_rawSimulationLog);
}

void SchematicCanvas::setSimulationOutput(const simulation::SimulationDataset &dataset,
                                          const QString &rawLog) {
    m_simulationDataset = dataset;
    m_rawSimulationLog = rawLog;
    refreshLiveResults();
    for (QGraphicsItem *item : scene()->items()) {
        if (item->type() == static_cast<int>(ItemKind::EmbeddedPlot)) {
            static_cast<EmbeddedPlotGraphicsItem *>(item)->refreshDataset(&m_simulationDataset,
                                                                          &m_calcContext);
        }
    }
}

void SchematicCanvas::setRawSimulationOutput(const QString &rawLog) {
    m_rawSimulationLog = rawLog;
    updateLiveRawCards();
}

void SchematicCanvas::refreshLiveResults() {
    m_calcContext = plotting::CalculationEngine::buildContext(m_simulationDataset);
    updateLiveVarsCards();
    updateLiveRawCards();
}

void SchematicCanvas::updateLiveRawCards() {
    if (m_rawSimulationLog.isEmpty()) {
        return;
    }
    for (const auto &card : m_document.symbolicCards()) {
        if (!card.isRawDisplay()) {
            continue;
        }
        const QString filtered = filterRawOutput(m_rawSimulationLog, card.targetFilter);
        const QString status =
            (!card.targetFilter.trimmed().isEmpty() && filtered.trimmed().isEmpty())
                ? tr("No lines matched filter '%1'.").arg(card.targetFilter.trimmed())
                : QString();
        setSymbolicCardLiveOutput(card.id, filtered, QString(), QString(), status);
    }
}

void SchematicCanvas::updateLiveVarsCards() {
    if (m_document.simulationEngine() == QStringLiteral("lcapy") ||
        m_simulationDataset.isEmpty()) {
        return;
    }

    static const QRegularExpression assignRe(QStringLiteral("^([^=<>!]+?)\\s*=\\s*(?!=)(.+)$"));
    static const QRegularExpression lineSplitRe(QStringLiteral("[\\r\\n]+"));

    for (const auto &card : m_document.symbolicCards()) {
        if (card.analysisType != QStringLiteral("live_vars")) {
            continue;
        }
        struct VarQuery {
            QString label;
            QString expr;
        };
        QList<VarQuery> queries;
        const QStringList rawLines = card.variablesText.split(lineSplitRe, Qt::SkipEmptyParts);
        for (const QString &rawLine : rawLines) {
            const QString trimmed = rawLine.trimmed();
            if (trimmed.isEmpty() || trimmed.startsWith(QLatin1Char('#')) ||
                trimmed.startsWith(QLatin1Char('*')) || trimmed.startsWith(QStringLiteral("//"))) {
                continue;
            }
            const auto m = assignRe.match(trimmed);
            if (m.hasMatch()) {
                queries.push_back({m.captured(1).trimmed(), m.captured(2).trimmed()});
            } else {
                queries.push_back({trimmed, trimmed});
            }
        }
        if (queries.isEmpty()) {
            for (const auto &ov : m_calcContext.orderedVariables) {
                queries.push_back({ov.name, ov.name});
            }
        }

        QStringList outLines;
        QStringList errors;
        for (const auto &q : queries) {
            const auto tr = plotting::ExpressionEngine::evaluateInDataset(
                m_simulationDataset, QString(), q.expr, &m_calcContext.variablesByLowerName);
            if (!tr.valid) {
                if (!tr.error.isEmpty()) {
                    errors << QStringLiteral("%1: %2").arg(q.label, tr.error);
                }
                outLines << QStringLiteral("%1 = Error").arg(q.label);
                continue;
            }
            const QString valStr = formatEvaluatedValue(tr, 0, card.complexFormat, card.precision);
            outLines << QStringLiteral("%1 = %2").arg(q.label, valStr);
        }

        const QString status = errors.isEmpty() ? QString() : errors.join(QStringLiteral("; "));
        setSymbolicCardLiveOutput(card.id, outLines.join(QLatin1Char('\n')), QString(), QString(),
                                  status);
    }
}

QPointF SchematicCanvas::suggestItemPosition(const QPointF &emptyFallback,
                                             bool placeBelow,
                                             qreal offset) const {
    const QRectF used = scene()->itemsBoundingRect();
    if (used.isEmpty()) {
        return emptyFallback;
    }
    return placeBelow ? snapToGrid(QPointF(used.left(), used.bottom() + offset))
                      : snapToGrid(QPointF(used.right() + offset, used.top()));
}

void SchematicCanvas::addEmbeddedPlot(const QJsonObject &figureJson) {
    core::EmbeddedPlotInstance ep;
    ep.id = core::SchematicDocument::generateId(QStringLiteral("eplot"));
    ep.position = suggestItemPosition(QPointF(160.0, -120.0), false, 60.0);
    ep.size = QSizeF(380.0, 260.0);
    ep.figureJson = figureJson;
    m_undoStack->push(new AddEmbeddedPlotCommand(this, std::move(ep)));
}

void SchematicCanvas::resizeEmbeddedPlot(const QString &plotId, const QSizeF &newSize) {
    const auto *ep = m_document.findEmbeddedPlot(plotId);
    if (!ep) {
        return;
    }
    const QSizeF clamped(std::max<qreal>(180.0, newSize.width()),
                         std::max<qreal>(120.0, newSize.height()));
    if (ep->size == clamped) {
        return;
    }
    m_undoStack->push(new ResizeEmbeddedPlotCommand(this, plotId, ep->size, clamped));
}

void SchematicCanvas::updateEmbeddedPlotFigure(const QString &plotId,
                                               const QJsonObject &newFigureJson) {
    const auto *ep = m_document.findEmbeddedPlot(plotId);
    if (!ep || ep->figureJson == newFigureJson) {
        return;
    }
    m_undoStack->push(
        new UpdateEmbeddedPlotFigureCommand(this, plotId, ep->figureJson, newFigureJson));
}

void SchematicCanvas::addCodeBlockAtSuggestedPos(core::CodeBlockInstance block) {
    if (block.id.isEmpty()) {
        block.id = core::SchematicDocument::generateId(QStringLiteral("code"));
    }
    block.position = suggestItemPosition(QPointF(-120.0, 120.0), true, 40.0);
    m_undoStack->push(new AddCodeBlockCommand(this, std::move(block)));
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
    card.position = suggestItemPosition(QPointF(160.0, -80.0), false, 40.0);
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
    if (existing->title == next.title && existing->analysisType == next.analysisType &&
        existing->nodePos == next.nodePos && existing->nodeNeg == next.nodeNeg &&
        existing->inPos == next.inPos && existing->inNeg == next.inNeg &&
        existing->symbolicValues == next.symbolicValues &&
        existing->removePortSources == next.removePortSources &&
        existing->omegaValue == next.omegaValue && existing->omegaUnit == next.omegaUnit &&
        existing->summaryText == next.summaryText && existing->latex == next.latex &&
        existing->targetFilter == next.targetFilter &&
        existing->variablesText == next.variablesText && existing->texCode == next.texCode &&
        existing->texAdvancedMode == next.texAdvancedMode &&
        existing->texPreamble == next.texPreamble && existing->showFrame == next.showFrame &&
        existing->complexFormat == next.complexFormat && existing->precision == next.precision &&
        existing->cachedSvg == next.cachedSvg && existing->cachedSvgHash == next.cachedSvgHash &&
        existing->runtimeStatus == next.runtimeStatus && existing->position == next.position &&
        existing->size == next.size) {
        return;
    }
    m_undoStack->push(new EditSymbolicCardCommand(this, updated.id, *existing, next, mergeable));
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

QSet<QString> SchematicCanvas::currentSelectedIds() const {
    QSet<QString> ids;
    if (!scene()) {
        return ids;
    }
    for (const QGraphicsItem *item : scene()->selectedItems()) {
        const QString id = itemDocumentId(item);
        if (!id.isEmpty()) {
            ids.insert(id);
        }
    }
    return ids;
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
            const auto &inst = static_cast<ComponentGraphicsItem *>(item)->instance();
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
            const auto &inst = static_cast<ComponentGraphicsItem *>(item)->instance();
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
        case ItemKind::SymbolicCard:
            symbolicCards.push_back(static_cast<SymbolicCardGraphicsItem *>(item)->instance());
            break;
        case ItemKind::Junction:
        case ItemKind::ComponentText:
            break;
        }
    }

    if (!comps.isEmpty() || !wires.isEmpty() || !labels.isEmpty() || !embeddedPlots.isEmpty() ||
        !codeBlocks.isEmpty() || !symbolicCards.isEmpty()) {
        m_undoStack->push(new DeleteItemsCommand(this, std::move(comps), std::move(wires),
                                                 std::move(labels), std::move(embeddedPlots),
                                                 std::move(codeBlocks), std::move(symbolicCards)));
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

    // Seed simulator-native measurements once up front for embedded plots & live displays
    m_calcContext = plotting::CalculationEngine::buildContext(m_simulationDataset);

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
            auto *tItem = new ComponentTextGraphicsItem(comp, sym, false);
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
        auto *lTag = new NetLabelTagGraphicsItem(lbl, lAnchor, kTextSnapStep, m_gridStep, false);
        lAnchor->setCompanionTagItem(lTag);
        scene()->addItem(lAnchor);
        scene()->addItem(lTag);
        if (preserveSelectionIds.contains(lbl.id)) {
            lAnchor->setSelected(true);
        }
    }

    for (const auto &ep : m_document.embeddedPlots()) {
        auto *epItem =
            new EmbeddedPlotGraphicsItem(ep, &m_simulationDataset, &m_calcContext, m_gridStep);
        scene()->addItem(epItem);
        if (preserveSelectionIds.contains(ep.id)) {
            epItem->setSelected(true);
        }
    }

    for (const auto &cb : m_document.codeBlocks()) {
        auto *cbItem = new CodeBlockGraphicsItem(cb, m_codeSyntaxProvider, m_gridStep, false);
        scene()->addItem(cbItem);
        if (preserveSelectionIds.contains(cb.id)) {
            cbItem->setSelected(true);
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
    updateLiveVarsCards();
    updateLiveRawCards();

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
    QSet<QString> selectedLabelIds;
    for (QGraphicsItem *item : scene()->selectedItems()) {
        if (item->type() == static_cast<int>(ItemKind::NetLabel)) {
            selectedLabelIds.insert(static_cast<NetLabelGraphicsItem *>(item)->labelId());
        }
    }
    if (selectedLabelIds.isEmpty()) {
        return;
    }
    for (QGraphicsItem *item : scene()->selectedItems()) {
        if (item->type() == static_cast<int>(ItemKind::NetLabelTag)) {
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

    const int stepInt = std::max(5, m_gridStep);
    const int stride = (m_zoomFactor < 0.45) ? 5 : 1;
    const int effStepInt = stepInt * stride;

    const long long xIdxStart =
        static_cast<long long>(std::floor(rect.left() / static_cast<qreal>(effStepInt)));
    const long long xIdxEnd =
        static_cast<long long>(std::ceil(rect.right() / static_cast<qreal>(effStepInt)));
    const long long yIdxStart =
        static_cast<long long>(std::floor(rect.top() / static_cast<qreal>(effStepInt)));
    const long long yIdxEnd =
        static_cast<long long>(std::ceil(rect.bottom() / static_cast<qreal>(effStepInt)));

    auto isMajorIndex = [stride](long long idx) {
        return (stride == 5) || ((idx % 5) == 0);
    };

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, false);

    if (m_appearance.gridStyle == GridStyle::Dots) {
        QList<QPointF> minorPoints;
        QList<QPointF> majorPoints;

        for (long long ix = xIdxStart; ix <= xIdxEnd; ++ix) {
            const qreal x = static_cast<qreal>(ix * effStepInt);
            const bool isMajorX = isMajorIndex(ix);
            for (long long iy = yIdxStart; iy <= yIdxEnd; ++iy) {
                const qreal y = static_cast<qreal>(iy * effStepInt);
                if (isMajorX && isMajorIndex(iy)) {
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

        for (long long ix = xIdxStart; ix <= xIdxEnd; ++ix) {
            const qreal x = static_cast<qreal>(ix * effStepInt);
            painter->setPen(isMajorIndex(ix) ? majorPen : minorPen);
            painter->drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom()));
        }
        for (long long iy = yIdxStart; iy <= yIdxEnd; ++iy) {
            const qreal y = static_cast<qreal>(iy * effStepInt);
            painter->setPen(isMajorIndex(iy) ? majorPen : minorPen);
            painter->drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));
        }
    }

    QPen axisPen(axisColor);
    axisPen.setCosmetic(true);
    axisPen.setWidthF(1.0);
    painter->setPen(axisPen);
    const qreal crossHalf = static_cast<qreal>(stepInt) * 1.5;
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

} // namespace qucsse::schematic
