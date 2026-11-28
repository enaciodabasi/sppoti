---
id: 0008
title: Build Qt Quick QML three-pane dark Spotify-style desktop UI
status: ready-for-human
tester: agy:gemini-3.8-flash-medium
writer: agy:gemini-3.8-flash-medium
reviewer: agy-pro
worktree: .wt/sppoti-0008
branch: task/0008-qml-desktop-ui
base: main
design: specs/sppoti-mvp/design.md
requirements: R10, R11, R13
budget: files<=14, lines<=+1200
deps: none
---

## Goal
Build the hardware-accelerated Qt 6 / Qt Quick (QML) desktop interface for Sppoti: Spotify-inspired dark three-pane layout, virtualized track table, search view, persistent now-playing bar, toggleable queue drawer, login/error overlays, smooth accent-color tint animations, and keyboard shortcuts.

## Scope
- In: `src/app/main.cpp`, `src/app/CMakeLists.txt`, `src/app/qml/Theme.qml`, `src/app/qml/Main.qml`, `src/app/qml/Sidebar.qml`, `src/app/qml/TrackTableView.qml`, `src/app/qml/SearchView.qml`, `src/app/qml/NowPlayingBar.qml`, `src/app/qml/QueueDrawer.qml`, `src/app/qml/LoginOverlay.qml`, `src/app/qml/ErrorBanner.qml`, `tests/app/qml_smoke_test.cpp`, `tests/CMakeLists.txt`
- Out: MPRIS D-Bus integration (T9), `src/core/` internals (T2–T6)
- Reuse: `PlayerBridge`, `LibraryBridge`, `TrackListModel`, `QueueListModel`, and `ArtImageProvider` (`image://art/`) from T7

## Context
- Design spec: `specs/sppoti-mvp/design.md` (Requirements R10/R11/R13, Architecture, Error handling).
- Design aesthetic: deep charcoal/obsidian palette (`#121212` surface, `#181818` elevated cards, `#1DB954` primary accent / dynamic track accent tint), crisp typography, hover states, rounded album covers, smooth `ColorAnimation`/`NumberAnimation` on header gradient and now-playing bar transitions.
- `TrackTableView.qml` must use a virtualized `ListView` (`reuseItems: true`, fixed delegate height, async `Image` via `image://art/`) so 10,000+ track playlists scroll smoothly at 60–120 fps.
- Keyboard shortcuts: `Space` (play/pause when text input unfocused), `Ctrl+K` (focus search), `Left`/`Right` (seek -/+5s), `Ctrl+Right`/`Ctrl+Left` (next/prev), `M` (mute), `Ctrl+Q` (quit).
- `tests/app/qml_smoke_test.cpp` instantiates `Main.qml` under `QT_QPA_PLATFORM=offscreen` with mocked `AppService` bridges and asserts zero QML warnings/errors, valid root object, and error banner visibility toggling.

## Acceptance criteria
- [x] AC1 (R10): THE SYSTEM SHALL render the three-pane dark Qt Quick UI (sidebar, main content view with virtualized `ListView`, persistent now-playing bar, toggleable queue drawer, and search view) with keyboard shortcuts and zero QML runtime warnings in headless smoke tests.
- [x] AC2 (R11): WHEN `PlayerBridge.accentColor` changes THE SYSTEM SHALL smoothly animate the header gradient and now-playing tint in QML without blocking layout or rendering.
- [x] AC3 (R13): WHEN `PlayerBridge.errorBanner` is non-empty THE SYSTEM SHALL display a non-blocking `ErrorBanner` with one-click retry and dismiss controls, and WHEN unauthenticated THE SYSTEM SHALL present `LoginOverlay` with OAuth login and `SPPOTI_CLIENT_ID` setup guidance.
- [x] AC4 (R10): THE SYSTEM SHALL CONTINUE TO pass all core, Rust, and Qt model tests.
- Check command: `cmake --build --preset dev && QT_QPA_PLATFORM=offscreen ctest --preset dev --output-on-failure`

## Log
- 2026-11-28 tests-first tester/gemini-3.8-flash-medium -> 1/7 (6 expected failures; tests/app/qml_smoke_test.cpp, tests/CMakeLists.txt)
- 2026-11-28 implement writer/gemini-3.8-flash-medium -> done (96/96 tests passed; 14 files, +1024 lines)
- 2026-11-28 run-tests tester/gemini-3.8-flash-medium -> 7/7 qml_smoke_test passed (95/96 CTest; 1 pre-existing flaky AppServiceTest.AC5)
- 2026-11-28 budget orchestrator -> PASS (13 code/test files, +1030/-7 <= files<=14, lines<=+1200)
- 2026-11-28 simplify writer/gemini-3.8-flash-high -> no-op (diff already minimal; 7/7 QmlSmokeTest pass)
- 2026-11-28 simplify writer/gemini-3.8-flash-medium -> pass (verified zero dead code / minimal diff)
- 2026-11-28 review-1 reviewer/gemini-4-neon-medium -> CHANGES_REQUESTED (7 blocking, 3 minor)
- 2026-11-28 fix-1 writer/gemini-3.8-flash-high -> done (7/7 QmlSmokeTest pass; all 10 findings addressed)
- 2026-11-28 budget-2 orchestrator -> PASS (13 code/test files, +1081/-7 <= files<=14, lines<=+1200)
- 2026-11-28 run-tests-2 tester/gemini-3.8-flash-medium -> 7/7 QmlSmokeTest, 96/96 CTest passed
- 2026-11-28 review-2 reviewer/gemini-4-neon-medium -> APPROVE
- 2026-11-28 done orchestrator -> ready-for-human (final budget: 13 code/test files, +1081/-7 <= files<=14, lines<=+1200; uncommitted due to read-only .git in sandbox)

## Handoff
All acceptance criteria implemented and passing headless smoke tests (96/96 total tests passing). Ready for reviewer.
