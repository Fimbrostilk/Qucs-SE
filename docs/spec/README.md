# Subsystem Specifications

Before implementing each major subsystem, write a focused specification here so formats and contracts remain explicit and reviewable.

## Planned Specifications

- `schematic-format.md` *(Phase 1)*: Plain-text JSON/TOML schema for Qucs-SE schematics, wires, labels, and SPICE directives.
- `symbol-format.md` *(Phase 1)*: Theme-aware vector symbol schema with pins, SPICE netlist templates, and CircuiTikZ/Lcapy mappings.
- `simulator-backend.md` *(Phase 1–3)*: Contract for `ISimulatorBackend`, NGSpice CLI/`.raw` parsing, and optional `libngspice` integration.
- `python-bridge.md` *(Phase 4)*: Out-of-process JSON-RPC protocol for Lcapy export, symbolic analysis, and Jupyter kernel integration.
