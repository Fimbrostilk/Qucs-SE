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

## Phase 2 — Customizable Engineering Plotting *(Complete)*
### Phase 2A — Core MIT Engine, Bode/Multi-Pane, Cursors & Export *(Complete)*
- [x] Custom MIT Qt 6 `QPainter` plotting engine (`ADR-0005`, `docs/spec/plotting.md`)
- [x] Transient, AC (coupled Bode mag dB + phase ° with log decades), DC/XY, and synchronized multi-pane stacked views
- [x] Math expression engine (`dB`, `phase`, `mag`, `re`, `im`, `deriv`, `integ`, differential `v(a,b)`) & SI tick formatting
- [x] Interactive box zoom, wheel/pinch zoom, pan, fit, draggable dual cursors (`C1`/`C2`, `ΔX`, `1/ΔX`, `ΔY`), and automatic measurements (min, max, Vpp, mean, RMS, `-3 dB` cutoff)
- [x] Per-trace & axis customization, style presets (*System Theme*, *Publication LaTeX*, *Dark Oscilloscope*), and export to SVG, PDF, PNG, and CSV

### Phase 2B — Advanced Analysis & Schematic-Embedded Plots *(Complete)*
- [x] Polar and Smith Chart plot views
- [x] FFT / frequency spectrum calculation over transient waveforms (uniform resampling + Hann/Blackman/Rectangular window + radix-2 FFT)
- [x] Direct schematic probing (`P` mode: click wire/node/pin to plot `v(net)` or component for `i(comp)`)
- [x] Embedded schematic plots (Qucs-S style via shared `PlotRenderer`) and full workspace/embedded plot persistence in `.qse.json`

## Phase 3 — CircuiTikZ Symbol Ecosystem & Multi-SPICE *(In Progress)*
### Phase 3A — CircuiTikZ Symbol Pack, Extractor & Authoring Tools *(Complete)*
- [x] Automated CircuiTikZ geometry extractor script (`tools/circuitikz_extract.py`, DVI + `dvisvgm`, `ADR-0006`)
- [x] Expanded standard component library (33 symbols: passives, diodes, Zener, Schottky, LED, BJT NPN/PNP, MOSFET NMOS/PMOS, 3-pin/5-pin op-amps, VCVS/VCCS/CCVS/CCCS, power rails VCC/VDD/VSS, ports, voltage switch, transformer, AND/OR/NOT/NAND/NOR/XOR gates) with automatic deduplicated `.model`/`.subckt` emission
- [x] Visual interactive Symbol Editor with live Light/Dark preview and in-app CircuiTikZ snippet importer
- [x] SPICE `.subckt` Symbol Wizard (`SubcktParser` + auto DIP/box symbol generator)
- [x] Configurable user & project-local symbol libraries with palette search filter and live reload

### Phase 3B — Multi-SPICE Simulator Registry & Backends *(Next)*
- [ ] Unified `ISimulatorRunner` / `SimulatorRegistry` with toolbar & Preferences simulator selector
- [ ] Optional `libngspice` shared-library backend for interactive in-memory simulation
- [ ] Additional SPICE simulator backends (Xyce, LTspice native/Wine, Generic Custom SPICE) via `ISimulatorBackend`

## Phase 4 — Native Lcapy & Jupyter Integration
- [ ] Companion Python package (`python/qucsse_py`) reading Qucs-SE schematics and `.raw` outputs
- [ ] Out-of-process JSON-RPC Python bridge (works with user virtualenvs/Conda)
- [ ] Native Lcapy export to LaTeX/CircuiTikZ and in-app symbolic analysis ($H(s)$, impedances, nodal equations)
- [ ] Native Jupyter Notebook workflow (kernel/notebook integration with live access to active schematic & simulation data)
