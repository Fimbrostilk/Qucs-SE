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

AddCodeBlockCommand::AddCodeBlockCommand(SchematicCanvas *canvas, core::CodeBlockInstance block)
    : QUndoCommand(QObject::tr("Add Code Block '%1'").arg(block.title)), m_canvas(canvas),
      m_block(std::move(block)) {}

void AddCodeBlockCommand::undo() {
    m_canvas->mutableDocument().removeCodeBlock(m_block.id);
    m_canvas->notifyDocumentMutated();
}

void AddCodeBlockCommand::redo() {
    m_canvas->mutableDocument().addCodeBlock(m_block);
    m_canvas->notifyDocumentMutated({m_block.id});
}

AddResultTableCommand::AddResultTableCommand(SchematicCanvas *canvas,
                                             core::ResultTableInstance table)
    : QUndoCommand(QObject::tr("Add Results Table '%1'").arg(table.title)), m_canvas(canvas),
      m_table(std::move(table)) {}

void AddResultTableCommand::undo() {
    m_canvas->mutableDocument().removeResultTable(m_table.id);
    m_canvas->notifyDocumentMutated();
}

void AddResultTableCommand::redo() {
    m_canvas->mutableDocument().addResultTable(m_table);
    m_canvas->notifyDocumentMutated({m_table.id});
}

AddSymbolicCardCommand::AddSymbolicCardCommand(SchematicCanvas *canvas,
                                               core::SymbolicCardInstance card)
    : QUndoCommand(QObject::tr("Embed Symbolic Result '%1'").arg(card.title)), m_canvas(canvas),
      m_card(std::move(card)) {}

void AddSymbolicCardCommand::undo() {
    m_canvas->mutableDocument().removeSymbolicCard(m_card.id);
    m_canvas->notifyDocumentMutated();
}

void AddSymbolicCardCommand::redo() {
    m_canvas->mutableDocument().addSymbolicCard(m_card);
    m_canvas->notifyDocumentMutated({m_card.id});
}

EditSymbolicCardCommand::EditSymbolicCardCommand(SchematicCanvas *canvas,
                                                 QString cardId,
                                                 core::SymbolicCardInstance oldState,
                                                 core::SymbolicCardInstance newState,
                                                 bool mergeable)
    : QUndoCommand(QObject::tr("Update Display Block '%1'").arg(newState.title)),
      m_canvas(canvas), m_cardId(std::move(cardId)), m_oldState(std::move(oldState)),
      m_newState(std::move(newState)), m_mergeable(mergeable) {}

void EditSymbolicCardCommand::undo() {
    if (auto *sc = m_canvas->mutableDocument().findSymbolicCard(m_cardId)) {
        *sc = m_oldState;
    }
    m_canvas->notifyDocumentMutated({m_cardId});
}

void EditSymbolicCardCommand::redo() {
    if (auto *sc = m_canvas->mutableDocument().findSymbolicCard(m_cardId)) {
        *sc = m_newState;
    }
    m_canvas->notifyDocumentMutated({m_cardId});
}

int EditSymbolicCardCommand::id() const {
    return m_mergeable ? 1006 : -1;
}

bool EditSymbolicCardCommand::mergeWith(const QUndoCommand *other) {
    if (!m_mergeable || other->id() != id()) {
        return false;
    }
    const auto *next = static_cast<const EditSymbolicCardCommand *>(other);
    if (!next->m_mergeable || next->m_cardId != m_cardId) {
        return false;
    }
    m_newState = next->m_newState;
    setText(QObject::tr("Update Display Block '%1'").arg(m_newState.title));
    return true;
}

DeleteItemsCommand::DeleteItemsCommand(SchematicCanvas *canvas,
                                       QList<core::ComponentInstance> components,
                                       QList<core::WireSegment> wires,
                                       QList<core::NetLabel> labels,
                                       QList<core::EmbeddedPlotInstance> embeddedPlots,
                                       QList<core::CodeBlockInstance> codeBlocks,
                                       QList<core::ResultTableInstance> resultTables,
                                       QList<core::SymbolicCardInstance> symbolicCards)
    : QUndoCommand(QObject::tr("Delete Selection")), m_canvas(canvas),
      m_components(std::move(components)), m_wires(std::move(wires)), m_labels(std::move(labels)),
      m_embeddedPlots(std::move(embeddedPlots)), m_codeBlocks(std::move(codeBlocks)),
      m_resultTables(std::move(resultTables)), m_symbolicCards(std::move(symbolicCards)) {}

