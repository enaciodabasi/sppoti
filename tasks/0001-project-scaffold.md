---
id: 0001
title: Scaffold C++23/Qt6/Cargo build and core types
status: todo
writer: agy-flash
reviewer: agy-pro
worktree: ../wt/sppoti-0001
branch: task/0001-project-scaffold
base: main
design: specs/sppoti-mvp/design.md
requirements: R1
budget: files<=12, lines<=+500
deps: qt6-base-dev, qt6-declarative-dev, libsecret-1-dev, nlohmann-json3-dev
---

## Goal
Create the initial CMake + Ninja + C++23 project layout (`sppoti_core`, `sp_bridge` Rust stub, Qt 6 `sppoti` shell binary, and GoogleTest runner) plus core domain value types so all subsequent tasks build and test cleanly on Linux.

## Scope
- In: `CMakeLists.txt`, `CMakePresets.json`, `.gitignore`, `.clang-format`, `src/core/types.hpp`, `src/core/CMakeLists.txt`, `src/app/main.cpp`, `src/app/CMakeLists.txt`, `crates/sp_bridge/Cargo.toml`, `crates/sp_bridge/src/lib.rs`, `crates/sp_bridge/include/sp_bridge.h`, `tests/CMakeLists.txt`, `tests/core/types_test.cpp`
- Out: Audio engine implementation, SQLite/HTTP/OAuth logic, real `librespot` dependencies, and QML feature views (reserved for T2–T9)
- Reuse: none (greenfield repository; install approved Ubuntu apt dev packages if missing before building)

## Context
- Design spec: `specs/sppoti-mvp/design.md` (Architecture, Interfaces, Data model).
- Compiler on host is `g++ 13.3.0` (`CMAKE_CXX_STANDARD 23`, `CMAKE_CXX_STANDARD_REQUIRED ON`, `CMAKE_CXX_EXTENSIONS OFF`) and `rustc 1.93.1`.
- Keep `sppoti_core` strictly free of Qt headers/libraries; only `src/app/` links `Qt6::Core`, `Qt6::Gui`, `Qt6::Qml`, `Qt6::Quick`, `Qt6::QuickControls2`, `Qt6::DBus`.
- `crates/sp_bridge/` in T1 is a minimal `staticlib` compiling against the exact C ABI declarations in `crates/sp_bridge/include/sp_bridge.h` (stub returning error codes until T5) so CMake+Cargo linkage is proven early.
- Define domain structs in `src/core/types.hpp`: `Track`, `Artist`, `Album`, `Playlist`, `QueueState`, `RepeatMode`, `PlaybackStatus`, `PlaybackState`, `AuthTokens`, `AppError`, `SearchResults`, `StateSnapshot`.

## Acceptance criteria
- [ ] AC1 (R1): THE SYSTEM SHALL configure and build `sppoti_core` (C++23), `sp_bridge` (Rust staticlib), `sppoti` (Qt 6 executable), and GoogleTest targets cleanly on Linux via `cmake --preset dev && cmake --build --preset dev`.
- [ ] AC2 (R1): THE SYSTEM SHALL run the CTest suite and Cargo test suite with zero failures and zero compiler warnings on project targets (`-Wall -Wextra`).
- [ ] AC3 (R1): THE SYSTEM SHALL keep `sppoti_core` free of any Qt link or include dependency and verify core domain types (`Track`, `PlaybackState`, `StateSnapshot`, `AppError`) in `tests/core/types_test.cpp`.
- Check command: `cmake --preset dev && cmake --build --preset dev && ctest --preset dev --output-on-failure && cargo test --manifest-path crates/sp_bridge/Cargo.toml`

## Log

## Handoff
