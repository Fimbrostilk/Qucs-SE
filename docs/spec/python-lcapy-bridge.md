# Subsystem Specification: Python Bridge, Lcapy Symbolic Analysis & CircuiTikZ Export

## 1. Overview

This specification defines **Phase 4A** of Qucs-SE's Python ecosystem integration (`ADR-0008`):

- **`python/qucsse_py`**: MIT-licensed companion Python package.
- **`qucsse::integrations::PythonBridge`**: Out-of-process JSON-RPC process manager in `src/integrations/`.
- **`qucsse::app::LcapyPanelWidget`**: Dockable in-app UI wrapped in `ToolDockWidget` (Wayland-safe).
- **`PreferencesDialog` Python & Lcapy section**: Interpreter selection, `.venv` auto-detection, and live environment probe.

## 2. Companion Package (`python/qucsse_py`)

| Module | Responsibility | Required Dependencies |
| --- | --- | --- |
| `qucsse_py.schematic` | Parses `.qse.json` and `.sym.json`, mirrors C++ `transformSymbolPoint` and union-find connectivity (`NetlistGenerator`) | Python stdlib only |
| `qucsse_py.raw_parser` | Parses binary (little-endian) & ASCII NGSpice `.raw` datasets (real & complex, multi-plot) | Python stdlib (`numpy` optional) |
| `qucsse_py.lcapy_bridge` | Lcapy netlist/script export, Lcapy symbolic analysis, exact-coordinate CircuiTikZ export, DVI→SVG LaTeX renderer | Stdlib (`lcapy`/`sympy` optional for symbolic math; `latex`+`dvisvgm` optional for SVG) |
| `qucsse_py.worker` | Line-delimited JSON-RPC server over `stdin`/`stdout` | Python stdlib only |

## 3. JSON-RPC Wire Protocol

Each message on `stdin` and `stdout` is a single compact UTF-8 JSON object terminated by `\n`.

- **Request**: `{"id": <uint64>, "method": "<name>", "params": { ... }}`
- **Response**: `{"id": <uint64>, "ok": <bool>, "result": { ... }, "error": "<msg>"}`

### Supported Methods

1. `ping`: Returns `{python_version, executable, packages: {lcapy, sympy, numpy, scipy, matplotlib, nbformat}, has_latex, has_dvisvgm}`.
2. `inspect_schematic`: Resolves schematic nets and warnings from `schematic` (JSON object) or `schematic_path` + `symbol_paths`.
3. `export_lcapy`: Generates `{netlist, python_script, nets, warnings}` in either `symbolic=true` or `symbolic=false` (numeric SI-parsed) mode.
4. `export_circuitikz`: Generates exact-coordinate `{latex, snippet_latex, standalone_latex, warnings}` directly from schematic geometry (40 scene units = 1 cm, inverted Y axis, automatic junction dots, net labels, polarity-aligned sources).
5. `render_svg`: Compiles a CircuiTikZ, math, or auto-detected (`mode="auto"`) LaTeX snippet via `latex`/`pdflatex -output-format=dvi` + `dvisvgm --no-fonts -n --exact-bbox`, tinting foreground with theme `fg_hex`.
6. `run_lcapy_script`: Executes the transparent Lcapy script and returns `{ok, expressions, diagrams, variables, summary_text, latex, svg, display_updates}`. Accepts an optional `display_targets` array so on-canvas live display blocks (`live_show`, `live_draw`, `live_vars`) update in a single pass on every `F5` run.
7. `symbolic_analysis`: Runs Lcapy symbolic analysis (`impedance`, `transfer`, `node_voltage`, `thevenin`, `norton`, `nodal_equations`) with optional `remove_port_sources=true` for impedance queries and optional inline `render_svg=true`.
8. `exec_code`: Executes Python code in a persistent `WorkerServer.namespace` (foundation for Phase 4B Native Qt Notebook).
9. `shutdown`: Exits worker cleanly with exit code `0`.

## 4. C++ Integration & UI

- `PythonBridge` resides in `qucsse_integrations` (no KF6 dependency, compiles identically on `linux-kf6` and `portable-qt6`).
- `LcapyPanelWidget` lives in `src/app/` and connects to `PythonBridge` asynchronously; node dropdowns populate synchronously from `qucsse::core::NetlistGenerator` so UI updates have zero latency.
- Optional `Qt6::Svg` (`QUCSSE_HAVE_QT_SVG`) renders vector SVG previews of both symbolic equations and CircuiTikZ schematics; when unavailable, text/LaTeX views continue to work cleanly.
