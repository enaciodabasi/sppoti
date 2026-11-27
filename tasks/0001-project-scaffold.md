---
id: 0001
title: Scaffold C++23/Qt6/Cargo build and core types
status: review
writer: agy-flash
reviewer: agy-pro
worktree: .wt/sppoti-0001
branch: task/0001-project-scaffold
base: main
design: specs/sppoti-mvp/design.md
requirements: R1
budget: files<=15, lines<=+550
deps: Qt6, GTest, nlohmann_json
---

## Goal
Create the initial CMake + Ninja + C++23 project layout (`sppoti_core`, `sp_bridge` Rust stub, Qt 6 `sppoti` shell binary, and GoogleTest runner) plus core domain value types so all subsequent tasks build and test cleanly on Linux.

## Scope
- In: `CMakeLists.txt`, `CMakePresets.json`, `.gitignore`, `.clang-format`, `src/core/types.hpp`, `src/core/CMakeLists.txt`, `src/app/main.cpp`, `src/app/CMakeLists.txt`, `crates/sp_bridge/Cargo.toml`, `crates/sp_bridge/Cargo.lock`, `crates/sp_bridge/src/lib.rs`, `crates/sp_bridge/include/sp_bridge.h`, `tests/CMakeLists.txt`, `tests/core/types_test.cpp`
- Out: Audio engine implementation, SQLite/HTTP/OAuth logic, real `librespot` dependencies, and QML feature views (reserved for T2–T9)
- Reuse: none (greenfield repository; install approved Ubuntu apt dev packages if missing before building)

## Context
- Design spec: `specs/sppoti-mvp/design.md` (Architecture, Interfaces, Data model).
- Compiler on host is `g++ 13.3.0` (`CMAKE_CXX_STANDARD 23`, `CMAKE_CXX_STANDARD_REQUIRED ON`, `CMAKE_CXX_EXTENSIONS OFF`) and `rustc 1.93.1`.
- Keep `sppoti_core` strictly free of Qt headers/libraries; only `src/app/` links `Qt6::Core`, `Qt6::Gui`, `Qt6::Qml`, `Qt6::Quick`, `Qt6::QuickControls2`, `Qt6::DBus`.
- `crates/sp_bridge/` in T1 is a minimal `staticlib` compiling against the exact C ABI declarations in `crates/sp_bridge/include/sp_bridge.h` (stub returning error codes until T5) so CMake+Cargo linkage is proven early.
- Define domain structs in `src/core/types.hpp`: `Track`, `Artist`, `Album`, `Playlist`, `QueueState`, `RepeatMode`, `PlaybackStatus`, `PlaybackState`, `AuthTokens`, `AppError`, `SearchResults`, `StateSnapshot`.

## Acceptance criteria
- [x] AC1 (R1): THE SYSTEM SHALL configure and build `sppoti_core` (C++23), `sp_bridge` (Rust staticlib), `sppoti` (Qt 6 executable), and GoogleTest targets cleanly on Linux via `cmake --preset dev && cmake --build --preset dev`.
- [x] AC2 (R1): THE SYSTEM SHALL run the CTest suite and Cargo test suite with zero failures and zero compiler warnings on project targets (`-Wall -Wextra`).
- [x] AC3 (R1): THE SYSTEM SHALL keep `sppoti_core` free of any Qt link or include dependency and verify core domain types (`Track`, `PlaybackState`, `StateSnapshot`, `AppError`) in `tests/core/types_test.cpp`.
- Check command: `cmake --preset dev && cmake --build --preset dev && ctest --preset dev --output-on-failure && cargo test --manifest-path crates/sp_bridge/Cargo.toml`

## Log
- 2026-11-27 setup orchestrator -> .git is read-only in sandbox; running in /home/naci/projects/personal/sppoti without worktree/commits (user commits on task/0001-project-scaffold)
- 2026-11-27 tests-first tester/flash -> wrote tests/core/types_test.cpp (0/15, fails on missing core/types.hpp)
- 2026-11-27 implement writer/agy-flash -> done (13 files, check pass: 16/16 CTest, 1/1 Cargo, 0 warnings)
- 2026-11-27 test-run tester/flash -> pass 17/17 (16/16 CTest, 1/1 Cargo, 0 warnings, sppoti_core Qt-free verified)
- 2026-11-27 budget orchestrator -> 14 files <= 15, +624 net lines > +550 (+74 over); sending to writer to reduce/simplify
- 2026-11-27 simplify writer/agy-flash -> removed 82 lines (624 -> 542 <= 550), check pass (16/16 CTest, 1/1 Cargo, 0 warnings)
- 2026-11-27 test-run tester/flash -> pass 17/17 post-simplify (clean rebuild, 0 warnings, sppoti_core Qt-free)
- 2026-11-27 budget orchestrator -> within budget (14 files <= 15, +542 net lines <= +550, test:code 0.5)
- 2026-11-27 review-1 reviewer-pro/pro -> CHANGES_REQUESTED (clang-format on tests/core/types_test.cpp; minor clippy safety doc & dead AC3 test branch)
- 2026-11-27 fix-review-1 tester+writer -> formatted types_test.cpp, removed dead AC3 test, added /// # Safety on sp_bridge_destroy (clippy & clang-format pass)
- 2026-11-27 test-run tester/flash -> pass 16/16 (15/15 CTest, 1/1 Cargo, clang-format & clippy pass); budget 14 files <= 15, +527 <= +550
- 2026-11-27 review-2 reviewer-pro/pro -> APPROVE (status left at review because .git is read-only and tree is uncommitted)

## Handoff
- State: Approved by reviewer-pro; 14 T1 files uncommitted in /home/naci/projects/personal/sppoti because .git is read-only in sandbox.
- Next step: Commit on branch `task/0001-project-scaffold` from host shell, then set status `ready-for-human` / merge.
