# ADR-0008: Out-of-Process Python Bridge, Lcapy Symbolic Analysis, CircuiTikZ Export, and Native Qt Notebook

- **Status**: Accepted
- **Date**: 2026-12-23
- **Deciders**: Qucs-SE Maintainers

## Context

Qucs-SE requires first-class integration with the Python scientific circuit ecosystem:

1. **Lcapy** symbolic circuit analysis ($Z(s)$, $Z(j\omega)$, $H(s)$, $V(s)$, Thévenin/Norton equivalents, nodal equations) and Lcapy netlist/script export.
2. **LaTeX / CircuiTikZ** schematic export with live preview.
3. **Jupyter `.ipynb` Notebook** workflows with live access to the active schematic and latest NGSpice simulation data.

Two architectural tensions must be resolved cleanly:

- **Python Virtual Environments & Licensing**: Embedding CPython (`libpython`) inside the C++ binary tightly couples Qucs-SE to a single system Python ABI and breaks user virtualenvs (`.venv`, Conda, Poetry) where `lcapy`, `sympy`, `numpy`, and `matplotlib` are installed.
- **Native Desktop Weight vs. Embedded Browser**: Hosting JupyterLab inside `Qt6WebEngineWidgets` adds a ~250 MB Chromium dependency, heavy RAM footprint, and complex packaging across Linux/Windows/macOS.
- **Lcapy Drawing Layout Limitations**: Lcapy's automatic `cct.draw()` layout engine fails with a horizontal graph loop error whenever multiple components reference a shared global net (such as ground `0`) at distinct schematic coordinates, whereas Qucs-SE already stores exact user-authored 2D coordinates and `.sym.json` CircuiTikZ mappings.

## Decision

1. **Out-of-Process JSON-RPC Worker (`qucsse_py.worker`) + C++ `PythonBridge`**:
   - Bundle a pure-Python MIT companion package `python/qucsse_py` (loaded via `PYTHONPATH`, optionally installable via `pyproject.toml`).
   - Run `python -u -m qucsse_py.worker` asynchronously via `QProcess` inside `qucsse_integrations` (`PythonBridge`), communicating over line-delimited JSON-RPC on `stdin`/`stdout`.
   - Support arbitrary user-selected Python interpreters/virtualenvs with automatic `.venv` discovery and a synchronous environment probe in `PreferencesDialog`.

2. **Hybrid Symbolic + Geometry-Faithful LaTeX Strategy**:
   - **Symbolic Analysis**: Feed Lcapy `Circuit(...)` a unified electrical netlist resolved with the exact same union-find connectivity algorithm as C++ `NetlistGenerator`. For port impedance queries ($Z(a, b)$), optionally ignore independent sources directly across `(a, b)` so users get the load/input impedance rather than a shorted `0 Ω`.
   - **LaTeX / CircuiTikZ Export**: Generate exact-coordinate `\begin{circuitikz}...\end{circuitikz}` directly from Qucs-SE schematic coordinates, wires, junction dots, net labels, and `.sym.json` `circuitikz.element` metadata. This preserves the user's schematic layout 1:1 and works even when `lcapy` is not installed.
   - **Live SVG Preview**: Compile LaTeX math and CircuiTikZ snippets via the DVI pipeline (`latex` / `pdflatex -output-format=dvi` + `dvisvgm --no-fonts -n`) — avoiding Ghostscript PDF incompatibilities — and render crisply in Qt via optional `Qt6::Svg` (`QSvgRenderer`).

3. **Phased Delivery (4A → 4B) with Native Lightweight Qt Notebook**:
   - **Phase 4A**: Companion `qucsse_py` package, `PythonBridge`, Preferences interpreter configuration, and in-app `Lcapy & Symbolic` dock.
   - **Phase 4B**: Native lightweight Qt `.ipynb` Notebook / Console dock executing against the same persistent `PythonBridge` worker (no `Qt6WebEngineWidgets`, no JupyterLab web server), reading/saving standard `.ipynb` JSON with inline text, LaTeX SVG, and matplotlib PNG outputs.

## Consequences

- **Positive**:
  - Works seamlessly with any user `.venv`/Conda environment and Python 3.10–3.14 without ABI lock-in.
  - Zero new mandatory C++ dependencies; both `linux-kf6` and `portable-qt6` presets stay lean and MIT-clean.
  - CircuiTikZ export matches the user's schematic geometry reliably and works offline without `lcapy`.
  - The persistent `WorkerServer` namespace lays the exact foundation needed for Phase 4B's native `.ipynb` notebook cells.
- **Negative**:
  - LaTeX SVG preview requires local `latex`/`pdflatex` and `dvisvgm` binaries (gracefully degraded to LaTeX text output when absent).
  - First `lcapy` import incurs SymPy startup latency (~1–2s), amortized across subsequent queries by keeping the worker alive.
