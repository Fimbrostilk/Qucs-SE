#pragma once

#include "qucsse/core/schematic_document.h"
#include "qucsse/core/symbol_definition.h"
#include "qucsse/plotting/calculation_engine.h"
#include "qucsse/plotting/plot_model.h"
#include "qucsse/schematic/code_syntax_highlighter.h"
#include "qucsse/schematic/schematic_appearance.h"
#include "qucsse/simulation/simulation_dataset.h"

#include <QGraphicsItem>
#include <QPalette>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QStringList>

#include <memory>

#ifdef QUCSSE_HAVE_QT_SVG
class QSvgRenderer;
#endif

namespace qucsse::schematic {

enum class ItemKind {
    Component = QGraphicsItem::UserType + 1,
    Wire = QGraphicsItem::UserType + 2,
    NetLabel = QGraphicsItem::UserType + 3,
    Junction = QGraphicsItem::UserType + 4,
    ComponentText = QGraphicsItem::UserType + 5,
    NetLabelTag = QGraphicsItem::UserType + 6,
    EmbeddedPlot = QGraphicsItem::UserType + 7,
    CodeBlock = QGraphicsItem::UserType + 8,
    ResultTable = QGraphicsItem::UserType + 9,
    SymbolicCard = QGraphicsItem::UserType + 10,
};

class ComponentTextGraphicsItem;
class NetLabelTagGraphicsItem;

class ComponentGraphicsItem final : public QGraphicsItem {
public:
    ComponentGraphicsItem(core::ComponentInstance instance,
                          const core::SymbolDefinition *symbol,
                          int gridStep,
                          bool ghost = false);

    int type() const override { return static_cast<int>(ItemKind::Component); }
    QRectF boundingRect() const override;
    QPainterPath shape() const override;
    void paint(QPainter *painter,
               const QStyleOptionGraphicsItem *option,
               QWidget *widget) override;

    const QString &componentId() const { return m_instance.id; }
    const core::ComponentInstance &instance() const { return m_instance; }
    const QPointF &dragStartPos() const { return m_dragStartPos; }
    void rememberDragStart() { m_dragStartPos = pos(); }

    void setCompanionTextItem(ComponentTextGraphicsItem *textItem) { m_textItem = textItem; }

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant &value) override;

private:
    QRectF computeTightLocalBox() const;
    QString resolvedWaveformBadge() const;
    void paintWaveformBadge(QPainter *painter, const QString &badge, const QPalette &pal,
                            const SchematicAppearance &app, bool selected) const;

    core::ComponentInstance m_instance;
    const core::SymbolDefinition *m_symbol = nullptr;
    int m_gridStep = 20;
    bool m_ghost = false;
    QPointF m_dragStartPos;
    QRectF m_tightBox;
    ComponentTextGraphicsItem *m_textItem = nullptr;
};

class ComponentTextGraphicsItem final : public QGraphicsItem {
public:
    ComponentTextGraphicsItem(const core::ComponentInstance &instance,
                              const core::SymbolDefinition *symbol,
                              int snapStep = 5,
                              int groupGridStep = 20,
                              bool ghost = false);

    int type() const override { return static_cast<int>(ItemKind::ComponentText); }
    QRectF boundingRect() const override;
    void paint(QPainter *painter,
               const QStyleOptionGraphicsItem *option,
               QWidget *widget) override;

    bool hasVisibleContent() const { return m_hasVisibleContent; }
    const QString &componentId() const { return m_componentId; }
    const QPointF &baseAnchorScenePos() const { return m_baseAnchorScenePos; }
    const QPointF &dragStartPos() const { return m_dragStartPos; }
    void rememberDragStart() { m_dragStartPos = pos(); }
    QPointF currentTextOffset() const { return pos() - m_baseAnchorScenePos; }

    void syncWithComponentMove(const QPointF &componentDelta);

    static QPointF computeDefaultLocalAnchor(const core::ComponentInstance &instance,
                                             const core::SymbolDefinition *symbol);

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant &value) override;

private:
    QString m_componentId;
    QString m_designator;
    QString m_value;
    QStringList m_annotationLines;
    bool m_hasVisibleContent = false;
    QPointF m_baseAnchorScenePos;
    QPointF m_dragStartPos;
    QRectF m_textBounds;
    int m_snapStep = 5;
    int m_groupGridStep = 20;
    bool m_ghost = false;
    bool m_syncingFromComponent = false;
};

