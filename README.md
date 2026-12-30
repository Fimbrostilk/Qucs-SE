## Note:
I love Qucs-S; this project is just a hobby to experiment with what Qucs-S would be like with major changes.

<p align="center">
  <img src="assets/icons/qucs-se.svg" alt="Qucs-SE Icon" width="128" height="128">
</p>

<h1 align="center">Qucs-SE</h1>

<p align="center">
  <strong>Qucs-SE</strong> (<em>Qucs-S Evolution</em>) is a modern, clean-room electronic circuit schematic capture, SPICE simulation, and symbolic analysis studio written in <strong>C++20</strong> and <strong>Qt 6</strong>.
</p>

<p align="center">
  <img src="assets/screenshots/hero-ngspice.png" alt="Qucs-SE NGSpice Schematic, Kate Editor, TeX Notes & Embedded Plot" width="100%">
</p>

## Vision & Goals

- **NGSpice-first, KISS & transparent**: Xschem-inspired clarity with plain-text `.qse.json` schematics, 100% transparent `.control ... .endc` execution (zero hidden command injection, auto-loading any `write <file>` `.raw` outputs), minimalist `SPICE Code Block` / `Lcapy Script` + resizable `Results Display` blocks, and live netlist editing.
- **Unified multi-engine simulation**: Switch seamlessly between **NGSpice**, **Lcapy (Symbolic)**, **Xyce**, and **SpiceOpus** — palettes, editors, and dynamic output panels adapt automatically to the active engine.
- **Unified resizable `Results Display` & offline TeX blocks**:
  - Single resizable **`Results Display`** card supporting `Raw Simulator Output` (with optional substring filter), `Variables & .meas`, and `Lcapy show()` / `draw()` — refreshing automatically on every `F5`.
  - Built-in **TeX** blocks (with embedded **Kate** / Qt 6 LaTeX editor + optional custom preamble in *Advanced Mode*) embed compressed, theme-adaptive vector SVGs inside `.qse.json` so tutorials and notes remain readable offline without TeX Live or MiKTeX.
- **Themes, unified typography & KDE desktop integration**:
  - Built-in **12-theme engine** defaulting to **KDE Plasma Breeze Dark**, plus *Breeze Light*, *System (Native OS)*, *Catppuccin Mocha/Latte*, *Nord*, *Dracula*, *Gruvbox Dark*, *Tokyo Night*, *One Dark*, and *Solarized Dark/Light* — with live preview in *Preferences → Appearance* and per-element schematic color customization.
  - **Unified global font** configurable from *Preferences → Appearance* (defaulting to **0xProto** / **0xProto Nerd Font** across the entire UI, editors, schematic labels, symbol icons, plots, and dynamic font-glyph UI icons).
  - **Built-in Kate-style Qt 6 Code Editor** on Windows, macOS, and portable Linux: multi-language syntax highlighting (**SPICE**, **Python/Lcapy**, **LaTeX/CircuiTikZ**, **Markdown**), line numbers, matching brackets, auto-indent, `Ctrl+/` comments, contextual autocompletion (`Ctrl+Space`), inline **Find & Replace** (`Ctrl+F`/`Ctrl+H`), **Go to Line** (`Ctrl+G`), full **VI Input Mode**, and editor settings.
  - Optional native **KDE Kate** (`KF6::TextEditor`, available on Linux and Windows MSYS2 UCRT64 with a runtime engine selector in *Preferences → Editor*) and **Dolphin / KIO** (`KF6::KIO`) on Linux.
