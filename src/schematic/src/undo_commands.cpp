#include "undo_commands.h"

#include "qucsse/schematic/schematic_canvas.h"

namespace qucsse::schematic {

AddComponentCommand::AddComponentCommand(SchematicCanvas *canvas, core::ComponentInstance comp)
    : QUndoCommand(QObject::tr("Place %1").arg(comp.designator)), m_canvas(canvas),
      m_comp(std::move(comp)) {}

void AddComponentCommand::undo() {
    m_canvas->mutableDocument().removeComponent(m_comp.id);
    m_canvas->notifyDocumentMutated();
}

void AddComponentCommand::redo() {
    m_canvas->mutableDocument().addComponent(m_comp);
    m_canvas->notifyDocumentMutated({m_comp.id});
}

AddWiresCommand::AddWiresCommand(SchematicCanvas *canvas, QList<core::WireSegment> wires)
    : QUndoCommand(QObject::tr("Draw Wire")), m_canvas(canvas), m_wires(std::move(wires)) {}

void AddWiresCommand::undo() {
    for (const auto &w : m_wires) {
        m_canvas->mutableDocument().removeWire(w.id);
    }
    m_canvas->notifyDocumentMutated();
}

void AddWiresCommand::redo() {
    for (const auto &w : m_wires) {
        m_canvas->mutableDocument().addWire(w);
    }
    m_canvas->notifyDocumentMutated();
}

AddNetLabelCommand::AddNetLabelCommand(SchematicCanvas *canvas, core::NetLabel label)
    : QUndoCommand(QObject::tr("Add Net Label '%1'").arg(label.name)), m_canvas(canvas),
      m_label(std::move(label)) {}

void AddNetLabelCommand::undo() {
    m_canvas->mutableDocument().removeLabel(m_label.id);
    m_canvas->notifyDocumentMutated();
}

void AddNetLabelCommand::redo() {
    m_canvas->mutableDocument().addLabel(m_label);
    m_canvas->notifyDocumentMutated({m_label.id});
}

AddEmbeddedPlotCommand::AddEmbeddedPlotCommand(SchematicCanvas *canvas,
                                               core::EmbeddedPlotInstance plot)
    : QUndoCommand(QObject::tr("Embed Plot on Schematic")), m_canvas(canvas),
      m_plot(std::move(plot)) {}

void AddEmbeddedPlotCommand::undo() {
    m_canvas->mutableDocument().removeEmbeddedPlot(m_plot.id);
    m_canvas->notifyDocumentMutated();
}

void AddEmbeddedPlotCommand::redo() {
    m_canvas->mutableDocument().addEmbeddedPlot(m_plot);
    m_canvas->notifyDocumentMutated({m_plot.id});
}

DeleteItemsCommand::DeleteItemsCommand(SchematicCanvas *canvas,
                                       QList<core::ComponentInstance> components,
                                       QList<core::WireSegment> wires,
                                       QList<core::NetLabel> labels,
                                       QList<core::EmbeddedPlotInstance> embeddedPlots)
    : QUndoCommand(QObject::tr("Delete Selection")), m_canvas(canvas),
      m_components(std::move(components)), m_wires(std::move(wires)), m_labels(std::move(labels)),
      m_embeddedPlots(std::move(embeddedPlots)) {}

void DeleteItemsCommand::undo() {
    for (const auto &c : m_components) {
        m_canvas->mutableDocument().addComponent(c);
    }
    for (const auto &w : m_wires) {
        m_canvas->mutableDocument().addWire(w);
    }
    for (const auto &l : m_labels) {
        m_canvas->mutableDocument().addLabel(l);
    }
    for (const auto &ep : m_embeddedPlots) {
        m_canvas->mutableDocument().addEmbeddedPlot(ep);
    }
    m_canvas->notifyDocumentMutated();
}

void DeleteItemsCommand::redo() {
    for (const auto &c : m_components) {
        m_canvas->mutableDocument().removeComponent(c.id);
    }
    for (const auto &w : m_wires) {
        m_canvas->mutableDocument().removeWire(w.id);
    }
    for (const auto &l : m_labels) {
        m_canvas->mutableDocument().removeLabel(l.id);
    }
    for (const auto &ep : m_embeddedPlots) {
        m_canvas->mutableDocument().removeEmbeddedPlot(ep.id);
    }
    m_canvas->notifyDocumentMutated();
}

MoveItemsCommand::MoveItemsCommand(SchematicCanvas *canvas, QList<Entry> entries)
    : QUndoCommand(QObject::tr("Move Items")), m_canvas(canvas), m_entries(std::move(entries)) {}

void MoveItemsCommand::undo() {
    QSet<QString> ids;
    for (const auto &e : m_entries) {
        ids.insert(e.id);
        switch (e.kind) {
        case TargetKind::Component:
            if (auto *comp = m_canvas->mutableDocument().findComponent(e.id)) {
                comp->position = e.oldPos;
            }
            break;
        case TargetKind::Label:
            if (auto *lbl = m_canvas->mutableDocument().findLabel(e.id)) {
                lbl->position = e.oldPos;
            }
            break;
        case TargetKind::Wire:
            if (auto *wire = m_canvas->mutableDocument().findWire(e.id)) {
                const QPointF delta = e.oldPos - e.newPos;
                wire->start += delta;
                wire->end += delta;
            }
            break;
        case TargetKind::ComponentText:
            if (auto *comp = m_canvas->mutableDocument().findComponent(e.id)) {
                comp->textOffset = e.oldPos;
            }
            break;
        case TargetKind::LabelTag:
            if (auto *lbl = m_canvas->mutableDocument().findLabel(e.id)) {
                lbl->textOffset = e.oldPos;
            }
            break;
        case TargetKind::EmbeddedPlot:
            if (auto *ep = m_canvas->mutableDocument().findEmbeddedPlot(e.id)) {
                ep->position = e.oldPos;
            }
            break;
        }
    }
    m_canvas->notifyDocumentMutated(ids);
}

void MoveItemsCommand::redo() {
    QSet<QString> ids;
    for (const auto &e : m_entries) {
        ids.insert(e.id);
        switch (e.kind) {
        case TargetKind::Component:
            if (auto *comp = m_canvas->mutableDocument().findComponent(e.id)) {
                comp->position = e.newPos;
            }
            break;
        case TargetKind::Label:
            if (auto *lbl = m_canvas->mutableDocument().findLabel(e.id)) {
                lbl->position = e.newPos;
            }
            break;
        case TargetKind::Wire:
            if (auto *wire = m_canvas->mutableDocument().findWire(e.id)) {
                const QPointF delta = e.newPos - e.oldPos;
                wire->start += delta;
                wire->end += delta;
            }
            break;
        case TargetKind::ComponentText:
            if (auto *comp = m_canvas->mutableDocument().findComponent(e.id)) {
                comp->textOffset = e.newPos;
            }
            break;
        case TargetKind::LabelTag:
            if (auto *lbl = m_canvas->mutableDocument().findLabel(e.id)) {
                lbl->textOffset = e.newPos;
            }
            break;
        case TargetKind::EmbeddedPlot:
            if (auto *ep = m_canvas->mutableDocument().findEmbeddedPlot(e.id)) {
                ep->position = e.newPos;
            }
            break;
        }
    }
    m_canvas->notifyDocumentMutated(ids);
}

MoveComponentTextCommand::MoveComponentTextCommand(SchematicCanvas *canvas,
                                                   QString compId,
                                                   QPointF oldOffset,
                                                   QPointF newOffset)
    : QUndoCommand(QObject::tr("Move Component Label")), m_canvas(canvas),
      m_compId(std::move(compId)), m_oldOffset(oldOffset), m_newOffset(newOffset) {}

void MoveComponentTextCommand::undo() {
    if (auto *comp = m_canvas->mutableDocument().findComponent(m_compId)) {
        comp->textOffset = m_oldOffset;
    }
    m_canvas->notifyDocumentMutated();
}

void MoveComponentTextCommand::redo() {
    if (auto *comp = m_canvas->mutableDocument().findComponent(m_compId)) {
        comp->textOffset = m_newOffset;
    }
    m_canvas->notifyDocumentMutated();
}

MoveLabelTextCommand::MoveLabelTextCommand(SchematicCanvas *canvas,
                                           QString labelId,
                                           QPointF oldOffset,
                                           QPointF newOffset)
    : QUndoCommand(QObject::tr("Move Node Label")), m_canvas(canvas),
      m_labelId(std::move(labelId)), m_oldOffset(oldOffset), m_newOffset(newOffset) {}

void MoveLabelTextCommand::undo() {
    if (auto *lbl = m_canvas->mutableDocument().findLabel(m_labelId)) {
        lbl->textOffset = m_oldOffset;
    }
    m_canvas->notifyDocumentMutated();
}

void MoveLabelTextCommand::redo() {
    if (auto *lbl = m_canvas->mutableDocument().findLabel(m_labelId)) {
        lbl->textOffset = m_newOffset;
    }
    m_canvas->notifyDocumentMutated();
}

TransformComponentsCommand::TransformComponentsCommand(SchematicCanvas *canvas,
                                                       QList<Entry> entries,
                                                       const QString &text)
    : QUndoCommand(text), m_canvas(canvas), m_entries(std::move(entries)) {}

void TransformComponentsCommand::undo() {
    QSet<QString> ids;
    for (const auto &e : m_entries) {
        ids.insert(e.id);
        if (auto *comp = m_canvas->mutableDocument().findComponent(e.id)) {
            comp->rotationDeg = e.oldRot;
            comp->mirrorX = e.oldMirror;
        }
    }
    m_canvas->notifyDocumentMutated(ids);
}

void TransformComponentsCommand::redo() {
    QSet<QString> ids;
    for (const auto &e : m_entries) {
        ids.insert(e.id);
        if (auto *comp = m_canvas->mutableDocument().findComponent(e.id)) {
            comp->rotationDeg = e.newRot;
            comp->mirrorX = e.newMirror;
        }
    }
    m_canvas->notifyDocumentMutated(ids);
}

EditComponentPropertiesCommand::EditComponentPropertiesCommand(SchematicCanvas *canvas,
                                                               QString compId,
                                                               core::ComponentInstance oldState,
                                                               core::ComponentInstance newState)
    : QUndoCommand(QObject::tr("Edit %1").arg(newState.designator)), m_canvas(canvas),
      m_compId(std::move(compId)), m_oldState(std::move(oldState)),
      m_newState(std::move(newState)) {}

void EditComponentPropertiesCommand::undo() {
    if (auto *comp = m_canvas->mutableDocument().findComponent(m_compId)) {
        *comp = m_oldState;
    }
    m_canvas->notifyDocumentMutated({m_compId});
}

void EditComponentPropertiesCommand::redo() {
    if (auto *comp = m_canvas->mutableDocument().findComponent(m_compId)) {
        *comp = m_newState;
    }
    m_canvas->notifyDocumentMutated({m_compId});
}

EditLabelCommand::EditLabelCommand(SchematicCanvas *canvas,
                                   QString labelId,
                                   QString oldName,
                                   QString newName)
    : QUndoCommand(QObject::tr("Rename Net Label")), m_canvas(canvas),
      m_labelId(std::move(labelId)), m_oldName(std::move(oldName)), m_newName(std::move(newName)) {}

void EditLabelCommand::undo() {
    if (auto *lbl = m_canvas->mutableDocument().findLabel(m_labelId)) {
        lbl->name = m_oldName;
    }
    m_canvas->notifyDocumentMutated({m_labelId});
}

void EditLabelCommand::redo() {
    if (auto *lbl = m_canvas->mutableDocument().findLabel(m_labelId)) {
        lbl->name = m_newName;
    }
    m_canvas->notifyDocumentMutated({m_labelId});
}

EditDocumentMetadataCommand::EditDocumentMetadataCommand(SchematicCanvas *canvas,
                                                         QString oldTitle,
                                                         QStringList oldDirectives,
                                                         QString newTitle,
                                                         QStringList newDirectives)
    : QUndoCommand(QObject::tr("Edit Circuit Directives")), m_canvas(canvas),
      m_oldTitle(std::move(oldTitle)), m_oldDirectives(std::move(oldDirectives)),
      m_newTitle(std::move(newTitle)), m_newDirectives(std::move(newDirectives)) {}

void EditDocumentMetadataCommand::undo() {
    m_canvas->mutableDocument().setTitle(m_oldTitle);
    m_canvas->mutableDocument().setSpiceDirectives(m_oldDirectives);
    m_canvas->notifyDocumentMutated();
}

void EditDocumentMetadataCommand::redo() {
    m_canvas->mutableDocument().setTitle(m_newTitle);
    m_canvas->mutableDocument().setSpiceDirectives(m_newDirectives);
    m_canvas->notifyDocumentMutated();
}

} // namespace qucsse::schematic
