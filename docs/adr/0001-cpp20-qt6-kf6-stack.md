# ADR-0001: C++20, Qt 6, and Optional KDE Frameworks 6 Stack

- **Status**: Accepted
- **Date**: 2026-12-21

## Context

Qucs-SE aims to provide a high-performance schematic editor, native OS theme integration on Linux, embedded Kate (`KTextEditor`), Dolphin/KIO file management, and cross-platform builds. We evaluated C++20 vs. Rust (or a hybrid C++/Rust approach).

## Decision

Build Qucs-SE in **modern C++20** with **CMake**, **Qt 6** (Widgets/Core/Test), and optional **KDE Frameworks 6** (`KF6::TextEditor`, `KF6::KIO`).

## Rationale

- Qt Widgets (`QGraphicsView`, `QUndoStack`, docking) and KDE Frameworks 6 (`KTextEditor`, `KDirOperator`, `KIO`) are native C++ APIs.
- Current Rust Qt bindings (`cxx-qt`) primarily target QML/Qt Quick and lack first-class ergonomics for complex `QGraphicsView` editors and KF6 integration, which would force writing a large C++ bridge anyway.
- Keeping a single language and toolchain (`CMake` + C++20) minimizes friction while maintaining strict module boundaries (`core`, `simulation`, `schematic`, `plotting`, `integrations`).
- Because `core` and `simulation` are cleanly isolated behind interfaces, introducing specialized components in another language later remains possible if ever needed.

## Consequences

- Zero-overhead access to Qt 6 and KF6 APIs.
- Developers must maintain clean modern C++20 practices (RAII, smart pointers, warnings enabled, unit tests in `tests/`).
