# ADR-0010: Live Dynamic Display Blocks & KISS TeX Equation Blocks

- **Status**: Accepted
- **Date**: 2026-12-25

## Context

Under the unified multi-engine paradigm (`ADR-0009`), users run both SPICE engines (NGSpice, Xyce, SpiceOpus) and Lcapy (Symbolic) with `F5`. Previously:

1. Embedding Lcapy `show()` equations or `draw()` diagrams onto the schematic required opening `View → Output → Diagrams / Symbolic Results` and clicking *Embed on Schematic*, creating a static snapshot that did not update when the circuit was re-simulated.
2. There was no unified live variable display card that automatically renders variables in LaTeX when running Lcapy and as formatted scalar/complex values when running SPICE engines.
3. Users could not place free-form `.tex` equation blocks directly on the schematic using the embedded Kate editor.

## Decision

Extend `qucsse::core::SymbolicCardInstance` (serialized cleanly under `symbolicCards` without SVG blobs) to support four first-class on-canvas display modes alongside legacy static snapshots:

1. **`live_show`**: Dynamically updates on Lcapy `F5` with `show()` / `eval_at()` / `show_nodal()` LaTeX output (optional label/index filter).
2. **`live_draw`**: Dynamically updates on Lcapy `F5` with `draw()` / `.draw()` CircuiTikZ diagrams (optional title, 1-based index, or Python variable/expression filter).
3. **`live_vars`**: Cross-simulator variable display block.
   - Under **Lcapy**: evaluates listed variable names / expressions (or all user-computed variables when empty) inside the active Lcapy namespace and renders them in LaTeX SVG (or as a diagram SVG if a single drawable circuit/network variable is requested).
   - Under **SPICE engines**: evaluates listed variable names / expressions (or all Equations / `.meas` results when empty) via `CalculationEngine` with configurable complex format and precision.
4. **`tex_block`**: KISS user-authored `.tex` block launched from `Tools → Add TeX Equation Block`, edited with embedded **Kate** (`ITextEditorHost` in `LaTeX` highlighting mode + Vi mode support, with pure Qt fallback when `QUCSSE_ENABLE_KF6=OFF`), and compiled to theme-tinted vector SVG via `PythonBridge::render_svg` (`mode="auto"`).

## Consequences

- **Zero `.qse.json` bloat**: Only plain-text configuration (`analysisType`, `targetFilter`, `variablesText`, `texCode`, `showFrame`) and cached `latex`/`summaryText` are stored; SVGs remain runtime-only and rehydrate automatically on file open.
- **Single-pass Lcapy execution**: `run_lcapy_script` evaluates all `display_targets` in one RPC round-trip and reuses already-compiled SVGs when unfiltered.
- **Strict module boundaries preserved**: `qucsse_core` stays QtCore-only, `qucsse_schematic` stays QtWidgets-only, and Kate remains strictly behind `ITextEditorHost` in `qucsse_integrations`.
