# Simulator Backend & NGSpice Specification

## `ISimulatorBackend` Contract

All SPICE engines implement `qucsse::simulation::ISimulatorBackend` in `src/simulation/`:
- `id()` / `displayName()` / `detect()`
- Asynchronous batch execution via `NgspiceRunner` (and future backends) emitting:
  - `started()`
  - `outputReceived(QString)` (merged/streamed stdout & stderr)
  - `finished(SimulationRunResult)`

## NGSpice Batch Execution (Phase 1)

1. Write the netlist text to `<workDir>/circuit.cir` (using a dedicated temporary directory when the schematic has not been saved yet, or alongside the schematic when saved).
2. Invoke:
   ```text
   ngspice -b -r <workDir>/circuit.raw <workDir>/circuit.cir
   ```
3. Stream process output live to the UI Simulation Panel and allow cancellation (`stop()`).
4. On exit code `0` (and if `circuit.raw` exists and is non-empty), parse `circuit.raw` using `RawFileParser` into a `SimulationDataset`.

## `.raw` Format Support

`RawFileParser` parses both NGSpice formats and multi-plot files:
- **Header fields**: `Title:`, `Date:`, `Plotname:`, `Flags:` (`real` / `complex`), `No. Variables:`, `No. Points:`, `Variables:` (index, name, type).
- **Binary section (`Binary:`)**: IEEE-754 little-endian `double` values; `1` double per point/variable for `real` plots, `2` doubles `(re, im)` for `complex` plots.
- **ASCII section (`Values:`)**: indexed text records supporting real numbers and `re,im` complex pairs.