class WireGraphicsItem final : public QGraphicsItem {
public:
    WireGraphicsItem(core::WireSegment segment, int gridStep);

    int type() const override { return static_cast<int>(ItemKind::Wire); }
    QRectF boundingRect() const override;
    QPainterPath shape() const override;
    void paint(QPainter *painter,
               const QStyleOptionGraphicsItem *option,
               QWidget *widget) override;

    const QString &wireId() const { return m_segment.id; }
    const core::WireSegment &segment() const { return m_segment; }
    const QPointF &dragStartPos() const { return m_dragStartPos; }
    void rememberDragStart() { m_dragStartPos = pos(); }

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant &value) override;

private:
    core::WireSegment m_segment;
    int m_gridStep = 20;
    QPointF m_dragStartPos;
};

class NetLabelGraphicsItem final : public QGraphicsItem {
public:
    NetLabelGraphicsItem(core::NetLabel label, int gridStep, bool ghost = false);

    int type() const override { return static_cast<int>(ItemKind::NetLabel); }
    QRectF boundingRect() const override;
    QPainterPath shape() const override;
    void paint(QPainter *painter,
               const QStyleOptionGraphicsItem *option,
               QWidget *widget) override;

    const QString &labelId() const { return m_label.id; }
    const core::NetLabel &label() const { return m_label; }
    const QPointF &dragStartPos() const { return m_dragStartPos; }
    void rememberDragStart() { m_dragStartPos = pos(); }

    void setCompanionTagItem(NetLabelTagGraphicsItem *tagItem);
    void onTagMoved(const QPointF &tagScenePos);

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant &value) override;

private:
    core::NetLabel m_label;
    int m_gridStep = 20;
    bool m_ghost = false;
    QPointF m_dragStartPos;
    QPointF m_tagLocalOffset;
    NetLabelTagGraphicsItem *m_tagItem = nullptr;
};

class NetLabelTagGraphicsItem final : public QGraphicsItem {
public:
    NetLabelTagGraphicsItem(const core::NetLabel &label,
                            NetLabelGraphicsItem *anchorItem,
                            int snapStep = 5,
                            int groupGridStep = 20,
                            bool ghost = false);

    int type() const override { return static_cast<int>(ItemKind::NetLabelTag); }
    QRectF boundingRect() const override;
    void paint(QPainter *painter,
               const QStyleOptionGraphicsItem *option,
               QWidget *widget) override;

    const QString &labelId() const { return m_labelId; }
    const QPointF &anchorScenePos() const { return m_anchorScenePos; }
    const QPointF &dragStartPos() const { return m_dragStartPos; }
    void rememberDragStart() { m_dragStartPos = pos(); }
    QPointF currentTextOffset() const { return pos() - m_anchorScenePos; }

    void syncWithAnchorMove(const QPointF &anchorDelta);

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant &value) override;

private:
    QString m_labelId;
    QString m_name;
    NetLabelGraphicsItem *m_anchorItem = nullptr;
    QPointF m_anchorScenePos;
    QPointF m_dragStartPos;
    QRectF m_tagRect;
    int m_snapStep = 5;
    int m_groupGridStep = 20;
    bool m_ghost = false;
    bool m_syncingFromAnchor = false;
};

class JunctionGraphicsItem final : public QGraphicsItem {
public:
    explicit JunctionGraphicsItem(const QPointF &scenePos);

    int type() const override { return static_cast<int>(ItemKind::Junction); }
    QRectF boundingRect() const override;
    void paint(QPainter *painter,
               const QStyleOptionGraphicsItem *option,
               QWidget *widget) override;
};

class EmbeddedPlotGraphicsItem final : public QGraphicsItem {
public:
    EmbeddedPlotGraphicsItem(core::EmbeddedPlotInstance instance,
                             const simulation::SimulationDataset *dataset,
                             int gridStep);

    int type() const override { return static_cast<int>(ItemKind::EmbeddedPlot); }
    QRectF boundingRect() const override;
    void paint(QPainter *painter,
               const QStyleOptionGraphicsItem *option,
               QWidget *widget) override;

    const QString &plotId() const { return m_instance.id; }
    const core::EmbeddedPlotInstance &instance() const { return m_instance; }
    const QPointF &dragStartPos() const { return m_dragStartPos; }
    void rememberDragStart() { m_dragStartPos = pos(); }