- **Cross-platform & bilingual**: Modular build with `-DQUCSSE_ENABLE_KF6=OFF` runs purely on Qt 6 on Windows, macOS, and Linux, while `-DQUCSSE_ENABLE_KF6=ON` enables `KF6::TextEditor` independently of `KF6::KIO` on Windows MSYS2. Full **English** and **Español** interface translations built in.
- **1:1 CircuiTikZ & custom symbols**: Theme-aware vector symbols aligned 1:1 with CircuiTikZ, plus a built-in **Symbol Editor** and SPICE `.subckt` import wizard.
- **100% Manual Qucs-S-style plotting**: On-demand empty plots (`Cartesian`, `Polar`, `Smith`, `FFT`), stacked multi-pane figures with **independent per-pane `Source`, X axis (`X Axis`, `X Label`, `X Range`, `Log X`), and zoom/pan**, persistent draggable **`PlotMarker`** callouts (editable both in Plot Workspace and directly on embedded schematic plots with Undo/Redo), cursors (`C1`/`C2`), optional `Stats` strip, and SVG/PDF/PNG/CSV export.
- **Native Jupyter Notebooks (`.ipynb`)**: Built-in Qt 6 notebook tabs and side-by-side companion dock (no WebEngine / no external JupyterLab server) running against Qucs-SE's persistent `qucsse_py` kernel or any installed Jupyter `ipykernel` (ZMQ) — featuring live `sch` / `sim` / lazy `cct` / `cct_sym`, `get_param()`, atomic undoable `set_param()`, headless `run_sim()`, `push_display()` / `push_table()` / `push_plot()`, streaming output, LaTeX SVG rendering, and Git-clean `.ipynb` export.
- **Permissive MIT license**: Free to use, study, modify, and integrate anywhere.

## Screenshots

### Lcapy Symbolic Analysis & Live Circuit Diagrams (`s_model()`, `show()`, `draw()`)
<p align="center">
  <img src="assets/screenshots/lcapy-symbolic.png" alt="Qucs-SE Lcapy Symbolic Analysis, Live s-Domain Model & Python Variables" width="100%">
</p>

### Interactive Plot Workspace, Independent Stacked Panes & Persistent Markers
<p align="center">
  <img src="assets/screenshots/plot-workspace.png" alt="Qucs-SE Plot Workspace with Multi-Pane Waveforms and Persistent Markers" width="100%">
</p>

### KDE-Style Preferences, CircuiTikZ Export & Embedded Kate TeX Editor
<table>
  <tr>
    <td width="50%" valign="top">
      <img src="assets/screenshots/preferences-appearance.png" alt="KDE-Style Preferences and Schematic Appearance Preview" width="100%">
      <p align="center"><em>Configure dialog with live schematic preview, color presets, and simulator/tool path overrides.</em></p>
    </td>
    <td width="50%" valign="top">
      <img src="assets/screenshots/circuitikz-export.png" alt="Exact-Coordinate LaTeX / CircuiTikZ Export with SVG Preview" width="100%">
      <p align="center"><em>Exact-coordinate LaTeX / CircuiTikZ export with live SVG preview.</em></p>
    </td>
  </tr>
  <tr>
    <td colspan="2" align="center">
      <img src="assets/screenshots/tex-editor.png" alt="TeX Block Dialog with Kate in Advanced Mode (Custom Preamble + Body)" width="72%">
      <p align="center"><em>TeX block editor powered by embedded Kate (LaTeX highlighting, VI mode, and optional Advanced Mode preamble).</em></p>
    </td>
  </tr>
</table>

## Built-in Interactive Tutorials (`examples/tutorials/`)

Qucs-SE ships with **5 progressive, bilingual (`Español` & `English`) tutorials** ready to open directly from **`File → Examples & Tutorials`** or **`Help → Tutorials & Examples`** (each opens as a clean editable copy). All `TeX` notes and Lcapy results include precompiled, theme-adaptive SVGs, so the tutorials are readable immediately even on fresh machines without TeX Live, MiKTeX, or Python installed:

| # | Tutorial | Engine | Topics Covered |
| --- | --- | --- | --- |
| 01 | **Welcome & Initial Setup** (`01_welcome_setup.qse.json`) | NGSpice | KISS palette, shortcuts (`W`, `G`, `L`, `R`, `M`, `K`, `P`, `F5`), configuring NGSpice, Python/Lcapy & LaTeX in *Preferences → Simulators*, voltage divider `.op` + `Results Display` |
| 02 | **RC Low-Pass Filter** (`02_ngspice_rc_filter.qse.json`) | NGSpice | `.tran` & `.ac` directives, embedded stacked Transient+AC plot with independent X axes & draggable `fc (-3 dB)` marker, manual `Plot Workspace`, and `Probe (P)` |
| 03 | **Calculations & Complex Impedance** (`03_ngspice_impedance_calc.qse.json`) | NGSpice | Shunt-resistor AC impedance via transparent NGSpice `.control` (`ac`/`let`/`print`/`write`/`tran`) + resizable `Results Display` (`Variables & .meas` and `Raw Output`) |
| 04 | **Symbolic Impedance & Diagrams** (`04_lcapy_impedance_diagrams.qse.json`) | Lcapy | Series RLC branch with `cct` vs `cct_sym`, `show()`, `draw('s-Domain Model', cct_sym.s_model())`, resizable `Results Display` cards, and `Python Variables` |
| 05 | **Transfer Function H(s) & Thevenin** (`05_lcapy_transfer_thevenin.qse.json`) | Lcapy | Exact rational fractions (`{1/8}`), symbolic `transfer()`, `eval_at(..., omega=4)` (exact/rect/polar/dB), and `thevenin().draw()` |

