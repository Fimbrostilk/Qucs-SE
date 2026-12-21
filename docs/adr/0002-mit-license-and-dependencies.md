# ADR-0002: MIT License and Dependency Hygiene

- **Status**: Accepted
- **Date**: 2026-12-21

## Context

Qucs-SE is a clean-room rewrite inspired by Qucs-S and Xschem. We want a maximally permissive license that does not conflict with other open-source ecosystems and allows anyone to use, fork, or integrate Qucs-SE freely.

## Decision

1. License all Qucs-SE source code under the **MIT License**.
2. Enforce a strict **clean-room rule**: do **not** copy or adapt source code from legacy `Qucs` or `Qucs-S` (which are GPLv2).
3. Keep linked dependencies compatible with permissive distribution:
   - **Allowed for dynamic/direct linking**: MIT, BSD, Apache-2.0, Zlib, and LGPL libraries (e.g., Qt 6 LGPLv3, KDE Frameworks 6 LGPLv2.1+, Qwt LGPL, NGSpice BSD-3-Clause).
   - **Avoid linking GPL-only libraries** (such as `QCustomPlot` GPLv3) directly into the application binary, since linking GPL libraries imposes GPL terms on distributed binaries.

## Rationale

- MIT is compatible with GPLv2, GPLv3, LGPL, BSD, Apache-2.0, and proprietary uses (unlike Apache-2.0, which conflicts with GPLv2-only).
- For Phase 2 plotting, this steers us toward **Qwt** (LGPL with Qwt exception) or a custom Qt 6 `QPainter`/OpenGL plotting engine rather than `QCustomPlot`.
- External tools invoked as separate processes (such as simulators or Python workers) do not affect Qucs-SE's source license.

## Consequences

- Every new third-party dependency must have its license reviewed before adoption.
- Any reference to Qucs-S behavior must be re-implemented cleanly from specification, never copied.
