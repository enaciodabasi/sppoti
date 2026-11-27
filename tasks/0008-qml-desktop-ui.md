---
id: 0008
title: Build Qt Quick QML three-pane dark Spotify-style desktop UI
status: todo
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
- [ ] AC1 (R10): THE SYSTEM SHALL render the three-pane dark Qt Quick UI (sidebar, main content view with virtualized `ListView`, persistent now-playing bar, toggleable queue drawer, and search view) with keyboard shortcuts and zero QML runtime warnings in headless smoke tests.
- [ ] AC2 (R11): WHEN `PlayerBridge.accentColor` changes THE SYSTEM SHALL smoothly animate the header gradient and now-playing tint in QML without blocking layout or rendering.
- [ ] AC3 (R13): WHEN `PlayerBridge.errorBanner` is non-empty THE SYSTEM SHALL display a non-blocking `ErrorBanner` with one-click retry and dismiss controls, and WHEN unauthenticated THE SYSTEM SHALL present `LoginOverlay` with OAuth login and `SPPOTI_CLIENT_ID` setup guidance.
- [ ] AC4 (R10): THE SYSTEM SHALL CONTINUE TO pass all core, Rust, and Qt model tests.
- Check command: `cmake --build --preset dev && QT_QPA_PLATFORM=offscreen ctest --preset dev --output-on-failure`

## Log

## Handoff
