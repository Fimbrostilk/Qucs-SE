#pragma once

#include "qucsse/core/schematic_document.h"

#include <QMap>
#include <QPointF>
#include <QUndoCommand>

namespace qucsse::schematic {

class SchematicCanvas;

class AddComponentCommand final : public QUndoCommand {
public:
    AddComponentCommand(SchematicCanvas *canvas, core::ComponentInstance comp);
    void undo() override;
    void redo() override;

private:
    SchematicCanvas *m_canvas = nullptr;
    core::ComponentInstance m_comp;
};

class AddWiresCommand final : public QUndoCommand {
public:
    AddWiresCommand(SchematicCanvas *canvas, QList<core::WireSegment> wires);
    void undo() override;
    void redo() override;

private:
    SchematicCanvas *m_canvas = nullptr;
    QList<core::WireSegment> m_wires;
};

class AddNetLabelCommand final : public QUndoCommand {
public:
    AddNetLabelCommand(SchematicCanvas *canvas, core::NetLabel label);
    void undo() override;
    void redo() override;

private:
    SchematicCanvas *m_canvas = nullptr;
    core::NetLabel m_label;
};

class AddEmbeddedPlotCommand final : public QUndoCommand {
public:
    AddEmbeddedPlotCommand(SchematicCanvas *canvas, core::EmbeddedPlotInstance plot);
    void undo() override;
    void redo() override;

private:
    SchematicCanvas *m_canvas = nullptr;
    core::EmbeddedPlotInstance m_plot;
};

class DeleteItemsCommand final : public QUndoCommand {
public:
    DeleteItemsCommand(SchematicCanvas *canvas,
                       QList<core::ComponentInstance> components,
                       QList<core::WireSegment> wires,
                       QList<core::NetLabel> labels,
                       QList<core::EmbeddedPlotInstance> embeddedPlots = {});
    void undo() override;
    void redo() override;

private:
    SchematicCanvas *m_canvas = nullptr;
    QList<core::ComponentInstance> m_components;
    QList<core::WireSegment> m_wires;
    QList<core::NetLabel> m_labels;
    QList<core::EmbeddedPlotInstance> m_embeddedPlots;
};

class MoveItemsCommand final : public QUndoCommand {
public:
    enum class TargetKind { Component, Label, Wire, ComponentText, LabelTag, EmbeddedPlot };

    struct Entry {
        QString id;
        TargetKind kind = TargetKind::Component;
        QPointF oldPos;
        QPointF newPos;
    };

    MoveItemsCommand(SchematicCanvas *canvas, QList<Entry> entries);
    void undo() override;
    void redo() override;

private:
    SchematicCanvas *m_canvas = nullptr;
    QList<Entry> m_entries;
};

class MoveComponentTextCommand final : public QUndoCommand {
public:
    MoveComponentTextCommand(SchematicCanvas *canvas,
                             QString compId,
                             QPointF oldOffset,
                             QPointF newOffset);
    void undo() override;
    void redo() override;

private:
    SchematicCanvas *m_canvas = nullptr;
    QString m_compId;
    QPointF m_oldOffset;
    QPointF m_newOffset;
};

class MoveLabelTextCommand final : public QUndoCommand {
public:
    MoveLabelTextCommand(SchematicCanvas *canvas,
                         QString labelId,
                         QPointF oldOffset,
                         QPointF newOffset);
    void undo() override;
    void redo() override;

private:
    SchematicCanvas *m_canvas = nullptr;
    QString m_labelId;
    QPointF m_oldOffset;
    QPointF m_newOffset;
};

class TransformComponentsCommand final : public QUndoCommand {
public:
    struct Entry {
        QString id;
        int oldRot = 0;
        bool oldMirror = false;
        int newRot = 0;
        bool newMirror = false;
    };

    TransformComponentsCommand(SchematicCanvas *canvas,
                               QList<Entry> entries,
                               const QString &text);
    void undo() override;
    void redo() override;

private:
    SchematicCanvas *m_canvas = nullptr;
    QList<Entry> m_entries;
};

class EditComponentPropertiesCommand final : public QUndoCommand {
public:
    EditComponentPropertiesCommand(SchematicCanvas *canvas,
                                   QString compId,
                                   core::ComponentInstance oldState,
                                   core::ComponentInstance newState);
    void undo() override;
    void redo() override;

private:
    SchematicCanvas *m_canvas = nullptr;
    QString m_compId;
    core::ComponentInstance m_oldState;
    core::ComponentInstance m_newState;
};

class EditLabelCommand final : public QUndoCommand {
public:
    EditLabelCommand(SchematicCanvas *canvas,
                     QString labelId,
                     QString oldName,
                     QString newName);
    void undo() override;
    void redo() override;

private:
    SchematicCanvas *m_canvas = nullptr;
    QString m_labelId;
    QString m_oldName;
    QString m_newName;
};

class EditDocumentMetadataCommand final : public QUndoCommand {
public:
    EditDocumentMetadataCommand(SchematicCanvas *canvas,
                                QString oldTitle,
                                QStringList oldDirectives,
                                QString newTitle,
                                QStringList newDirectives);
    void undo() override;
    void redo() override;

private:
    SchematicCanvas *m_canvas = nullptr;
    QString m_oldTitle;
    QStringList m_oldDirectives;
    QString m_newTitle;
    QStringList m_newDirectives;
};

} // namespace qucsse::schematic
