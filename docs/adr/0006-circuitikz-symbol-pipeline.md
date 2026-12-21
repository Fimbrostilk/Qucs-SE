# ADR-0006: Hybrid CircuiTikZ Symbol Pipeline & Custom Symbol Authoring

- **Status**: Accepted
- **Date**: 2026-12-21
- **Related**: `ADR-0004`, `docs/spec/symbol-format.md`, `tools/circuitikz_extract.py`

## Context

Qucs-SE requires CircuiTikZ-faithful symbols that:
1. Render crisply in Qt 6 at arbitrary zoom levels and follow any OS light/dark palette automatically.
2. Require **zero LaTeX / TeX Live runtime dependency** for end users.
3. Align pins strictly to the 20-unit schematic wiring grid and carry explicit SPICE templates, default `.model`/`.subckt` blocks, and CircuiTikZ/Lcapy metadata.
4. Support user-authored custom symbols, third-party SPICE `.subckt` models, and direct import from CircuiTikZ definitions.

## Decision

We adopt a **hybrid declarative + extractor pipeline**:

1. **Declarative `.sym.json` Runtime Format**:
   - Standard and custom symbols are stored as UTF-8 JSON (`.sym.json`) with theme-aware semantic roles (`component`, `accent`, `pin`), optional `filled` and `strokeWidth` attributes, optional `isPowerRail`/`defaultNetName`, and optional `spice.defaultModels` blocks that `NetlistGenerator` emits once per referenced symbol (unless overridden by user SPICE directives).
   - Standard pack (`symbols/standard/`) ships 33 curated, grid-aligned symbols across Passives, Sources, Semiconductors, Amplifiers, Connections, and Digital gates.

2. **Offline / On-Demand CircuiTikZ Extractor (`tools/circuitikz_extract.py`)**:
   - A dependency-free Python 3 script compiles a CircuiTikZ `--bipole`, `--node`, or raw `--snippet` via `latex`/`pdflatex` (DVI output) + `dvisvgm --no-fonts` (avoiding Ghostscript PDF version incompatibilities), converts SVG paths/curves/fills into normalized Qucs-SE `.sym.json` primitives, and can be invoked either from the CLI or from the built-in **Symbol Editor**.

3. **In-App Authoring & Multi-Root Symbol Libraries**:
   - **Visual Symbol Editor** (`SymbolEditorDialog`): interactive grid-snapped vector canvas, live Light/Dark preview, clone-from-library, CircuiTikZ snippet importer, and direct save to user/project libraries.
   - **SPICE `.subckt` Wizard** (`SubcktWizardDialog` + `core::SubcktParser`): parses `.subckt` blocks (including `+` continuations and `PARAMS:`), generates grid-aligned DIP/box symbols with matching `X...` templates, and optionally embeds the `.subckt` or emits `.include`.
   - **Library Precedence**: `Standard` → `User Default (~/.local/share/qucs-se/symbols)` → `Configured User Paths` → `Active Project (<projectDir>/symbols)`, so project-local symbols cleanly override standard or global ones.

## Consequences

- Zero runtime TeX dependency for running Qucs-SE; users with TeX Live gain one-click CircuiTikZ symbol import.
- All standard semiconductor, amplifier, transformer, switch, and digital symbols simulate out-of-the-box in NGSpice thanks to deduplicated `spice.defaultModels`.
- Clean MIT licensing is preserved end-to-end.
