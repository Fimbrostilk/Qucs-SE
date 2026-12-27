# ADR 0014: Native Qt Jupyter Notebook Engine and Bidirectional Circuit Bridge

- **Status:** Accepted
- **Date:** 2026-12-27

## Context

Following `ADR-0008` (Phase 4A Python bridge and Lcapy integration), Phase 4B delivers native Jupyter `.ipynb` Notebook workflows inside Qucs-SE so electrical engineers can combine interactive Python computation, parametric NGSpice sweeps, optimization, symbolic Lcapy derivations, and rich documentation directly alongside their schematics — without bundling Chromium (`Qt6WebEngineWidgets`) or requiring a browser-based JupyterLab server.

## Decision

1. **Pure-Core `.ipynb` Domain Model (`qucsse_core`)**:
   - Add `NotebookDocument`, `NotebookCell`, `NotebookOutput`, and `NotebookSerializer` in `qucsse_core` (`Qt6::Core` only) reading/writing standard nbformat v4.5 JSON with optional output stripping for clean Git commits.
   - Add an optional `notebookPath` field to `SchematicDocument` (`.qse.json`) to link companion notebooks to circuits alongside `<circuit_stem>.ipynb` auto-discovery.
2. **Dual Workspace Hosting (Central Tabs + Side-by-Side Dock)**:
   - Support opening `.ipynb` files both in the central multi-tab workspace alongside schematics and inside a dedicated dockable/pop-out `Notebook` `ToolDockWidget` dynamically synchronized with the active schematic tab.
3. **Hybrid Kernel Strategy (Built-in `qucsse_py` Default + Optional `ipykernel`)**:
   - Milestone 1 extends `qucsse_py.worker` with a stateful `NotebookKernel` supporting streaming `stdout`/`stderr` JSON-RPC events, IPython-style last-expression evaluation, automatic Matplotlib PNG capture, SymPy/Lcapy LaTeX SVG rendering, HTML tables, and a bidirectional circuit API (`sch`, `sim`, lazy `cct`/`cct_sym`, headless `run_sim()`, undoable `set_param()`, and `push_display()`/`push_table()`/`push_plot()`).
   - All live schematic edits emitted by a notebook cell are applied in C++ as a single `QUndoStack` macro so one `Ctrl+Z` cleanly reverts the entire cell.
   - Milestone 2 will add an optional `ipykernel` (`jupyter_client` ZMQ) adapter behind the same notebook session interface.
4. **Lightweight Per-Cell Editors with Full-Editor Escalation**:
   - Provide a lightweight `CodeCellEditor` in `qucsse_integrations` sharing multi-language syntax highlighting, auto-indent, autocomplete, line numbers, and VI input mode without duplicating full Kate status/find chrome on every cell, plus a 1-click "Open in Full Editor" dialog backed by `ITextEditorHost`.

## Consequences

- Standard `.ipynb` files created in Qucs-SE open cleanly in JupyterLab, VS Code, and GitHub, while unlocking tight parametric simulation and live schematic editing impossible in external notebooks alone.
- Zero new mandatory C++ dependencies; both `linux-kf6` and `portable-qt6` builds remain lean and MIT-clean.
