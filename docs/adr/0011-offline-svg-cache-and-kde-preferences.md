# ADR-0011: Offline Compressed SVG Cache, Theme-Adaptive Recoloring & KDE-Style Preferences

- **Status**: Accepted
- **Date**: 2026-12-25

## Context

Qucs-SE is increasingly used to author self-contained interactive tutorials (combining schematics, Lcapy scripts, live symbolic outputs/diagrams, and TeX notes) that are shared with students and professors on Windows or Linux machines where TeX Live / MiKTeX, Python/Lcapy, or NGSpice may not yet be installed or added to `PATH`.

Previously:
1. `SymbolicCardInstance::cachedSvg` was never persisted to `.qse.json`, requiring TeX Live + Python to recompile every TeX and Lcapy card upon opening a tutorial file.
2. Compiled SVGs baked a fixed foreground hex color (e.g., light text from a dark Linux theme), which became unreadable on light OS themes without recompiling.
3. Preferences was a single scrolling form with no custom schematic appearance controls and no executable overrides for NGSpice, Xyce, SpiceOpus, or LaTeX binaries.

## Decision

1. **Compressed Offline SVG Cache + Source Hash in `.qse.json`**:
   - Persist `cachedSvgZ` (`qCompress` zlib + Base64, ~5x smaller than raw SVG XML) and `cachedSvgHash` (SHA-256 of the source: `texCode` + `texAdvancedMode` + `texPreamble` for `tex_block`, or `latex` for Lcapy cards) on `SymbolicCardInstance`.
   - **Recompile policy**: Opening a `.qse.json` with a cached SVG displays it immediately without invoking Python or LaTeX. Recompilation is triggered only when the source is modified and TeX (`latex`/`pdflatex` + `dvisvgm`) is detected.
   - **Runtime theme-adaptive SVG tinting**: `SymbolicCardGraphicsItem` dynamically recolors the SVG's foreground `fill`/`stroke` hex color to the active card text color before loading into `QSvgRenderer`, making precompiled tutorials equally legible on both dark and light themes with zero recompilation.
   - Rename user-facing `TeX Equation Block` labels to simply **`TeX`**.
2. **Tool Path Overrides (Windows / Non-PATH Support)**:
   - Support optional custom executable paths for `ngspice`, `xyce`, `spiceopus` in `SimulationEngineRegistry` / `NgspiceRunner`, and an optional `latexBinDir` in `PythonBridge` (prepended to the worker subprocess `PATH` so `shutil.which("latex")` and `shutil.which("dvisvgm")` work without modifying system environment variables).
3. **KDE Plasma-Style Preferences Dialog & `SchematicAppearance`**:
   - Reorganize `PreferencesDialog` into a left icon-sidebar + right stacked panel with `Defaults` and `OK` / `Apply` / `Cancel` (live apply without closing), using pure Qt 6 widgets so both `linux-kf6` and `portable-qt6` look native.
   - Introduce `qucsse::schematic::SchematicAppearance` with presets (*System Theme*, *Dark CAD*, *Light Paper*), per-element color overrides (background, grid style/color, wires, junctions, symbols, text/labels, selection, crosshair, optional card override), stroke width controls, and an interactive mini schematic preview inside *Appearance*.

## Consequences

- Tutorial `.qse.json` files remain single-file, self-contained, reasonably compact, and open instantaneously even on fresh Windows machines without MiKTeX, Python, or NGSpice.
- Strict module dependency boundaries (`qucsse_core` QtCore-only, `qucsse_simulation` QtCore-only, KF6 isolated in `qucsse_integrations`) remain intact.
