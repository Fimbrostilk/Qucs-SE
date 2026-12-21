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
    "directives": [
        ".ac dec 50 10 1Meg",
        ".tran 1u 2m"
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
- `directives` (array of strings): Verbatim SPICE directives appended before `.end`.
