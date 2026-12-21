#pragma once

#include "qucsse/core/schematic_document.h"
#include "qucsse/core/symbol_definition.h"

#include <QGraphicsItem>
#include <QPalette>
#include <QPointF>
#include <QString>

namespace qucsse::schematic {

enum class ItemKind {
    Component = QGraphicsItem::UserType + 1,
    Wire = QGraphicsItem::UserType + 2,
    NetLabel = QGraphicsItem::UserType + 3,
    Junction = QGraphicsItem::UserType + 4,
};

class ComponentGraphicsItem final : public QGraphicsItem {
public:
    ComponentGraphicsItem(core::ComponentInstance instance,
                          const core::SymbolDefinition *symbol,
                          int gridStep,
                          bool ghost = false);

    int type() const override { return static_cast<int>(ItemKind::Component); }
    QRectF boundingRect() const override;
    void paint(QPainter *painter,
               const QStyleOptionGraphicsItem *option,
               QWidget *widget) override;

    const QString &componentId() const { return m_instance.id; }
    const core::ComponentInstance &instance() const { return m_instance; }
    const QPointF &dragStartPos() const { return m_dragStartPos; }
    void rememberDragStart() { m_dragStartPos = pos(); }

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant &value) override;

private:
    core::ComponentInstance m_instance;
    const core::SymbolDefinition *m_symbol = nullptr;
    int m_gridStep = 20;
    bool m_ghost = false;
    QPointF m_dragStartPos;
};

class WireGraphicsItem final : public QGraphicsItem {
public:
    explicit WireGraphicsItem(core::WireSegment segment);

    int type() const override { return static_cast<int>(ItemKind::Wire); }
    QRectF boundingRect() const override;
    QPainterPath shape() const override;
    void paint(QPainter *painter,
               const QStyleOptionGraphicsItem *option,
               QWidget *widget) override;

    const QString &wireId() const { return m_segment.id; }
    const core::WireSegment &segment() const { return m_segment; }

private:
    core::WireSegment m_segment;
};

class NetLabelGraphicsItem final : public QGraphicsItem {
public:
    NetLabelGraphicsItem(core::NetLabel label, int gridStep);

    int type() const override { return static_cast<int>(ItemKind::NetLabel); }
    QRectF boundingRect() const override;
    void paint(QPainter *painter,
               const QStyleOptionGraphicsItem *option,
               QWidget *widget) override;

    const QString &labelId() const { return m_label.id; }
    const core::NetLabel &label() const { return m_label; }
    const QPointF &dragStartPos() const { return m_dragStartPos; }
    void rememberDragStart() { m_dragStartPos = pos(); }

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant &value) override;

private:
    core::NetLabel m_label;
    int m_gridStep = 20;
    QPointF m_dragStartPos;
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

} // namespace qucsse::schematic
