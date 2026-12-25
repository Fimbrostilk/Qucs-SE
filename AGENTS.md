# Qucs-SE — Agent & Developer Context Guide

**Qucs-SE** (*Qucs-S Evolution*) is a clean-room, modern C++20 / Qt 6 electronic circuit schematic capture, SPICE simulation, and scientific analysis environment inspired by Xschem's transparency and Qucs-S's usability.

## Core Design Principles

1. **NGSpice-first, Xschem-style transparency**: Plain-text, Git-friendly schematic files; explicit SPICE templates and directives; live, editable netlists.
2. **Multi-SPICE extensibility**: All simulators sit behind `ISimulatorBackend`.
3. **Native OS & KDE integration without sacrificing portability**: Deep KDE Frameworks 6 support (`KTextEditor`/Kate, `KIO`/`KDirOperator`/Dolphin) behind internal interfaces with pure Qt 6 fallbacks (`-DQUCSSE_ENABLE_KF6=OFF`).
4. **CircuiTikZ-faithful + custom symbols**: Theme-aware vector symbol definitions with explicit CircuiTikZ/Lcapy mappings.
5. **Native Python ecosystem bridge**: Decoupled worker/package for **Lcapy** (LaTeX export & symbolic analysis) and **Jupyter Notebooks**.
6. **Permissive licensing & clean-room rule**: Qucs-SE is licensed under **MIT**.
   - **NEVER** copy-paste source code from legacy `Qucs` or `Qucs-S` (GPLv2).
   - **NEVER** link GPL-only libraries directly into core targets (prefer LGPL/BSD/MIT libraries such as Qt 6 LGPL, KF6 LGPL, Qwt LGPL, NGSpice BSD, or custom code).

## Repository Layout

```text
Qucs-SE/
├── AGENTS.md                 # This file (always keep concise & current)
├── CMakeLists.txt            # Root modular CMake configuration
├── CMakePresets.json         # Standard build presets (linux-kf6, portable-qt6)
├── assets/                   # App icons and README screenshots
├── docs/
│   ├── architecture.md       # Module graph & dependency rules
│   ├── roadmap.md            # Phased vertical slices
│   ├── adr/                  # Architecture Decision Records
│   └── spec/                 # Subsystem specifications
├── examples/                 # Starter circuits & bilingual interactive tutorials (en/, es/)
├── src/
│   ├── core/                 # Pure domain model (NO QtWidgets, NO KF6)
│   ├── simulation/           # Simulator interfaces & NGSpice/Xyce/SpiceOpus/Lcapy registry (NO QtWidgets)
│   ├── schematic/            # Qt GraphicsView schematic canvas, appearance & tools
│   ├── plotting/             # Waveform viewer, math expressions & calculation tables
│   ├── integrations/         # Optional KF6 (Kate/KIO) + fallbacks + Python/Lcapy/TeX bridge
│   └── app/                  # MainWindow, docks, KDE-style preferences, dialogs, entry point
├── symbols/                  # CircuiTikZ-style symbol library (.sym.json)
├── translations/             # Qt Linguist localization files (.ts + compiled .qm bundled via app.qrc)
├── tools/                    # Authoring utilities (CircuiTikZ extractor, tutorial generator)
├── python/                   # Companion Python package (Lcapy / Jupyter / TeX renderer)
└── tests/                    # Automated unit tests (CTest + Qt6::Test + Python unittest)
```

## Strict Dependency Boundaries

- `qucsse_core` -> `Qt6::Core` only. **Forbidden**: `Qt6::Widgets`, `Qt6::Gui`, `KF6::*`.
- `qucsse_simulation` -> `qucsse_core`, `Qt6::Core`. **Forbidden**: `Qt6::Widgets`, `KF6::*`.
- `qucsse_schematic` -> `qucsse_core`, `Qt6::Widgets`.
- `qucsse_plotting` -> `qucsse_core`, `qucsse_simulation`, `Qt6::Widgets`.
- `qucsse_integrations` -> `qucsse_core`, `Qt6::Widgets`, and *optionally* `KF6::TextEditor`, `KF6::KIOFileWidgets`, `KF6::KIOGui` (only inside `#ifdef QUCSSE_HAVE_KF6`).
- `qucs-se` (app) -> orchestrates all modules; never directly includes `KTextEditor` or `KIO` headers outside `integrations/`.

## Build & Test Commands

```bash
# Linux with KDE Frameworks 6 (Kate + KIO/Dolphin integration)
cmake --preset linux-kf6
cmake --build --preset linux-kf6 -j
ctest --preset linux-kf6 --output-on-failure

# Portable Qt 6-only build (no KF6 dependency)
cmake --preset portable-qt6
cmake --build --preset portable-qt6 -j
ctest --preset portable-qt6 --output-on-failure
```

## Working Rules for Changes

- Keep both `linux-kf6` and `portable-qt6` presets compiling with zero warnings and passing `ctest` (plus Python unit tests when touching `python/`).
- Preserve Qt 6.8+ compatibility for CI (e.g., use `QJsonObject::constBegin()`/`constEnd()` instead of `cbegin()`/`cend()`, and `QByteArrayView` for `QCryptographicHash::addData`).
- Escape literal ampersands as `&&` in Qt widgets/actions that interpret mnemonics (`QCheckBox`, `QPushButton`, `QGroupBox`, `QAction`, `QTabWidget`).
- Keep `translations/qucs-se_es.ts` and compiled `translations/qucs-se_es.qm` in sync (`lupdate` + `lrelease`) whenever user-facing `tr()` strings change (CI embeds `.qm` via `app.qrc` without `qt6-tools`).
- Follow `.clang-format` (C++20, 4-space indent, `qucsse::` namespace).
- Any architectural change must add or update an ADR in `docs/adr/` in the same commit.
- Write subsystem specs in `docs/spec/` before implementing major features.
- Prefer OS theme colors (`QPalette`) and system icons (`QIcon::fromTheme`) over hardcoded styles.
