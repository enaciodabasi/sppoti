---
id: 0009
title: Implement MPRIS2 Linux D-Bus adapter and integration tests
status: todo
tester: agy:gemini-3.8-flash-medium
writer: agy:gemini-3.8-flash-medium
reviewer: agy-pro
worktree: .wt/sppoti-0009
branch: task/0009-mpris-dbus-adapter
base: main
design: specs/sppoti-mvp/design.md
requirements: R12
budget: files<=6, lines<=+500
deps: none
---

## Goal
Expose `org.mpris.MediaPlayer2.sppoti` over the Linux session D-Bus using `Qt6::DBus` so desktop media keys, Wayland/X11 status bars, and `playerctl` can inspect track metadata and control playback.

## Scope
- In: `src/app/platform/mpris_adapter.hpp`, `src/app/platform/mpris_adapter.cpp`, `src/app/main.cpp`, `src/app/CMakeLists.txt`, `tests/app/mpris_adapter_test.cpp`, `tests/CMakeLists.txt`
- Out: `src/core/` internals, QML views (T8)
- Reuse: `src/core/app_service.hpp` (`AppService`, `StateSnapshot`) from T6 and Qt main-thread dispatch pattern from `src/app/models/player_bridge.cpp` (T7)

## Context
- Design spec: `specs/sppoti-mvp/design.md` (Requirement R12, Interfaces #4 MPRIS2 D-Bus Interface, Test strategy).
- Register service `org.mpris.MediaPlayer2.sppoti` and object path `/org/mpris/MediaPlayer2` with `org.mpris.MediaPlayer2` (`Raise`, `Quit`, `Identity="Sppoti"`, `CanRaise=true`, `CanQuit=true`) and `org.mpris.MediaPlayer2.Player` (`Play`, `Pause`, `PlayPause`, `Stop`, `Next`, `Previous`, `Seek`, `SetPosition`, properties `PlaybackStatus`, `Metadata` with `mpris:trackid`/`mpris:length`/`xesam:title`/`xesam:artist`/`xesam:album`/`mpris:artUrl`, `Volume`, `Position`, `CanControl`, `CanPlay`, `CanPause`, `CanSeek`, `CanGoNext`, `CanGoPrevious`).
- Emit `org.freedesktop.DBus.Properties.PropertiesChanged` whenever `PlaybackStatus`, `Metadata`, or `Volume` changes, and emit `Seeked(qlonglong)` on explicit seeks.
- If the session D-Bus is unavailable (e.g. minimal container), log a warning and continue running without failing startup.
- `tests/app/mpris_adapter_test.cpp` runs inside a private `dbus-run-session` (or detects session bus) under `QT_QPA_PLATFORM=offscreen` and verifies D-Bus method calls and property updates against a mocked `AppService`.

## Acceptance criteria
- [ ] AC1 (R12): WHILE `MprisAdapter` is active on a session D-Bus THE SYSTEM SHALL register `org.mpris.MediaPlayer2.sppoti` at `/org/mpris/MediaPlayer2`, serve accurate `PlaybackStatus`, `Metadata`, `Volume`, and `Position`, and emit `PropertiesChanged` on track/state updates.
- [ ] AC2 (R12): WHEN a D-Bus client invokes `Play`, `Pause`, `PlayPause`, `Stop`, `Next`, `Previous`, `Seek`, or `SetPosition` THE SYSTEM SHALL invoke the corresponding `AppService` command and reflect updated state over D-Bus.
- [ ] AC3 (R12): THE SYSTEM SHALL CONTINUE TO start cleanly when no session D-Bus is available and pass all existing core, Rust, and Qt tests.
- Check command: `cmake --build --preset dev && QT_QPA_PLATFORM=offscreen dbus-run-session -- ctest --preset dev --output-on-failure`

## Log

## Handoff
