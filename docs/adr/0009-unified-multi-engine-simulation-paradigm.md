# ADR-0009: Unified Multi-Engine Box-Driven Simulation Paradigm (KISS)

- **Status**: Accepted (Branch `feat/multi-engine-paradigm`)
- **Date**: 2026-12-24
- **Deciders**: Qucs-SE Maintainers

## Context

Previously, Qucs-SE treated NGSpice simulation and Lcapy symbolic analysis as two separate workflows with separate docks (`Simulation Output (NGSpice)` and `Lcapy & Symbolic`), separate menus, and a form-heavy UI inside the Lcapy dock. As Qucs-SE expands to additional simulators (`Xyce`, `SpiceOpus`, etc.), duplicating per-engine panels violates KISS and fragments the user experience.

## Decision

Adopt a **unified, Qucs-S-inspired, box-driven multi-engine simulation paradigm**:

1. **Per-Schematic Simulation Engine (`SchematicDocument::simulationEngine`)**:
   - Every schematic stores its active engine ID (`"ngspice"`, `"lcapy"`, `"xyce"`, `"spiceopus"`) in `.qse.json` (default `"ngspice"`).
   - Switching tabs or changing the engine selector dynamically updates:
     - **`Components` dock**: Filters symbols to those compatible with the active engine (with an optional `All` toggle) and switches the `Simulation` category to engine-specific ready-to-drop instruction boxes (`.tran`/`.ac`/`.dc`/`.op`/SPICE/Equations/Table for SPICE engines; Impedance, Transfer $H(s)$, Node Voltage, Thévenin, Norton, Nodal Equations, and Custom Script Python/Lcapy boxes for Lcapy).
     - **`Netlist & Editor` dock**: Generates the active engine's native netlist/script (SPICE dialect for NGSpice/Xyce/SpiceOpus; transparent Python/Lcapy script with both `cct` [exact/numeric] and `cct_sym` [symbolic] + enabled `lcapy_code` boxes for Lcapy) with automatic Kate syntax highlighting (`SPICE` vs `Python`).
     - **`Output` dock**: A single, pure-results dock (no configuration forms). Shows `Simulation Log` + `Parsed Vectors (.raw)` for SPICE CLI engines, and `Symbolic Results` (SVG + text + LaTeX + `Embed on Schematic`) + `Python Variables` (`Computed`, `Circuit`, `Built-in`) for Lcapy.
     - **`F5` (Run Simulation)**: Uniformly runs whatever is in `Netlist & Editor` (auto-regenerated from schematic + boxes when *Live Sync* is enabled, or hand-edited directly when unlocked).
2. **LaTeX / CircuiTikZ Export in `Tools`**:
   - Always present under `Tools → Export LaTeX / CircuiTikZ...`, opening a dedicated preview/export dialog (`CircuitikzExportDialog`), currently enabled when the active engine is `lcapy` and disabled on other engines.

## Consequences

- **Positive**:
  - One consistent KISS mental model across every simulator: *pick engine → place circuit & simulation box(es) → press F5 → inspect `Output`*.
  - Zero redundant form UIs; Lcapy users get full Python/Lcapy expressiveness (`cct`, `cct_sym`, `.partfrac()`, `.ILT()`, etc.) directly from boxes on the schematic.
  - Adding future engines (LTspice, Qucsator, etc.) only requires adding an engine spec, netlist dialect, and box templates.
- **Negative**:
  - Users migrating from the earlier `Lcapy & Symbolic` dropdown dock now place a Lcapy box on the schematic instead (one click from `Components`).
