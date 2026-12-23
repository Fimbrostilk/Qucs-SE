# ADR-0007: On-Canvas SPICE Code Blocks, Kate-Theme Highlighting & Unified Properties Dock

- **Status**: Accepted
- **Date**: 2026-12-22
- **Related**: `ADR-0003`, `ADR-0004`, `docs/spec/schematic-format.md`

## Context

Inspired by Xschem (`code` / `code_shown`) and Qucs-S (simulation/directive blocks), users need SPICE directives to live directly on the schematic as first-class selectable items rather than hidden inside a document-level text field. Additionally, the model must cleanly accommodate future guided simulation "wrappers" (e.g., `.tran`, `.ac`, `.dc`, `.param` blocks) without breaking the `.qse.json` schema.

## Decision

1. **First-Class `CodeBlockInstance` in `qucsse_core`**:
   - Stores `id`, `title`, `kind` (`"spice_code"` now, extensible to future wrapper types), `code`, `wrapperParams`, `position`, `showCode`, `enabled`, `placement` (`Header` / `Footer`), and `order`.
   - `SchematicSerializer` automatically migrates legacy document-level `directives` arrays into a visible `CodeBlockInstance` when opening older `.qse.json` files.
   - `NetlistGenerator` emits enabled `Header` blocks before component instances and enabled `Footer` blocks after component instances, sorted stably by `order`.

2. **Kate-Theme Syntax Highlighting Behind `ISyntaxHighlightService` (`qucsse_integrations`)**:
   - To preserve strict module boundaries (`qucsse_schematic` must never include `KF6::*` headers), `qucsse_schematic` defines a pure Qt 6 `ICodeSyntaxProvider` interface consumed by `CodeBlockGraphicsItem`.
   - `qucsse_integrations` implements `ISyntaxHighlightService` via `KF6::SyntaxHighlighting` + `KTextEditor::Editor::instance()->theme()` (live-synced on `configChanged`) when `QUCSSE_HAVE_KF6=1`, and a palette-aware regex SPICE highlighter fallback for `portable-qt6`.

3. **Unified `Properties` Dock & Embedded Kate Editing**:
   - The `Properties & Directives` dock is renamed to `Properties` and achieves 100% feature parity with double-click dialogs (`ComponentPropertiesDialog` and `CodeBlockPropertiesDialog`).
   - Both `CodeBlockPropertiesDialog` and the `Properties` dock embed `ITextEditorHost` (Kate on `linux-kf6` with VI mode support; `QPlainTextEdit` fallback on `portable-qt6`).
   - Edits in the `Properties` dock apply live with debouncing and mergeable `QUndoCommand`s so typing does not spam the undo history.

## Consequences

- Directives are transparent, movable, toggleable (`showCode` / `enabled`), and syntax-highlighted with the exact active Kate theme directly on the schematic.
- Future Qucs-S style simulation wrappers plug into `CodeBlockInstance::kind` + `wrapperParams` + `effectiveSpiceCode()` with zero schema breakage.
