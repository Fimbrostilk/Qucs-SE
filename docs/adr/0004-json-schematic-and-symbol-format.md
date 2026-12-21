# ADR-0004: Deterministic JSON Format for Schematics and Symbols

- **Status**: Accepted
- **Date**: 2026-12-21

## Context

Phase 1 requires plain-text, version-control-friendly file formats for schematics (`.qse.json`) and CircuiTikZ-style symbols (`.sym.json`). The format must be readable in Kate, diff cleanly in Git, require zero external C++ parser dependencies, and interoperate effortlessly with the Phase 4 Python/Lcapy/Jupyter package.

## Decision

Use UTF-8, pretty-printed **JSON** via Qt's built-in `QJsonDocument` for both schematics (`.qse.json`) and symbols (`.sym.json`), with an explicit top-level `"schemaVersion": 1` field.

## Rationale

- Zero additional third-party C++ dependencies (`Qt6::Core` ships `QJsonDocument`).
- First-class parsing in Python (`json` stdlib) for Lcapy export and Jupyter notebooks.
- Strict schema versioning allows clean forward migrations without breaking user projects.
- Deterministic key ordering and indentation produce clean `git diff` output.

## Consequences

- JSON does not allow inline comments; SPICE comments belong inside `"directives"` or component parameters.
- All coordinates use logical schematic units snapped to the `20`-unit base grid.
