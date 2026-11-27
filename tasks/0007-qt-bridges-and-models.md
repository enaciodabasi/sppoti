---
id: 0007
title: Implement Qt 6 QML bridges, virtualized models, and async ArtImageProvider
status: todo
tester: agy:gemini-3.8-flash-medium
writer: agy:gemini-3.8-flash-medium
reviewer: agy-pro
worktree: .wt/sppoti-0007
branch: task/0007-qt-bridges-and-models
base: main
design: specs/sppoti-mvp/design.md
requirements: R9, R10, R11
budget: files<=12, lines<=+900
deps: none
---

## Goal
Build the Qt 6 C++ presentation layer bridging `sppoti::core::AppService` to QML: `PlayerBridge`, `LibraryBridge`, virtualized `TrackListModel`/`QueueListModel`, and async `ArtImageProvider` with dominant accent color propagation.

## Scope
- In: `src/app/models/player_bridge.hpp`, `src/app/models/player_bridge.cpp`, `src/app/models/library_bridge.hpp`, `src/app/models/library_bridge.cpp`, `src/app/models/track_list_model.hpp`, `src/app/models/track_list_model.cpp`, `src/app/models/queue_list_model.hpp`, `src/app/models/queue_list_model.cpp`, `src/app/models/art_image_provider.hpp`, `src/app/models/art_image_provider.cpp`, `src/app/CMakeLists.txt`, `tests/app/models_test.cpp`, `tests/CMakeLists.txt`
- Out: Full QML visual views (T8), MPRIS D-Bus adapter (T9), any Qt leakage into `src/core/`
- Reuse: `src/core/app_service.hpp` (`AppService`, `StateSnapshot`) and `src/core/cache/image_cache.hpp` (`ImageCache`) from T3/T6

## Context
- Design spec: `specs/sppoti-mvp/design.md` (Interfaces #3, Requirements R9/R10/R11, Test strategy).
- `AppService` invokes observer callbacks on background threads; `PlayerBridge` and `LibraryBridge` must marshal all `StateSnapshot` updates safely onto the Qt GUI thread via `QMetaObject::invokeMethod(this, ..., Qt::QueuedConnection)` and unsubscribe in their destructors.
- `TrackListModel` (`QAbstractListModel`) must support 10,000+ rows cleanly (roles: `trackId`, `uri`, `title`, `artist`, `album`, `durationMs`, `artUrl`, `isPlaying`) with minimal model resets.
- `ArtImageProvider` extends `QQuickAsyncImageProvider` and serves `image://art/<id>` asynchronously from `ImageCache`, updating `PlayerBridge::accentColor` (`QColor`) when the active track's artwork accent color resolves.
- Run Qt tests headlessly with `QT_QPA_PLATFORM=offscreen`.

## Acceptance criteria
- [ ] AC1 (R9): WHEN QML requests `image://art/<key>` THE SYSTEM SHALL fetch and decode artwork asynchronously via `ArtImageProvider` backed by `ImageCache` without blocking the Qt GUI thread.
- [ ] AC2 (R10): WHEN `AppService` publishes state snapshots with 10,000+ tracks THE SYSTEM SHALL marshal updates to the Qt main thread, populate `TrackListModel`/`QueueListModel`, and emit property signals on `PlayerBridge` and `LibraryBridge`.
- [ ] AC3 (R11): WHEN the active track changes and artwork accent color becomes available THE SYSTEM SHALL update `PlayerBridge::accentColor` on the Qt main thread and emit `accentColorChanged()`.
- [ ] AC4 (R10): THE SYSTEM SHALL CONTINUE TO keep `sppoti_core` free of Qt dependencies and pass all existing tests.
- Check command: `cmake --build --preset dev && QT_QPA_PLATFORM=offscreen ctest --preset dev --output-on-failure`

## Log

## Handoff
