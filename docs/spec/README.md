# Subsystem Specifications

Before implementing each major subsystem, write a focused specification here so formats and contracts remain explicit and reviewable.

## Active Specifications

- [`schematic-format.md`](schematic-format.md): Plain-text `.qse.json` schema for Qucs-SE schematics, wires, labels, and SPICE directives.
- [`symbol-format.md`](symbol-format.md): Theme-aware `.sym.json` vector symbol schema with pins, SPICE templates, and CircuiTikZ/Lcapy mappings.
- [`simulator-backend.md`](simulator-backend.md): Contract for `ISimulatorBackend`, async NGSpice execution, and binary/ASCII `.raw` parsing.
- [`plotting.md`](plotting.md): Custom MIT Qt 6 plotting engine, expression grammar, cursors, measurements, and export formats.

## Planned Specifications

- `python-bridge.md` *(Phase 4)*: Out-of-process JSON-RPC protocol for Lcapy export, symbolic analysis, and Jupyter kernel integration.
