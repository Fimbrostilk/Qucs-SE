# Symbol Definition Format Specification (`.sym.json`)

- **Schema Version**: `1`
- **Encoding**: UTF-8 JSON

Symbols are declarative, theme-aware vector descriptions designed to match **CircuiTikZ** geometry while rendering natively in Qt 6 at arbitrary zoom levels and under any OS light/dark palette.

## Structure

```json
{
    "schemaVersion": 1,
    "id": "circuitikz:R",
    "name": "Resistor (American)",
    "category": "Passives",
    "style": "american",
    "isGround": false,
    "isPowerRail": false,
    "defaultNetName": "",
    "spice": {
        "prefix": "R",
        "template": "{designator} {pin:1} {pin:2} {value}",
        "defaultParams": {
            "value": "1k"
        },
        "defaultModels": []
    },
    "circuitikz": {
        "element": "R",
        "lcapyPrefix": "R"
    },
    "labelOffset": { "x": 0, "y": -20 },
    "valueOffset": { "x": 0, "y": 22 },
    "pins": [
        { "name": "1", "x": -40, "y": 0, "direction": "left" },
        { "name": "2", "x": 40, "y": 0, "direction": "right" }
    ],
    "primitives": [
        { "type": "line", "x1": -40, "y1": 0, "x2": -24, "y2": 0, "role": "component" },
        { "type": "polyline", "points": [[-24, 0], [-20, -9], [-12, 9], [-4, -9], [4, 9], [12, -9], [20, 9], [24, 0]], "role": "component" },
        { "type": "line", "x1": 24, "y1": 0, "x2": 40, "y2": 0, "role": "component" }
    ]
}
```

## Supported Primitives

- `line`: `x1, y1, x2, y2`
- `rect`: `x, y, width, height`, optional `filled` (boolean)
- `ellipse`: `x, y, width, height` (bounding box), optional `filled` (boolean)
- `polyline`: `points` (`[[x, y], ...]`), optional `closed` (boolean), optional `filled` (boolean)
- `arc`: `x, y, width, height`, `startAngle` (degrees, 0 = 3 o'clock, CCW positive), `spanAngle` (degrees)
- `text`: `x, y, text`, optional `fontSize`

Every primitive also accepts optional `strokeWidth` (number, `0` = theme default `1.8`) and `role`.

## Power Rails & Default Models

- `isPowerRail`: when `true`, all pins on the symbol are globally connected to the resolved rail net (`net` param → `value` param → `defaultNetName` → `designator`), similar to a global net label.
- `spice.defaultModels`: optional array of `.model`, `.subckt ... .ends`, or `.include` strings emitted automatically (deduplicated) whenever the symbol is instantiated, unless the schematic's SPICE directives already define the same `.model` or `.subckt` name.

## Library Search & Override Order

`SymbolLibrary::loadAllSearchPaths()` loads `.sym.json` files in increasing priority (later entries override earlier IDs):
1. Built-in standard symbols (`symbols/standard/`)
2. User default library (`~/.local/share/qucs-se/symbols`)
3. Extra user library directories configured in Preferences (`symbols/userPaths`)
4. Active project-local library (`<projectDir>/symbols`)

## Semantic Roles

`role` selects palette-derived stroke colors so symbols automatically follow the OS theme:
- `"component"` (default): `QPalette::WindowText`
- `"pin"`: `QPalette::Link`
- `"accent"`: `QPalette::Highlight`

## Template Placeholders

`spice.template` expands:
- `{designator}` → component designator (e.g. `R1`)
- `{pin:<name>}` → resolved net name connected to pin `<name>` (e.g. `in`, `0`, `N001`)
- `{<param>}` → component parameter value (e.g. `{value}` → `1k`), falling back to `spice.defaultParams`