    void refreshDataset(const simulation::SimulationDataset *dataset);

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant &value) override;

private:
    core::EmbeddedPlotInstance m_instance;
    plotting::PlotFigureConfig m_figureConfig;
    plotting::EvaluatedFigure m_evaluated;
    int m_gridStep = 20;
    QPointF m_dragStartPos;
};

class CodeBlockGraphicsItem final : public QGraphicsItem {
public:
    CodeBlockGraphicsItem(core::CodeBlockInstance instance,
                          const ICodeSyntaxProvider *syntaxProvider,
                          int gridStep,
                          bool ghost = false);

    int type() const override { return static_cast<int>(ItemKind::CodeBlock); }
    QRectF boundingRect() const override;
    void paint(QPainter *painter,
               const QStyleOptionGraphicsItem *option,
               QWidget *widget) override;

    const QString &codeBlockId() const { return m_instance.id; }
    const core::CodeBlockInstance &instance() const { return m_instance; }
    const QPointF &dragStartPos() const { return m_dragStartPos; }
    void rememberDragStart() { m_dragStartPos = pos(); }

    void setSyntaxProvider(const ICodeSyntaxProvider *provider);
    void refreshLayout();

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant &value) override;

private:
    core::CodeBlockInstance m_instance;
    const ICodeSyntaxProvider *m_syntaxProvider = nullptr;
    int m_gridStep = 20;
    bool m_ghost = false;
    QPointF m_dragStartPos;
    QRectF m_cardRect;
};

class ResultTableGraphicsItem final : public QGraphicsItem {
public:
    ResultTableGraphicsItem(core::ResultTableInstance instance,
                            const simulation::SimulationDataset *dataset,
                            const plotting::CalculationContext *context,
                            int gridStep,
                            bool ghost = false);

    int type() const override { return static_cast<int>(ItemKind::ResultTable); }
    QRectF boundingRect() const override;
    void paint(QPainter *painter,
               const QStyleOptionGraphicsItem *option,
               QWidget *widget) override;

    const QString &tableId() const { return m_instance.id; }
    const core::ResultTableInstance &instance() const { return m_instance; }
    const QPointF &dragStartPos() const { return m_dragStartPos; }
    void rememberDragStart() { m_dragStartPos = pos(); }

    void refreshResults(const simulation::SimulationDataset *dataset,
                        const plotting::CalculationContext *context);

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant &value) override;

private:
    void computeLayout();

    core::ResultTableInstance m_instance;
    plotting::EvaluatedResultTable m_evaluated;
    int m_gridStep = 20;
    bool m_ghost = false;
    QPointF m_dragStartPos;
    QRectF m_cardRect;
    QList<qreal> m_colWidths;
};

class SymbolicCardGraphicsItem final : public QGraphicsItem {
public:
    SymbolicCardGraphicsItem(core::SymbolicCardInstance instance,
                             int gridStep,
                             bool ghost = false);
    ~SymbolicCardGraphicsItem() override;

    int type() const override { return static_cast<int>(ItemKind::SymbolicCard); }
    QRectF boundingRect() const override;
    void paint(QPainter *painter,
               const QStyleOptionGraphicsItem *option,
               QWidget *widget) override;

    const QString &cardId() const { return m_instance.id; }
    const core::SymbolicCardInstance &instance() const { return m_instance; }
    const QPointF &dragStartPos() const { return m_dragStartPos; }
    void rememberDragStart() { m_dragStartPos = pos(); }

    void setCachedSvg(const QString &svg);
    void updateLiveContent(const QString &summaryText,
                           const QString &latex,
                           const QString &svg,
                           const QString &runtimeStatus = QString());

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant &value) override;

private:
    void computeLayout();
    QString defaultDisplayTitle() const;
    QString metaTagText() const;
    QStringList fallbackBodyLines() const;
    bool useFramelessSvg() const;

    core::SymbolicCardInstance m_instance;
    int m_gridStep = 20;
    bool m_ghost = false;
    QPointF m_dragStartPos;
    QRectF m_cardRect;
    QSizeF m_svgTargetSize;
    bool m_hasValidSvg = false;
    mutable QColor m_renderedFgColor;
#ifdef QUCSSE_HAVE_QT_SVG
    std::unique_ptr<QSvgRenderer> m_svgRenderer;
#endif
};

} // namespace qucsse::schematic
