---
id: 0006
title: Implement AppService C++23 core facade
status: todo
tester: agy:gemini-3.8-flash-medium
writer: agy:gemini-3.8-flash-medium
reviewer: agy-pro
worktree: .wt/sppoti-0006
branch: task/0006-app-service-facade
base: main
design: specs/sppoti-mvp/design.md
requirements: R5, R6, R7, R8, R13
budget: files<=6, lines<=+600
deps: none
---

## Goal
Implement the single high-leverage `AppService` facade in `sppoti_core` that wires auth, Spotify Web API, SQLite/image caches, `PlaybackController`, and `AudioEngine`, publishing immutable `StateSnapshot` updates to UI and platform observers.

## Scope
- In: `src/core/app_service.hpp`, `src/core/app_service.cpp`, `src/core/CMakeLists.txt`, `tests/core/app_service_test.cpp`, `tests/CMakeLists.txt`
- Out: Qt/QML bridge classes (T7), QML views (T8), MPRIS adapter (T9), low-level audio/SQLite/HTTP internals (T2–T5)
- Reuse: `AudioEngine` & `PlaybackController` (T2), `LibraryDb` & `ImageCache` (T3), `OAuthClient` & `SpotifyApi` (T4), `LibrespotPcmSource` (T5)

## Context
- Design spec: `specs/sppoti-mvp/design.md` (Interfaces #2 `AppService`, Architecture, Error handling).
- Construct `AppService` via `AppServiceDeps` (injected interfaces `IAudioOutput`, `IPcmSource`, `IHttpClient`, `ISecretStore`, cache/db paths) so `app_service_test.cpp` tests the full end-to-end core flow (startup cache hydration -> background sync -> search -> play -> track-end auto-advance -> error banner -> retry) deterministically without network or audio hardware.
- Keep observer notifications lock-free of re-entrant deadlocks (copy observer list and snapshot outside internal mutex before invoking callbacks).
- Automatically hydrate cached playlists and Liked Songs from `LibraryDb` on startup before kicking off background `SpotifyApi` sync.

## Acceptance criteria
- [ ] AC1 (R8): WHEN `AppService` initializes with an existing `LibraryDb` THE SYSTEM SHALL publish cached playlists and Liked Songs in `StateSnapshot` immediately and reconcile with background `SpotifyApi` sync results.
- [ ] AC2 (R5): WHEN transport/queue commands (`playTrack`, `togglePlayPause`, `seekMs`, `nextTrack`, `previousTrack`, `enqueueTrack`, `setVolume`, `setMuted`, `setShuffle`, `cycleRepeat`) or track-ended events occur THE SYSTEM SHALL coordinate `PlaybackController` and `AudioEngine` and emit updated `StateSnapshot` objects to all subscribers.
- [ ] AC3 (R6): WHEN `refreshLibrary` or `openPlaylist` is invoked while authenticated THE SYSTEM SHALL fetch paginated Spotify Web API data, persist updates into `LibraryDb`, and update `StateSnapshot`.
- [ ] AC4 (R7): WHEN `search` or `filterLocalTracks` is invoked THE SYSTEM SHALL return remote `SearchResults` asynchronously and local FTS5 matches synchronously.
- [ ] AC5 (R13): IF auth, API, streaming, or audio output fails THEN THE SYSTEM SHALL populate `StateSnapshot::error_banner`, log structured diagnostics, and clear/recover when `retryLastError()` succeeds.
- [ ] AC6 (R5): THE SYSTEM SHALL CONTINUE TO build and pass all existing core and Rust tests.
- Check command: `cmake --build --preset dev && ctest --preset dev --output-on-failure`

## Log

## Handoff
