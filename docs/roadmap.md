# Qucs-SE Roadmap

Development follows **vertical slices**: each phase delivers a working, testable milestone rather than building disconnected infrastructure.

## Phase 0 — Foundation & Base Application *(Complete)*
- [x] Public repository, MIT license, `AGENTS.md`, ADRs, and architecture docs
- [x] Modular CMake build with `linux-kf6` and `portable-qt6` presets + CI
- [x] Base `MainWindow` respecting OS theme & icon theme
- [x] File browser dock (`KF6::KIO` / Dolphin integration + Qt fallback)
- [x] Embedded text editor dock (`KF6::TextEditor` / Kate + Qt fallback)
- [x] Interactive schematic canvas base (theme-aware grid, zoom, pan, coordinates)
- [x] NGSpice binary discovery and initial unit test suite

## Phase 1 — Transparent Schematic & NGSpice MVP *(Complete)*
- [x] Write specs: `docs/spec/schematic-format.md`, `docs/spec/symbol-format.md`, `docs/spec/simulator-backend.md`, and `docs/adr/0004-json-schematic-and-symbol-format.md`
- [x] Implement domain model in `core` (components, pins, wires, labels, JSON serialization, union-find connectivity & netlist extraction)
- [x] Create starter CircuiTikZ-style symbol pack (`R`, `R_eu`, `C`, `L`, `V`, `I`, `GND`)
- [x] Interactive placement, rotation, mirroring, orthogonal wiring, net labels, Property Inspector, and `QUndoStack` on canvas
- [x] Live SPICE netlist generation synchronized with the embedded Kate editor (with custom netlist unlock mode)
- [x] Execute NGSpice asynchronously with live log output and binary/ASCII `.raw` parser

## Phase 2 — Customizable Engineering Plotting *(Next)*
- [ ] Select/integrate MIT-compatible plotting backend (e.g., Qwt LGPL or custom Qt6 engine; see ADR-0002)
- [ ] Transient, AC (Bode mag/phase), DC sweep, and parametric sweep views
- [ ] Differential cursors, zoom/pan, mathematical trace expressions, and style presets
- [ ] Vector export (SVG/PDF) and theme-aware defaults

## Phase 3 — CircuiTikZ Symbol Ecosystem & Multi-SPICE
- [ ] Automated generator script extracting geometry from CircuiTikZ definitions
- [ ] Expanded standard component library (diodes, BJTs, MOSFETs, op-amps, controlled sources)
- [ ] Built-in custom symbol editor and user symbol library paths
- [ ] Additional SPICE simulator backends (e.g., Xyce, LTspice) via `ISimulatorBackend`
- [ ] Optional `libngspice` shared-library backend for interactive simulation

## Phase 4 — Native Lcapy & Jupyter Integration
- [ ] Companion Python package (`python/qucsse_py`) reading Qucs-SE schematics and `.raw` outputs
- [ ] Out-of-process JSON-RPC Python bridge (works with user virtualenvs/Conda)
- [ ] Native Lcapy export to LaTeX/CircuiTikZ and in-app symbolic analysis ($H(s)$, impedances, nodal equations)
- [ ] Native Jupyter Notebook workflow (kernel/notebook integration with live access to active schematic & simulation data)
