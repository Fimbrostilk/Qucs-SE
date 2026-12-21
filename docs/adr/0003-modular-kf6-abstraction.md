# ADR-0003: Modular KDE Frameworks 6 Abstraction for Cross-Platform Portability

- **Status**: Accepted
- **Date**: 2026-12-21

## Context

Qucs-SE targets first-class integration with the Linux/KDE desktop (embedded Kate text editor and Dolphin/KIO file management) while remaining cross-platform (Windows, macOS, and minimal Linux environments without KDE Frameworks).

## Decision

Isolate all KDE Frameworks 6 usage inside `src/integrations/` behind pure Qt/C++ host interfaces:

- `qucsse::integrations::ITextEditorHost`
  - **KF6 backend** (`KTextEditorHost`): embeds `KTextEditor::Document` + `KTextEditor::View` (Kate's editor engine).
  - **Fallback backend** (`FallbackTextEditorHost`): `QPlainTextEdit`-based editor.
- `qucsse::integrations::IFileBrowserHost`
  - **KF6 backend** (`KioFileBrowserHost`): embeds `KDirOperator` (Dolphin's KIO directory engine) and opens/highlights items in Dolphin/file manager via `KIO::highlightInFileManager`.
  - **Fallback backend** (`FallbackFileBrowserHost`): `QFileSystemModel` + `QTreeView` + `QDesktopServices`.

Control compilation via the CMake option `QUCSSE_ENABLE_KF6` (default `ON` on Linux when packages are available, `OFF` otherwise). Even when compiled with KF6, if `KTextEditor::Editor::instance()` is unavailable at runtime, the factory gracefully falls back to the Qt implementation.

## Consequences

- `src/app/` and all other modules never include `KTextEditor/*` or `KIO/*` headers directly.
- Both `linux-kf6` and `portable-qt6` builds are verified in CI to prevent accidental portability regressions.
