# Qucs-SE — Agent & Developer Context Guide

**Qucs-SE** (*Qucs-S Evolution*) is a clean-room, modern C++20 / Qt 6 electronic circuit schematic capture, SPICE simulation, and scientific analysis environment inspired by Xschem's transparency and Qucs-S's usability.

## Core Design Principles

1. **NGSpice-first, Xschem-style transparency**: Plain-text, Git-friendly schematic files; explicit SPICE templates and directives; live, editable netlists.
2. **Multi-SPICE extensibility**: All simulators sit behind `ISimulatorBackend`.
3. **Native OS & KDE integration without sacrificing portability**: Modular KDE Frameworks 6 support (`KF6::TextEditor`/Kate and `KF6::KIO`/Dolphin decoupled via `QUCSSE_HAVE_KF6_TEXTEDITOR` and `QUCSSE_HAVE_KF6_KIO`) paired with a full-featured pure-Qt 6 Kate-style code editor (multi-language syntax highlighting, VI mode, Find/Replace, autocompletion) and native file browser fallback (`-DQUCSSE_ENABLE_KF6=OFF`).
4. **Cohesive theming & unified typography**: Built-in `AppTheme` engine (`src/app/src/app_theme.*`) defaulting to **KDE Plasma Breeze Dark** + 11 additional themes, global user-selectable font defaulting to **0xProto** (`0xProto Nerd Font` when installed) across UI, editors, schematics, plots, and dynamic font-glyph icons.
5. **CircuiTikZ-faithful + custom symbols**: Theme-aware vector symbol definitions with explicit CircuiTikZ/Lcapy mappings.
6. **Native Python ecosystem bridge**: Decoupled worker/package for **Lcapy** (LaTeX export & symbolic analysis) and **Jupyter Notebooks**.
7. **Permissive licensing & clean-room rule**: Qucs-SE is licensed under **MIT**.
   - **NEVER** copy-paste source code from legacy `Qucs` or `Qucs-S` (GPLv2).
   - **NEVER** link GPL-only libraries directly into core targets (prefer LGPL/BSD/MIT libraries such as Qt 6 LGPL, KF6 LGPL, Qwt LGPL, NGSpice BSD, or custom code).

## Repository Layout

```text
Qucs-SE/
├── AGENTS.md                 # This file (always keep concise & current)
├── CMakeLists.txt            # Root modular CMake configuration (v0.4.0-dev)
├── CMakePresets.json         # Standard build presets (linux-kf6, portable-qt6, win-ucrt64-kf6)
├── assets/                   # App icons and README screenshots
├── docs/
│   ├── architecture.md       # Module graph & dependency rules
│   ├── roadmap.md            # Phased vertical slices
│   ├── adr/                  # Architecture Decision Records (0001–0015)
│   └── spec/                 # Subsystem specifications
├── examples/                 # Starter circuits, bilingual tutorials (en/, es/) & notebooks (.ipynb)
├── src/
│   ├── core/                 # Pure domain model (NO QtWidgets, NO KF6)
│   ├── simulation/           # Simulator interfaces & NGSpice/Xyce/SpiceOpus/Lcapy registry (NO QtWidgets)
│   ├── schematic/            # Qt GraphicsView schematic canvas, appearance & tools
│   ├── plotting/             # Manual waveform viewer, persistent markers & math expressions
│   ├── integrations/         # Optional KF6 (Kate/KIO) + Kate-style Qt 6 editor + Python/Lcapy/TeX bridge
│   └── app/                  # MainWindow, AppTheme, docks, KDE-style preferences, dialogs, entry point
├── symbols/                  # CircuiTikZ-style symbol library (.sym.json)
├── translations/             # Qt Linguist localization files (.ts + compiled .qm bundled via app.qrc)
├── tools/                    # Authoring utilities (CircuiTikZ extractor, tutorial generator)
├── python/                   # Companion Python package (Lcapy / Jupyter / TeX renderer)
└── tests/                    # Automated unit tests (CTest + Qt6::Test + Python unittest)
```

