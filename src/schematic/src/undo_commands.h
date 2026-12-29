#pragma once

#include "qucsse/core/schematic_document.h"

#include <QPointF>
#include <QUndoCommand>

namespace qucsse::schematic {

class SchematicCanvas;

enum class UndoCommandId : int {
    EditComponentProperties = 1001,
    EditCodeBlock = 1002,
    EditLabel = 1003,
    EditDocumentMetadata = 1004,
    EditResultTable = 1005,
    EditSymbolicCard = 1006,
};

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

class AddCodeBlockCommand final : public QUndoCommand {
public:
    AddCodeBlockCommand(SchematicCanvas *canvas, core::CodeBlockInstance block);
    void undo() override;
    void redo() override;

private:
    SchematicCanvas *m_canvas = nullptr;
    core::CodeBlockInstance m_block;
};

class AddResultTableCommand final : public QUndoCommand {
public:
    AddResultTableCommand(SchematicCanvas *canvas, core::ResultTableInstance table);
    void undo() override;
    void redo() override;

private:
    SchematicCanvas *m_canvas = nullptr;
    core::ResultTableInstance m_table;
};

class AddSymbolicCardCommand final : public QUndoCommand {
public:
    AddSymbolicCardCommand(SchematicCanvas *canvas, core::SymbolicCardInstance card);
    void undo() override;
    void redo() override;

private:
    SchematicCanvas *m_canvas = nullptr;
    core::SymbolicCardInstance m_card;
};

class EditSymbolicCardCommand final : public QUndoCommand {
public:
    EditSymbolicCardCommand(SchematicCanvas *canvas,
                            QString cardId,
                            core::SymbolicCardInstance oldState,
                            core::SymbolicCardInstance newState,
                            bool mergeable = false);
    void undo() override;
    void redo() override;
    int id() const override;
    bool mergeWith(const QUndoCommand *other) override;

private:
    SchematicCanvas *m_canvas = nullptr;
    QString m_cardId;
    core::SymbolicCardInstance m_oldState;
    core::SymbolicCardInstance m_newState;
    bool m_mergeable = false;
};

class DeleteItemsCommand final : public QUndoCommand {
public:
    DeleteItemsCommand(SchematicCanvas *canvas,
                       QList<core::ComponentInstance> components,
                       QList<core::WireSegment> wires,
                       QList<core::NetLabel> labels,
                       QList<core::EmbeddedPlotInstance> embeddedPlots = {},
                       QList<core::CodeBlockInstance> codeBlocks = {},
                       QList<core::ResultTableInstance> resultTables = {},
                       QList<core::SymbolicCardInstance> symbolicCards = {});
    void undo() override;
    void redo() override;

private:
    SchematicCanvas *m_canvas = nullptr;
    QList<core::ComponentInstance> m_components;
    QList<core::WireSegment> m_wires;
    QList<core::NetLabel> m_labels;
    QList<core::EmbeddedPlotInstance> m_embeddedPlots;
    QList<core::CodeBlockInstance> m_codeBlocks;
    QList<core::ResultTableInstance> m_resultTables;
    QList<core::SymbolicCardInstance> m_symbolicCards;
};

class MoveItemsCommand final : public QUndoCommand {
public:
    enum class TargetKind {
        Component,
        Label,
        Wire,
        LabelTag,
        EmbeddedPlot,
        CodeBlock,
        ResultTable,
        SymbolicCard
    };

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
    void apply(bool isRedo);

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
                                   core::ComponentInstance newState,
                                   bool mergeable = false);
    void undo() override;
    void redo() override;
    int id() const override;
    bool mergeWith(const QUndoCommand *other) override;

private:
    SchematicCanvas *m_canvas = nullptr;
    QString m_compId;
    core::ComponentInstance m_oldState;
    core::ComponentInstance m_newState;
    bool m_mergeable = false;
};

class EditCodeBlockCommand final : public QUndoCommand {
public:
    EditCodeBlockCommand(SchematicCanvas *canvas,
                         QString blockId,
                         core::CodeBlockInstance oldState,
                         core::CodeBlockInstance newState,
                         bool mergeable = false);
    void undo() override;
    void redo() override;
    int id() const override;
    bool mergeWith(const QUndoCommand *other) override;

private:
    SchematicCanvas *m_canvas = nullptr;
    QString m_blockId;
    core::CodeBlockInstance m_oldState;
    core::CodeBlockInstance m_newState;
    bool m_mergeable = false;
};

class EditResultTableCommand final : public QUndoCommand {
public:
    EditResultTableCommand(SchematicCanvas *canvas,
                           QString tableId,
                           core::ResultTableInstance oldState,
                           core::ResultTableInstance newState,
                           bool mergeable = false);
    void undo() override;
    void redo() override;
    int id() const override;
    bool mergeWith(const QUndoCommand *other) override;

private:
    SchematicCanvas *m_canvas = nullptr;
    QString m_tableId;
    core::ResultTableInstance m_oldState;
    core::ResultTableInstance m_newState;
    bool m_mergeable = false;
};

class EditLabelCommand final : public QUndoCommand {
public:
    EditLabelCommand(SchematicCanvas *canvas,
                     QString labelId,
                     QString oldName,
                     QString newName,
                     bool mergeable = false);
    void undo() override;
    void redo() override;
    int id() const override;
    bool mergeWith(const QUndoCommand *other) override;

private:
    SchematicCanvas *m_canvas = nullptr;
    QString m_labelId;
    QString m_oldName;
    QString m_newName;
    bool m_mergeable = false;
};

class EditDocumentMetadataCommand final : public QUndoCommand {
public:
    EditDocumentMetadataCommand(SchematicCanvas *canvas,
                                QString oldTitle,
                                QStringList oldDirectives,
                                QString newTitle,
                                QStringList newDirectives,
                                bool mergeable = false);
    void undo() override;
    void redo() override;
    int id() const override;
    bool mergeWith(const QUndoCommand *other) override;

private:
    SchematicCanvas *m_canvas = nullptr;
    QString m_oldTitle;
    QStringList m_oldDirectives;
    QString m_newTitle;
    QStringList m_newDirectives;
    bool m_mergeable = false;
};

} // namespace qucsse::schematic
