# ADR-0005: Custom MIT Qt 6 `QPainter` Engineering Plotting Engine

- **Status**: Accepted
- **Date**: 2026-12-21

## Context

Phase 2 requires rich, customizable engineering plots (Transient, DC/XY, coupled AC Bode with log frequency decades, stacked multi-pane figures, differential cursors, math expressions, style presets, vector export, and Phase 2B Polar/Smith charts, FFT, and plots embedded directly inside the schematic canvas).

We evaluated:
1. `QCustomPlot` (GPLv3 — incompatible with Qucs-SE's permissive MIT distribution per ADR-0002).
2. `Qwt` (LGPL — requires external `qwt-qt6` builds/packaging not standard across Arch/Windows/macOS).
3. `Qt6Charts` (built-in, but lacks coupled multi-pane Bode, differential cursors, SI prefixes, and Polar/Smith flexibility).
4. A clean-room custom **Qt 6 `QPainter` plotting engine** inside `src/plotting/`.

## Decision

Build a clean-room, 100% MIT **Qt 6 `QPainter` engineering plotting engine** in `src/plotting/` centered on a decoupled `PlotRenderer` that draws any `PlotFigureConfig` onto any `QPainter` surface.

## Rationale

- Zero third-party GPL or awkward cross-platform library dependencies (`Qt6::Svg` is optional for SVG export; PDF and PNG use standard `Qt6::Gui`).
- A single `PlotRenderer` powers interactive docks (`PlotCanvasWidget`), high-DPI/vector exports (SVG/PDF/PNG), and Phase 2B embedded schematic plot items (`QGraphicsItem`) with identical visual fidelity.
- Native support for engineering SI tick formatting (`p`, `n`, `u`, `m`, `k`, `M`, `G`), logarithmic decades with minor sub-ticks, fast min-max column decimation for dense transient waveforms, coupled multi-pane X axes, and customizable style presets (`System Theme`, `Publication LaTeX`, `Dark Oscilloscope`).

## Consequences

- Full control over all electronics-specific plot types and interactions without fighting external chart abstractions.
- Core math (`ExpressionEngine`, `SiFormatter`, `TraceMeasurements`) and rendering remain cleanly modular and unit-tested in `tests/test_plotting.cpp`.
