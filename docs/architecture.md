# Qucs-SE Architecture

Qucs-SE is organized as a set of loosely coupled CMake library targets with strict, one-way dependencies so the application stays maintainable, testable, and portable as it grows.

## Module Dependency Graph

```mermaid
flowchart TD
    app["app (qucs-se executable)"]
    schematic["schematic (QGraphicsView canvas & tools)"]
    plotting["plotting (waveforms & expressions)"]
    integrations["integrations (Editor, FileBrowser, Python bridge)"]
    simulation["simulation (ISimulatorBackend, NGSpice)"]
    core["core (Domain model, graph, netlist, serialization)"]
    kf6["Optional KF6 (TextEditor, KIO)"]
    qtcore["Qt6::Core"]
    qtwidgets["Qt6::Widgets"]

    app --> schematic
    app --> plotting
    app --> integrations
    app --> simulation
    app --> core

    schematic --> plotting
    schematic --> simulation
    schematic --> core
    schematic --> qtwidgets

    plotting --> simulation
    plotting --> core
    plotting --> qtwidgets

    integrations --> core
    integrations --> qtwidgets
    integrations -. "when QUCSSE_ENABLE_KF6=ON" .-> kf6

    simulation --> core
    simulation --> qtcore

    core --> qtcore
```

## Module Responsibilities

| Module | Target | Responsibility | Forbidden Dependencies |
| --- | --- | --- | --- |
| `src/core` | `qucsse_core` | Circuit model, symbols, netlist generation, plain-text serialization, project metadata | `Qt6::Widgets`, `Qt6::Gui`, `KF6::*` |
| `src/simulation` | `qucsse_simulation` | `ISimulatorBackend`, NGSpice discovery/execution, `.raw` waveform parsing, future SPICE backends | `Qt6::Widgets`, `KF6::*` |
| `src/schematic` | `qucsse_schematic` | Interactive schematic canvas (`QGraphicsView`), grid, pan/zoom, wiring, undo/redo, theme-aware symbol rendering | `KF6::*` |
| `src/plotting` | `qucsse_plotting` | Engineering plots, logarithmic axes, cursors, math expressions, customizable styling | `KF6::*` |
| `src/integrations` | `qucsse_integrations` | Abstract host interfaces (`ITextEditorHost`, `IFileBrowserHost`, `PythonBridge`, `CodeCellEditor`) with KF6 and portable Qt 6 Kate-style implementations | — |
| `src/app` | `qucs-se` | `MainWindow`, docking layout, menus, toolbars, settings, coordination between modules | Direct `KTextEditor`/`KIO` headers |

## Design Invariants

1. **Headless-testable core**: Every circuit operation, netlist export, and simulation parser must run without a GUI or display server.
2. **Interface-isolated platform features**: KDE Frameworks 6 (`KTextEditor`, `KDirOperator`, `KIO`) are compiled conditionally and hidden behind factory functions in `qucsse_integrations`.
3. **Theme-first UI**: Avoid hardcoded light/dark colors. Canvas grids, wires, symbols, and plots derive their default colors from `QPalette` while allowing user overrides.
4. **Decoupled Python ecosystem**: Lcapy and Jupyter integrations run via an out-of-process worker / companion Python package (`python/`) rather than linking `libpython` directly into the C++ binary.
