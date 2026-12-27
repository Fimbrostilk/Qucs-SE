# ADR 0012: Application Themes, Unified Typography, and Font-Glyph Icons

- **Status:** Accepted
- **Date:** 2026-12-27

## Context

Previously, Qucs-SE relied exclusively on the host OS `QPalette`, icon theme (`QIcon::fromTheme`), and system default fonts (plus hardcoded `QFontDatabase::systemFont(QFontDatabase::FixedFont)` overrides in editors, logs, code blocks, and tables). On Windows and minimal Linux desktops without KDE Breeze installed, this caused:

1. Inconsistent light/dark appearance with no built-in way to choose KDE Plasma Breeze Dark or popular developer color schemes.
2. Missing toolbar/menu/dialog icons when no Freedesktop icon theme (`breeze`) is installed.
3. Fragmented typography where code blocks, logs, schematic labels, symbol icons, and UI chrome did not share a user-configurable font.

## Decision

1. **Built-in Application Theme Engine (`AppTheme` in `src/app/`)**:
   - Default UI theme is **KDE Plasma Breeze Dark** (`breeze-dark`), rendered via Qt `Fusion` + a lightweight `QProxyStyle` (`QucsThemeStyle`) and a palette-derived stylesheet with zero hardcoded colors.
   - Additional built-in themes include **KDE Plasma Breeze Light**, **System (Native OS)**, **Catppuccin Mocha**, **Catppuccin Latte**, **Nord**, **Dracula**, **Gruvbox Dark**, **Tokyo Night**, **One Dark**, **Solarized Dark**, and **Solarized Light**.
   - On Qt 6.8+, `QStyleHints::setColorScheme()` is kept in sync so native window frames/titlebars match dark/light themes automatically.
2. **Unified Global Typography (`0xProto` default)**:
   - Preferences → Appearance exposes global font family (`QFontComboBox`), font size (`7`–`24 pt`), and a quick reset to **`0xProto`** (`0xProto Nerd Font` resolved automatically when installed, falling back to `0xProto`).
   - Hardcoded `FixedFont` / `"Monospace"` overrides are removed across `schematic`, `plotting`, `integrations`, and `app` so all UI chrome, editors, logs, plots, result tables, schematic labels, and symbol primitives follow the configured font live.
3. **Dynamic Font-Glyph Icon Engine (`FontGlyphIconEngine`)**:
   - UI icons (and standard style icons via `QucsThemeStyle`) render dynamically at paint time using the active application font and active theme palette.
   - When the active font includes Nerd Font Material Design glyphs (such as `0xProto Nerd Font`), icons render directly in that font; otherwise the engine falls back cleanly to OS theme icons (e.g., KDE Breeze on Linux) or standard Unicode glyphs in the active font.
   - Cross-module widgets (`PlotWorkspace`, `FallbackFileBrowserHost`) tag actions with a `qucsse_icon_name` property so `qucs-se` applies themed icons without violating CMake target dependency boundaries.

## Consequences

- Fresh installations on Windows, macOS, and Linux open immediately with KDE Plasma Breeze Dark, crisp `0xProto` typography everywhere, and theme-adaptive icons with zero missing icon blanks.
- Users can switch themes or fonts live from *Preferences → Appearance* with an immediate live schematic preview.
- Core module dependency boundaries remain strictly unchanged (`qucsse_core`, `qucsse_simulation`, `qucsse_schematic`, `qucsse_plotting`, `qucsse_integrations`).