Files live in [`examples/tutorials/en/`](examples/tutorials/en/) and [`examples/tutorials/es/`](examples/tutorials/es/), alongside starter Jupyter notebooks in [`examples/notebooks/`](examples/notebooks/) and the default RLC starter circuit [`examples/circuit.qse.json`](examples/circuit.qse.json).

## Project Status

**Qucs-SE v0.4.0** — Clean-room, KISS-focused multi-engine schematic capture, SPICE simulation, symbolic analysis, and native `.ipynb` notebook studio featuring a built-in **Kate-style Qt 6 code editor** (multi-language syntax highlighting, VI mode, Find/Replace, autocompletion, and optional native `KF6::TextEditor` on Linux & Windows MSYS2), **12 UI themes** defaulting to **KDE Plasma Breeze Dark**, unified global **0xProto** typography & optically centered dynamic font-glyph icons, 1:1 CircuiTikZ vector symbols, transparent NGSpice `.control` execution with unified resizable **`Results Display`** cards (`Raw Output` / `Variables & .meas` / `Lcapy`), **100% manual Qucs-S-style `Plot Workspace`** with per-pane independent `Source`/X-axis & persistent draggable markers, native Lcapy symbolic analysis, offline-cached `TeX` blocks, native Qt `.ipynb` Jupyter Notebooks (`qucsse_py` + `ipykernel`), KDE-style Preferences, full **English & Spanish** localization, bundled bilingual tutorials, custom Symbol Editor, and multi-tab schematics.

See [`docs/roadmap.md`](docs/roadmap.md) and [`docs/architecture.md`](docs/architecture.md) for details.

## Building

### Prerequisites

- C++20 compiler (GCC 12+, Clang 15+, or MSVC 2022+)
- CMake 3.24+
- Qt 6 (Core, Widgets, Test; optional `Qt6::Svg` for vector SVG rendering)
- *(Optional, recommended on Linux/KDE)* KDE Frameworks 6: `KF6TextEditor`, `KF6KIO`
- *(Optional, runtime)* `ngspice`, Python 3 (`lcapy`, `sympy`), and TeX Live / MiKTeX (`latex` + `dvisvgm`)

### Build with KDE Frameworks 6 (Linux)

```bash
cmake --preset linux-kf6
cmake --build --preset linux-kf6 -j
ctest --preset linux-kf6 --output-on-failure
./build/linux-kf6/src/app/qucs-se
```

### Build Portable (Qt 6 only, no KF6 — Windows / macOS / Linux)

```bash
cmake --preset portable-qt6
cmake --build --preset portable-qt6 -j
ctest --preset portable-qt6 --output-on-failure
./build/portable-qt6/src/app/qucs-se
```

### Build on Windows (MSYS2 UCRT64 with optional KDE Kate `KF6::TextEditor`)

```powershell
cmake -S . -B build/win-ucrt64-kf6 -G Ninja -DCMAKE_BUILD_TYPE=Release -DQUCSSE_ENABLE_KF6=ON
cmake --build build/win-ucrt64-kf6 -j
ctest --test-dir build/win-ucrt64-kf6 --output-on-failure
```

## AI-Assisted Development

Qucs-SE is a clean-room project developed with the assistance of AI coding tools — primarily **Gemini Neon (High)** — used to accelerate architecture, C++/Qt implementation, Python/Lcapy integration, bilingual tutorials, and automated testing under human direction and review.

## License

Licensed under the [MIT License](LICENSE).
