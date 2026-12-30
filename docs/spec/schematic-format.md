# Schematic File Format Specification (`.qse.json`)

- **Schema Version**: `1`
- **Encoding**: UTF-8 JSON (indented)
- **Coordinate System**: Logical schematic units (`Y` increases downward, matching Qt scene coordinates). Base grid step is `20` units; component origins, pins, wire endpoints, and net labels snap to multiples of `20`.

## Top-Level Structure

```json
{
    "schemaVersion": 1,
    "title": "RC Low-Pass Filter",
    "gridStep": 20,
    "components": [
        {
            "id": "comp-1",
            "designator": "R1",
            "symbolId": "circuitikz:R",
            "x": 0,
            "y": -60,
            "rotation": 0,
            "mirrorX": false,
            "parameters": {
                "value": "1k"
            }
        }
    ],
    "wires": [
        { "x1": -80, "y1": -60, "x2": -40, "y2": -60 }
    ],
    "labels": [
        { "name": "in", "x": -60, "y": -60 }
    ],
    "codeBlocks": [
        {
            "id": "code-sim",
            "title": "Simulation",
            "kind": "spice_code",
            "code": ".ac dec 50 10 1Meg\n.tran 1u 2m",
            "x": -140,
            "y": 120,
            "showCode": true,
            "enabled": true,
            "placement": "footer",
            "order": 0
        }
    ]
}
```

## Fields

- `schemaVersion` (integer, required): Currently `1`.
- `title` (string, required): Human-readable title emitted as the SPICE title comment (`* <title>`).
- `gridStep` (integer, optional, default `20`): Logical grid spacing.
- `components` (array):
  - `id` (string): Stable unique identifier within the schematic.
  - `designator` (string): SPICE reference designator (`R1`, `C1`, `V1`, etc.).
  - `symbolId` (string): References `id` in a `.sym.json` symbol definition.
  - `x`, `y` (number): Component origin in scene coordinates.
  - `rotation` (integer): Clockwise rotation in degrees (`0`, `90`, `180`, `270`).
  - `mirrorX` (boolean): Horizontal reflection applied before rotation.
  - `textOffset` (object `{ "x", "y" }`, optional): Custom offset applied to the component's designator/value text block relative to its default position.
  - `showDesignator`, `showValue`, `showAnnotation` (boolean, optional, default `true`): Control visibility of each text line on the schematic.
  - `annotation` (string, optional): Free-form schematic reference comment (supports multiple lines) not emitted as SPICE parameters.
  - `waveformBadge` (string, optional, default `"auto"`): Source waveform indicator badge (`"auto"`, `"none"`, `"dc"`, `"sine"`, `"pulse"`, `"pwl"`).
  - `parameters` (object of string → string): Editable SPICE parameters (`value`, `model`, etc.).
- `wires` (array): Orthogonal or straight electrical segments (`x1`, `y1`, `x2`, `y2`).
- `labels` (array): Explicit net names (`name`, `x`, `y`, optional `textOffset: { "x", "y" }` for movable label tag connected by a leader line). Names `"0"` and `"GND"` (case-insensitive) map to SPICE reference node `0`.
- `codeBlocks` (array): Selectable on-canvas simulator code / directive blocks:
  - `id` (string): Stable unique identifier.
  - `title` (string): Display header shown on the schematic card.
  - `kind` (string, default `"spice_code"`): Block type (`"spice_code"` emitted to SPICE netlist, or `"lcapy_code"` for Lcapy symbolic scripts; legacy `"equations"` blocks are migrated on load to commented `"spice_code"` blocks).
  - `code` (string): Multi-line SPICE directives (including `.control ... .endc`, `.meas`, `let`, `print`, `write`) or Lcapy Python script lines.
  - `wrapperParams` (object, optional): Structured parameters for future simulation wrappers.
  - `x`, `y` (number): Card top-left position in scene coordinates.
  - `showCode` (boolean, default `true`): When `false`, collapses the card on the schematic to a compact title pill.
  - `enabled` (boolean, default `true`): When `false`, dims the card and excludes it from the generated SPICE netlist.
  - `placement` (`"header"` | `"footer"`, default `"footer"`): Controls whether the block is emitted before (`header`, e.g. `.param`/`.include`/`.model`) or after (`footer`, e.g. `.tran`/`.ac`/`.dc`/`.control`) component instances.
  - `order` (integer, default `0`): Deterministic emission ordering within `header` or `footer` (smaller first).
- `embeddedPlots` (array): Selectable, resizable on-canvas plot cards (`id`, `x`, `y`, `width`, `height`, `figure` JSON including persistent `markers`).
- `symbolicCards` (array): Unified on-canvas `Results Display` blocks (auto-updated on every `F5`), static notebook displays, and user-authored `.tex` blocks (`id`, `title`, `analysisType`, `x`, `y`, optional `width`, `height`, `showFrame`, `summaryText`, `latex`):
  - Legacy static cards: `analysisType` in `"impedance"`, `"script"`, `"diagram"`.
  - Live dynamic Results Display blocks (auto-updated on every `F5` simulation):
    - `"live_raw"`: Displays verbatim simulator stdout/log output (optional `targetFilter` substring/section filter; empty = full raw log).
    - `"live_vars"`: Cross-simulator variable / `.meas` display (`variablesText` newline/comma-separated names or `Label = expr`; rendered in LaTeX when running Lcapy, or formatted numerically with `complexFormat` / `precision` when running SPICE engines).
    - `"live_show"`: Displays Lcapy `show()` / `eval_at()` / `show_nodal()` LaTeX output (optional `targetFilter` by label or 1-based index).
    - `"live_draw"`: Displays Lcapy `draw()` / `.draw()` CircuiTikZ diagram (optional `targetFilter` by diagram title, 1-based index, or Python variable/expression).
  - User-authored `.tex` blocks (`TeX`):
    - `"tex_block"`: Stores raw user LaTeX in `texCode` (plus optional `texAdvancedMode` and custom `texPreamble` for packages/macros/`\documentclass`), edited via embedded Kate in `LaTeX` mode.
  - Offline SVG cache (optional, applies to both `tex_block` and Lcapy/Live cards):
    - `cachedSvgZ` (string): Base64-encoded zlib-compressed (`qCompress`) precompiled SVG so tutorials and schematics render immediately without TeX Live / MiKTeX / Python installed.
    - `cachedSvgHash` (string): SHA-256 hex digest of the source content used to generate `cachedSvgZ`; Qucs-SE skips recompilation on load and only recompiles if the source is edited while TeX tools are available. SVGs are dynamically recolored to the active theme's text color at render time.
- `resultTables` (array, legacy): Automatically migrated into unified `symbolicCards` (`analysisType: "live_vars"`) on load.
- `directives` (array of strings, legacy): Automatically migrated into a visible `codeBlocks` entry on load when `codeBlocks` is absent.
