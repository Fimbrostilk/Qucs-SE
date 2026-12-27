# ADR 0013: Portable Kate-Style Qt 6 Code Editor and Modular KF6 Backends

- **Status:** Accepted
- **Date:** 2026-12-27

## Context

On Linux (`linux-kf6`), Qucs-SE embeds KDE Kate (`KF6::TextEditor`) and `KF6::SyntaxHighlighting` for editing SPICE netlists, Python/Lcapy scripts, SPICE/Equations code blocks, and LaTeX TeX blocks (including VI input mode and editor settings). Previously, on Windows and portable Qt 6 builds:

1. `FallbackTextEditorHost` was a bare `QPlainTextEdit` without line numbers, syntax highlighting, Find/Replace, auto-indentation, autocompletion, VI input mode, or editor settings.
2. `CMakeLists.txt` coupled `KF6::TextEditor` and `KF6::KIO` behind a single `QUCSSE_HAVE_KF6` gate, preventing Windows MSYS2 builds from optionally enabling `KF6::TextEditor` without also pulling in `KF6::KIO` (Dolphin).

## Decision

1. **Full Kate-Style Portable Qt 6 Editor (`FallbackTextEditorHost`)**:
   - Implemented in pure Qt 6 (`Qt6::Widgets`, MIT clean-room) inside `qucsse_integrations` with zero extra external dependencies.
   - Features line number gutter, current-line highlight, matching bracket highlighting, auto-indentation, `Tab`/`Shift+Tab` block indentation, `Ctrl+/` language-aware comment toggling, contextual `QCompleter` autocompletion (SPICE, Python/Lcapy, LaTeX/CircuiTikZ, Equations), collapsible inline Find & Replace bar (`Ctrl+F`/`Ctrl+H`, case-sensitive & regex), Go to Line (`Ctrl+G`), compact Kate-style status bar, built-in **VI Input Mode** (`Normal`/`Insert`/`Visual`/`VisualLine`, motions, operators, count prefixes, `/` search, `:` Ex commands), and a persistent Editor Settings dialog (`supportsNativeSettingsDialog() == true`).
2. **Unified Multi-Language Syntax Highlighting (`FallbackSyntaxHighlightService`)**:
   - Expanded to support SPICE, Python/Lcapy, LaTeX/CircuiTikZ, and Equations with theme-adaptive dark/light palettes shared between the portable editor (`QSyntaxHighlighter`) and on-canvas schematic cards.
3. **Modular Optional KF6 Integration & Runtime Backend Selector**:
   - Split CMake detection into `QUCSSE_HAVE_KF6_TEXTEDITOR` (`KF6TextEditor` + `KF6SyntaxHighlighting`) and `QUCSSE_HAVE_KF6_KIO` (`KF6KIO`), keeping `QUCSSE_HAVE_KF6` ON when both are present for full backwards compatibility with `linux-kf6`.
   - Added `editor/backend` preference (`auto`, `builtin`, `kate`) in *Preferences → Editor* so users on builds with `KF6::TextEditor` (Linux or Windows MSYS2) can choose between KDE Kate and the built-in Qt 6 Kate-style editor.

## Consequences

- Windows (MSVC CI, Release ZIPs, MSYS2), macOS, and portable Linux builds now provide a rich Kate-like editing experience out of the box, including VI mode and multi-language highlighting, seamlessly matching all Qucs-SE themes and `0xProto` typography.
- Windows MSYS2 UCRT64 builds can also optionally enable native `KF6::TextEditor` independently of `KF6::KIO`.