void DeleteItemsCommand::undo() {
    for (const auto &c : m_components) m_canvas->mutableDocument().addComponent(c);
    for (const auto &w : m_wires) m_canvas->mutableDocument().addWire(w);
    for (const auto &l : m_labels) m_canvas->mutableDocument().addLabel(l);
    for (const auto &ep : m_embeddedPlots) m_canvas->mutableDocument().addEmbeddedPlot(ep);
    for (const auto &cb : m_codeBlocks) m_canvas->mutableDocument().addCodeBlock(cb);
    for (const auto &rt : m_resultTables) m_canvas->mutableDocument().addResultTable(rt);
    for (const auto &sc : m_symbolicCards) m_canvas->mutableDocument().addSymbolicCard(sc);
    m_canvas->notifyDocumentMutated();
}

void DeleteItemsCommand::redo() {
    for (const auto &c : m_components) m_canvas->mutableDocument().removeComponent(c.id);
    for (const auto &w : m_wires) m_canvas->mutableDocument().removeWire(w.id);
    for (const auto &l : m_labels) m_canvas->mutableDocument().removeLabel(l.id);
    for (const auto &ep : m_embeddedPlots) m_canvas->mutableDocument().removeEmbeddedPlot(ep.id);
    for (const auto &cb : m_codeBlocks) m_canvas->mutableDocument().removeCodeBlock(cb.id);
    for (const auto &rt : m_resultTables) m_canvas->mutableDocument().removeResultTable(rt.id);
    for (const auto &sc : m_symbolicCards) m_canvas->mutableDocument().removeSymbolicCard(sc.id);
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
        case TargetKind::CodeBlock:
            if (auto *cb = m_canvas->mutableDocument().findCodeBlock(e.id)) {
                cb->position = e.oldPos;
            }
            break;
        case TargetKind::ResultTable:
            if (auto *rt = m_canvas->mutableDocument().findResultTable(e.id)) {
                rt->position = e.oldPos;
            }
            break;
        case TargetKind::SymbolicCard:
            if (auto *sc = m_canvas->mutableDocument().findSymbolicCard(e.id)) {
                sc->position = e.oldPos;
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
        case TargetKind::CodeBlock:
            if (auto *cb = m_canvas->mutableDocument().findCodeBlock(e.id)) {
                cb->position = e.newPos;
            }
            break;
        case TargetKind::ResultTable:
            if (auto *rt = m_canvas->mutableDocument().findResultTable(e.id)) {
                rt->position = e.newPos;
            }
            break;
        case TargetKind::SymbolicCard:
            if (auto *sc = m_canvas->mutableDocument().findSymbolicCard(e.id)) {
                sc->position = e.newPos;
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
                                                               core::ComponentInstance newState,
                                                               bool mergeable)
    : QUndoCommand(QObject::tr("Edit %1").arg(newState.designator)), m_canvas(canvas),
      m_compId(std::move(compId)), m_oldState(std::move(oldState)),
      m_newState(std::move(newState)), m_mergeable(mergeable) {}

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

int EditComponentPropertiesCommand::id() const {
    return m_mergeable ? 1001 : -1;
}

bool EditComponentPropertiesCommand::mergeWith(const QUndoCommand *other) {
    if (!m_mergeable || other->id() != id()) {
        return false;
    }
    const auto *next = static_cast<const EditComponentPropertiesCommand *>(other);
    if (!next->m_mergeable || next->m_compId != m_compId) {
        return false;
    }
    m_newState = next->m_newState;
    setText(QObject::tr("Edit %1").arg(m_newState.designator));
    return true;
}

EditCodeBlockCommand::EditCodeBlockCommand(SchematicCanvas *canvas,
                                           QString blockId,
                                           core::CodeBlockInstance oldState,
                                           core::CodeBlockInstance newState,
                                           bool mergeable)
    : QUndoCommand(QObject::tr("Edit Code Block '%1'").arg(newState.title)), m_canvas(canvas),
      m_blockId(std::move(blockId)), m_oldState(std::move(oldState)),
      m_newState(std::move(newState)), m_mergeable(mergeable) {}

void EditCodeBlockCommand::undo() {
    if (auto *cb = m_canvas->mutableDocument().findCodeBlock(m_blockId)) {
        *cb = m_oldState;
    }
    m_canvas->notifyDocumentMutated({m_blockId});
}

void EditCodeBlockCommand::redo() {
    if (auto *cb = m_canvas->mutableDocument().findCodeBlock(m_blockId)) {
        *cb = m_newState;
    }
    m_canvas->notifyDocumentMutated({m_blockId});
}

int EditCodeBlockCommand::id() const {
    return m_mergeable ? 1002 : -1;
}

bool EditCodeBlockCommand::mergeWith(const QUndoCommand *other) {
    if (!m_mergeable || other->id() != id()) {
        return false;
    }
    const auto *next = static_cast<const EditCodeBlockCommand *>(other);
    if (!next->m_mergeable || next->m_blockId != m_blockId) {
        return false;
    }
    m_newState = next->m_newState;
    setText(QObject::tr("Edit Code Block '%1'").arg(m_newState.title));
    return true;
}

EditResultTableCommand::EditResultTableCommand(SchematicCanvas *canvas,
                                               QString tableId,
                                               core::ResultTableInstance oldState,
                                               core::ResultTableInstance newState,
                                               bool mergeable)
    : QUndoCommand(QObject::tr("Edit Results Table '%1'").arg(newState.title)), m_canvas(canvas),
      m_tableId(std::move(tableId)), m_oldState(std::move(oldState)),
      m_newState(std::move(newState)), m_mergeable(mergeable) {}

void EditResultTableCommand::undo() {
    if (auto *rt = m_canvas->mutableDocument().findResultTable(m_tableId)) {
        *rt = m_oldState;
    }
    m_canvas->notifyDocumentMutated({m_tableId});
}

void EditResultTableCommand::redo() {
    if (auto *rt = m_canvas->mutableDocument().findResultTable(m_tableId)) {
        *rt = m_newState;
    }
    m_canvas->notifyDocumentMutated({m_tableId});
}

int EditResultTableCommand::id() const {
    return m_mergeable ? 1005 : -1;
}

bool EditResultTableCommand::mergeWith(const QUndoCommand *other) {
    if (!m_mergeable || other->id() != id()) {
        return false;
    }
    const auto *next = static_cast<const EditResultTableCommand *>(other);
    if (!next->m_mergeable || next->m_tableId != m_tableId) {
        return false;
    }
    m_newState = next->m_newState;
    setText(QObject::tr("Edit Results Table '%1'").arg(m_newState.title));
    return true;
}

EditLabelCommand::EditLabelCommand(SchematicCanvas *canvas,
                                   QString labelId,
                                   QString oldName,
                                   QString newName,
                                   bool mergeable)
    : QUndoCommand(QObject::tr("Rename Net Label")), m_canvas(canvas),
      m_labelId(std::move(labelId)), m_oldName(std::move(oldName)), m_newName(std::move(newName)),
      m_mergeable(mergeable) {}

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

int EditLabelCommand::id() const {
    return m_mergeable ? 1003 : -1;
}

bool EditLabelCommand::mergeWith(const QUndoCommand *other) {
    if (!m_mergeable || other->id() != id()) {
        return false;
    }
    const auto *next = static_cast<const EditLabelCommand *>(other);
    if (!next->m_mergeable || next->m_labelId != m_labelId) {
        return false;
    }
    m_newName = next->m_newName;
    return true;
}

EditDocumentMetadataCommand::EditDocumentMetadataCommand(SchematicCanvas *canvas,
                                                         QString oldTitle,
                                                         QStringList oldDirectives,
                                                         QString newTitle,
                                                         QStringList newDirectives,
                                                         bool mergeable)
    : QUndoCommand(QObject::tr("Edit Circuit Properties")), m_canvas(canvas),
      m_oldTitle(std::move(oldTitle)), m_oldDirectives(std::move(oldDirectives)),
      m_newTitle(std::move(newTitle)), m_newDirectives(std::move(newDirectives)),
      m_mergeable(mergeable) {}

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

int EditDocumentMetadataCommand::id() const {
    return m_mergeable ? 1004 : -1;
}

bool EditDocumentMetadataCommand::mergeWith(const QUndoCommand *other) {
    if (!m_mergeable || other->id() != id()) {
        return false;
    }
    const auto *next = static_cast<const EditDocumentMetadataCommand *>(other);
    if (!next->m_mergeable) {
        return false;
    }
    m_newTitle = next->m_newTitle;
    m_newDirectives = next->m_newDirectives;
    return true;
}

} // namespace qucsse::schematic
