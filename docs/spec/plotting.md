# Plotting Engine Specification (`src/plotting/`)

## Architecture

- **`SiFormatter`**: Formats numbers with engineering SI prefixes (`f, p, n, u, m, k, M, G, T`) and clean decade labels (`10`, `100`, `1k`, `10k`, `1M`).
- **`ExpressionEngine`**: Recursive-descent parser evaluating real and complex vector expressions against a `simulation::SimulationPlot`.
- **`TraceMeasurements`**: Computes min, max, peak-to-peak, trapezoidal mean, RMS, and AC `-3 dB` cutoff frequency.
- **`PlotModel`**: Serializable figure, pane, axis, trace, and style preset structures (`SystemTheme`, `PublicationLight`, `DarkOscilloscope`).
- **`PlotRenderer`**: Stateless `QPainter` renderer shared across `PlotCanvasWidget`, vector/raster exporters, and Phase 2B embedded schematic plots.
- **`PlotCanvasWidget`**: Interactive multi-pane viewport supporting box zoom, cursor-anchored wheel/pinch zoom, pan, `F`/double-click autoscale, and draggable dual cursors (`C1`, `C2`).
- **`PlotExporter`**: Exports figures to **SVG**, **PDF**, **PNG**, and **CSV** with optional *Publication (White)* theme override for LaTeX/reports.

## Supported Expression Syntax (Phase 2A)

- **Vectors**: `v(out)`, `i(v1)`, `time`, `frequency`, and differential shorthand `v(a,b)` (`v(a) - v(b)`).
- **Constants**: Decimal, scientific (`1e-6`), and SI suffixes (`1k`, `100n`, `1Meg`, `10u`, `4.7m`, `pi`).
- **Operators**: `+`, `-`, `*`, `/`, `^`, unary `+`/`-`, parentheses `(...)`.
- **Functions**:
  - `db(x)` / `dB(x)`: $20 \log_{10}(\max(|x|, 10^{-30}))$
  - `mag(x)` / `abs(x)`: $|x|$
  - `phase(x)` / `ph(x)`: unwrapped phase in degrees
  - `phase_wrap(x)`: wrapped phase in $[-180^\circ, 180^\circ]$
  - `re(x)`, `im(x)`
  - `sqrt(x)`, `log10(x)`, `ln(x)`, `exp(x)`, `sin(x)`, `cos(x)`
  - `deriv(x)` / `d(x)`: numerical derivative with respect to the sweep axis
  - `integ(x)` / `int(x)`: cumulative trapezoidal integral with respect to the sweep axis
