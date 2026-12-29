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

### Phase 3B — Multi-SPICE Simulator Registry & Backends *(Partially Complete)*
- [x] Unified `SimulationEngineRegistry` with toolbar engine selector, Preferences executable overrides, and dialect-aware netlist generation for **NGSpice**, **Xyce**, **SpiceOpus**, and **Lcapy (Symbolic)**
- [ ] Optional `libngspice` shared-library backend for interactive in-memory simulation
- [ ] Additional SPICE simulator backends (LTspice native/Wine, Generic Custom SPICE) via `ISimulatorBackend`

## Phase 4 — Native Python, Lcapy & Notebook Integration *(Complete)*
### Phase 4A — Python Bridge, Lcapy Symbolic Analysis & CircuiTikZ Export *(Complete)*
- [x] Companion MIT Python package (`python/qucsse_py`) reading `.qse.json` schematics, `.sym.json` libraries, and binary/ASCII NGSpice `.raw` files (`ADR-0008`, `docs/spec/python-lcapy-bridge.md`)
- [x] Out-of-process JSON-RPC `PythonBridge` in `qucsse_integrations` with virtualenv auto-detection and Preferences configuration + environment probe
- [x] Geometry-faithful exact-coordinate LaTeX / CircuiTikZ export with live DVI+`dvisvgm` SVG preview (works even without `lcapy`)
- [x] In-app `Lcapy & Symbolic` dock for live $Z(s)$/$Z(j\omega)$, $H(s)$ + poles/zeros, $V(s)$, Thévenin/Norton equivalents, nodal equations, and runnable Lcapy script export

### Phase 4B — Native Lightweight Qt `.ipynb` Notebook *(Complete)*
- [x] Native Qt `.ipynb` Notebook widget (central tabs + side-by-side dock, no `Qt6WebEngineWidgets` / no JupyterLab server) executing against the persistent `PythonBridge` worker + optional `ipykernel` (ZMQ) adapter (`ADR-0014`, `docs/spec/notebook.md`)
- [x] Read, edit, run, and save standard nbformat v4.5 `.ipynb` notebooks (with Git-clean output stripping and `# %%` `.py` export) with live `sch`, `sim`, lazy `cct`/`cct_sym`, headless `run_sim()`, atomic undoable `set_param()`, and `push_display()`/`push_table()`/`push_plot()`
- [x] Streaming stdout/stderr, rendered LaTeX SVG equations, HTML tables, and Matplotlib PNG/SVG figure display + bundled starter notebooks (`examples/notebooks/`)
