# ADR 0015 — KISS Results Display, Native Simulator Equations, and Manual Plot Workspace

- **Status:** Accepted
- **Date:** 2026-12-29

## Context

Over earlier milestones, Qucs-SE accumulated overlapping post-processing abstractions:

1. **Equations blocks (`kind: "equations"`)** duplicated mathematical post-processing that native simulators already express transparently (e.g., NGSpice `.control` / `let` / `.meas` / `print`, Xyce `.PRINT`/`.MEASURE`, Lcapy Python scripts, or Jupyter Notebooks).
2. **Results Table (`resultTables`)** overlapped with **Live Display (`symbolicCards` with `live_vars`)**, creating two separate on-canvas result widgets plus a redundant `+ Table` tab in the Plot Workspace.
3. **Component Palette simulation presets** (`.tran`, `.ac`, `.dc`, `.op`, and seven Lcapy snippet boxes) added palette noise instead of keeping one transparent code block per simulator engine.
4. **Plot Workspace auto-behaviors** automatically opened the Plot dock on `F5`, generated default Bode/voltage tabs, auto-wrapped AC double-clicks in `dB(...)`, and hid manual X-axis/range/label controls — contradicting Xschem/Qucs-S transparency and manual control.

## Decision

1. **Remove Equations blocks and Results Tables (`ResultTableInstance`):**
   - Post-simulation equations are written natively in the engine's own code block (`SPICE Code Block` or `Lcapy Script`) or in an attached Jupyter Notebook.
   - Legacy `.qse.json` files remain safely readable: `kind: "equations"` blocks migrate on load to commented `spice_code` blocks so no user text is lost, and legacy `resultTables` migrate into unified `live_vars` Results Display cards.
   - Python Notebook `push_table()` redirects to the unified Results Display card (`SymbolicCardInstance`) so existing notebooks keep working without `ResultTableInstance`.

2. **Unify on-canvas results into one resizable `Results Display` block (`SymbolicCardInstance`):**
   - Add `"live_raw"` mode to display verbatim simulator stdout/log with an optional section/substring filter (`targetFilter`, empty = full raw log).
   - Keep engine-aware modes in the properties dialog:
     - **SPICE engines:** only `Raw Simulator Output` (`live_raw`) and `Variables / .meas` (`live_vars`).
     - **Lcapy:** `show()` (LaTeX), `draw()` (diagram), `Variables (LaTeX)`, and `Raw Simulator Output` (`live_raw`).
   - Support interactive canvas resize handles (with Undo/Redo and optional persisted `width`/`height`) on both `Results Display` cards and `Embedded Plot` items.

3. **Keep `.control ... .endc` 100% transparent in `NgspiceRunner`:**
   - Never mutate or inject commands into a user's `.control` block.
   - Detect and parse any `.raw` file referenced by `write <path>` in the netlist if `qucsse_sim.raw` was not written.
   - Treat `.control` runs that produce stdout/measurements without a `.raw` file as normal successful runs, updating all on-canvas `Results Display` cards (`live_raw` and `live_vars`).

4. **Make `PlotWorkspace` strictly manual (Qucs-S style):**
   - Finishing `F5` never auto-opens/focuses the Plot Workspace dock and never auto-creates plot tabs or traces; it only refreshes available analyses/vectors and existing user-created tabs.
   - Schematic Probe (`P`) only appends to an already-open plot tab (never auto-opens docks or creates tabs).
   - Provide a single `+ Plot` action with plot-type selector (`Cartesian`, `Polar`, `Smith`, `FFT`) that always creates an empty plot tab.
   - Double-clicking a vector appends the exact literal vector name (linear `|v|` in Cartesian AC without auto-wrapping in `dB()`; cross-analysis vectors add their analysis prefix such as `tran.`/`ac.`), with an optional right-click context menu on complex vectors for `dB`, `phase`, `real`, and `imag`.
   - Expose manual controls for tab base analysis, figure/axis titles, X-axis expression (`xExpression`), manual X/Y axis ranges + `Auto`, in-place trace expression/label editing, minimal trace styling (**Color, Line Style, Line Width** only), and an opt-in `Stats` strip (hidden by default with metric checkboxes).
   - Add persistent Qucs-S-style `PlotMarker` callouts (point on curve + leader line + draggable `(X, Y)` box) stored in `PlotFigureConfig`, rendered in `PlotWorkspace`, embedded schematic plots, and SVG/PDF/PNG exports, alongside temporary `C1`/`C2` cursors.

5. **Simplify the Component Palette `Simulation` section:**
   - Show only `SPICE Code Block` + `Results Display` for SPICE engines, and `Lcapy Script` + `Results Display` for Lcapy.

## Consequences

- Simpler, more transparent mental model aligned with KISS, Xschem, and Qucs-S.
- Users gain direct manual control over plots, persistent Qucs-S markers, resizable embedded plots/result cards, and verbatim simulator output display on the schematic.
- Legacy `.qse.json` schematics and starter tutorials continue to open cleanly without data loss.
