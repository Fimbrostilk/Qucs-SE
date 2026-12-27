# Subsystem Specification: Native Qt Jupyter Notebooks (Phase 4B)

## 1. Overview

Qucs-SE embeds a **native, lightweight Qt 6 Jupyter Notebook (`.ipynb`) environment** with zero Chromium / `Qt6WebEngineWidgets` dependency (`ADR-0008`, `ADR-0014`). Notebooks follow standard **nbformat v4.5** JSON (100% interoperable with JupyterLab, VS Code, and GitHub) and connect bidirectionally to Qucs-SE's active schematic, NGSpice simulator, and Lcapy symbolic engine.

## 2. Core Data Model (`qucsse_core` — `Qt6::Core` only)

- `NotebookOutput`: Represents standard Jupyter outputs:
  - `stream` (`stdout`, `stderr`)
  - `display_data` & `execute_result` (MIME bundle: `text/plain`, `text/html`, `text/latex`, `image/png`, `image/svg+xml`, `application/json`)
  - `error` (`ename`, `evalue`, `traceback`)
- `NotebookCell`: `id`, `cellType` (`Code`, `Markdown`, `Raw`), `source`, `executionCount`, `outputs`, `metadata`.
- `NotebookDocument`: `cells`, `metadata` (kernelspec, language_info), `nbformat` (`4`), `nbformatMinor` (`5`).
- `NotebookSerializer`: Lossless nbformat v4 JSON reader/writer with optional `stripOutputs` flag (Git-friendly save mode).
- `SchematicDocument::notebookPath`: Optional relative path linking a companion `.ipynb` notebook to a `.qse.json` schematic (also auto-discovered when `<circuit_stem>.ipynb` exists alongside `<circuit>.qse.json`).

## 3. Execution Kernel & Bidirectional Python Circuit API (`python/qucsse_py`)

### Milestone 1: Built-in Persistent `qucsse_py` Kernel
Executes inside the existing out-of-process `qucsse_py.worker` process with streaming JSON-RPC events:
- **RPC Methods**:
  - `exec_cell`: Runs cell source with IPython-style last-expression evaluation, live streaming `stdout`/`stderr` notifications (`{"event": "stream", ...}`), Matplotlib Agg auto-capture (`image/png`), SymPy/Lcapy `_repr_latex_` + DVI→SVG rendering, pandas `_repr_html_`, and structured tracebacks.
  - `reset_kernel`: Clears the persistent namespace and resets execution count.
  - `sync_context`: Updates injected circuit context (`schematic`, `symbol_paths`, `raw_path`, `ngspice_path`, `fg_hex`).
- **Pre-Injected Globals**:
  - `sch`: Live `qucsse_py.Schematic` view of the active schematic.
  - `sim`: Latest NGSpice `SimDatasetProxy` (`sim.ac['v(out)']`, `sim.tran['v(out)']`, `sim.freq`, `sim.time`, `sim.measurements`; NumPy arrays when `numpy` is installed).
  - `cct` / `cct_sym`: Lazy-loaded Lcapy circuits (numeric/exact and symbolic) — zero startup cost unless accessed.
  - `run_sim(overrides=None, directives=None, raw_path=None)`: Headless NGSpice execution on a cloned, modified schematic (ideal for parametric sweeps, Monte Carlo, and `scipy.optimize`) without mutating the user's canvas.
  - `set_param(designator, value, param='value')`: Queues live component edits on the active schematic, applied atomically in C++ as a single undoable `QUndoStack` macro (`Ctrl+Z` reverts the entire cell).
  - `push_display(title, expr_or_text, latex=None)` / `push_table(title, rows)` / `push_plot(title, x, ys, ...)`: Pushes rich results, tables, or plots directly onto the active schematic canvas.
  - `display(obj)` / `show(label, expr)`: Emits rich MIME outputs inside the cell.

### Milestone 2: Optional `ipykernel` (ZMQ) Backend & Canvas Plot Push
- `python/qucsse_py/jupyter_adapter.py`: Discovers installed Python kernelspecs via `jupyter_client.kernelspec.KernelSpecManager` (`list_kernels`), switches seamlessly via `set_kernel_mode`, forwards IOPub streaming/rich outputs, supports true SIGINT `interrupt_kernel` without losing kernel memory, and bootstraps `sch`, `sim`, `cct`, `cct_sym`, `run_sim()`, `set_param()`, `push_display()`, `push_table()`, `push_plot()`, and `show()` inside external `ipykernel` sessions.
- `push_plot()`: Accepts either a Matplotlib `Figure` (or current `plt.gcf()`) or pure-Python `(x, series)` arrays, generating a crisp vector SVG cached directly inside `.qse.json` on the active schematic canvas.
- Toolbar Kernel Selector, Export to `# %%` Python script (`.py`), Move Cell Down, and output image Copy/Save context menu.

## 4. Native Qt 6 Notebook UI (`src/integrations` + `src/app`)

- **Hosting Modes**:
  - **Central Tabs**: Open `.ipynb` files directly alongside `.qse.json` schematic tabs.
  - **Side-by-Side Dock**: Dedicated `Notebook` `ToolDockWidget` (dockable or popped out to its own window) linked dynamically to the active schematic tab.
- **Per-Cell Editors**:
  - Lightweight `CodeCellEditor` (in `qucsse_integrations`) reusing `FallbackSyntaxHighlightService` (Python / Markdown / LaTeX), line numbers, auto-indentation, contextual autocomplete, optional VI input mode, and automatic height sizing.
  - **"Open in Full Editor"** button per cell to edit long cells in full `ITextEditorHost` (KDE Kate or full Qt 6 Kate-style editor) with live sync back.
  - Markdown cells toggle between source edit and rich rendered Markdown + LaTeX SVG preview.
- **Keyboard Ergonomics**:
  - `Shift+Enter` (run & advance), `Ctrl+Enter` (run in place), `Alt+Enter` (run & insert below).
  - Command mode shortcuts (`A`, `B`, `M`, `Y`, `DD`, `Enter`) cleanly harmonized with VI mode (`Esc` exits VI Insert to VI Normal first, second `Esc` enters Notebook Command mode).
- **Controls**:
  - Run Cell, Run All, Interrupt, Restart Kernel, Clear Outputs, `Git-friendly (strip outputs)` toggle, and 1-click **Open / Create Circuit Notebook** action.