## Strict Dependency Boundaries

- `qucsse_core` -> `Qt6::Core` only. **Forbidden**: `Qt6::Widgets`, `Qt6::Gui`, `KF6::*`.
- `qucsse_simulation` -> `qucsse_core`, `Qt6::Core`. **Forbidden**: `Qt6::Widgets`, `KF6::*`.
- `qucsse_schematic` -> `qucsse_core`, `qucsse_simulation`, `qucsse_plotting`, `Qt6::Widgets` (and optionally `Qt6::Svg`).
- `qucsse_plotting` -> `qucsse_core`, `qucsse_simulation`, `Qt6::Widgets`.
- `qucsse_integrations` -> `qucsse_core`, `Qt6::Widgets`, and *optionally* `KF6::TextEditor` + `KF6::SyntaxHighlighting` (only inside `#ifdef QUCSSE_HAVE_KF6_TEXTEDITOR`) and `KF6::KIOFileWidgets` + `KF6::KIOGui` (only inside `#ifdef QUCSSE_HAVE_KF6_KIO`).
- `qucs-se` (app) -> orchestrates all modules; never directly includes `KTextEditor` or `KIO` headers outside `integrations/`.

## Build & Test Commands

```bash
# Linux with KDE Frameworks 6 (Kate + KIO/Dolphin integration)
cmake --preset linux-kf6
cmake --build --preset linux-kf6 -j
ctest --preset linux-kf6 --output-on-failure

# Portable Qt 6-only build (Windows / macOS / Linux, no KF6 dependency)
cmake --preset portable-qt6
cmake --build --preset portable-qt6 -j
ctest --preset portable-qt6 --output-on-failure

# Windows MSYS2 UCRT64 with optional KDE Kate (KF6::TextEditor, native file browser)
cmake -S . -B build/win-ucrt64-kf6 -G Ninja -DCMAKE_BUILD_TYPE=Release -DQUCSSE_ENABLE_KF6=ON
cmake --build build/win-ucrt64-kf6 -j
ctest --test-dir build/win-ucrt64-kf6 --output-on-failure
```

## Working Rules for Changes

- Keep `linux-kf6`, `portable-qt6`, and Windows builds (MSVC + MSYS2 UCRT64) compiling with zero warnings and passing `ctest` (plus Python unit tests when touching `python/`).
- Preserve Qt 6.8+ compatibility for CI (e.g., use `QJsonObject::constBegin()`/`constEnd()` instead of `cbegin()`/`cend()`, `QByteArrayView` for `QCryptographicHash::addData`, and `#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)` guards for Qt 6.8+ APIs like `QStyleHints::setColorScheme`).
- Never hardcode `QFontDatabase::systemFont(QFontDatabase::FixedFont)` or fixed font families in widgets/renderers — inherit `QApplication::font()` so the user's configured global font applies uniformly everywhere.
- Use `AppTheme::icon()` in `src/app/` (and `qucsse_icon_name` property for widgets in `plotting`/`integrations`) so icons render dynamically with the active theme and font across Windows, macOS, and Linux.
- Escape literal ampersands as `&&` in Qt widgets/actions that interpret mnemonics (`QCheckBox`, `QPushButton`, `QGroupBox`, `QAction`, `QTabWidget`).
- Keep `translations/qucs-se_es.ts` and compiled `translations/qucs-se_es.qm` in sync (`lupdate` + `lrelease`) whenever user-facing `tr()` strings change (CI embeds `.qm` via `app.qrc` without `qt6-tools`).
- Follow `.clang-format` (C++20, 4-space indent, `qucsse::` namespace).
- Any architectural change must add or update an ADR in `docs/adr/` in the same commit.
- Write subsystem specs in `docs/spec/` before implementing major features.
- Prefer active theme colors (`QPalette` derived via `AppTheme`) over hardcoded light/dark colors.
