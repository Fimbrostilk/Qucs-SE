<p align="center">
  <img src="assets/icons/qucs-se.svg" alt="Qucs-SE Icon" width="128" height="128">
</p>

# Qucs-SE

**Qucs-SE** (*Qucs-S Evolution*) is a modern, clean-room electronic circuit design, SPICE simulation, and symbolic analysis studio written in **C++20** and **Qt 6**.

## Vision & Goals

- **NGSpice-first & transparent**: Xschem-inspired clarity with plain-text schematics, explicit SPICE templates/directives, and live netlist editing.
- **Multi-SPICE ready**: Extensible simulator backend architecture to support additional SPICE engines beyond NGSpice.
- **Native OS & KDE desktop integration**:
  - Respects OS palettes and icon themes (light/dark out of the box).
  - Embedded **Kate** (`KF6::TextEditor`) for netlists, models, scripts, and LaTeX.
  - Native **Dolphin / KIO** (`KF6::KIO`) file browser and system file-manager integration.
- **Cross-platform**: Modular build with `-DQUCSSE_ENABLE_KF6=OFF` falls back cleanly to pure Qt 6 components on Windows, macOS, and minimal Linux environments.
- **CircuiTikZ-style & custom symbols**: Theme-aware vector symbols aligned with CircuiTikZ, plus custom symbol authoring.
- **Lcapy & Jupyter Notebooks**: Native Python bridge for LaTeX/CircuiTikZ diagram export, symbolic circuit analysis, and interactive notebooks.
- **Modern customizable plotting**: High-performance, customizable engineering plots (Bode, transient, cursors, math expressions).
- **Permissive MIT license**: Free to use, study, modify, and integrate anywhere.

## Project Status

**Qucs-SE v0.1.0 (Pre-Release)** — Multi-engine schematic capture & simulation studio featuring 1:1 CircuiTikZ vector symbols, NGSpice simulation with interactive multi-pane plotting & on-canvas result tables, native Lcapy symbolic analysis & `draw()`/`s_model()` diagram rendering, embedded Kate + KIO/Dolphin integration (with portable Qt 6 fallbacks), custom Symbol Editor, and multi-tab schematics.

See [`docs/roadmap.md`](docs/roadmap.md) and [`docs/architecture.md`](docs/architecture.md) for details.

## Building

### Prerequisites

- C++20 compiler (GCC 12+, Clang 15+, or MSVC 2022+)
- CMake 3.24+
- Qt 6 (Core, Widgets, Test)
- *(Optional, recommended on Linux/KDE)* KDE Frameworks 6: `KF6TextEditor`, `KF6KIO`
- *(Optional, runtime)* `ngspice`

### Build with KDE Frameworks 6 (Linux)

```bash
cmake --preset linux-kf6
cmake --build --preset linux-kf6 -j
ctest --preset linux-kf6 --output-on-failure
./build/linux-kf6/src/app/qucs-se
```

### Build Portable (Qt 6 only, no KF6)

```bash
cmake --preset portable-qt6
cmake --build --preset portable-qt6 -j
ctest --preset portable-qt6 --output-on-failure
./build/portable-qt6/src/app/qucs-se
```

## License

Licensed under the [MIT License](LICENSE).
