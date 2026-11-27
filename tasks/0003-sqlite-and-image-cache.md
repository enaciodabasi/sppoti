---
id: 0003
title: Implement SQLite FTS5 library cache and LRU artwork cache
status: todo
writer: agy-flash
reviewer: agy-pro
worktree: ../wt/sppoti-0003
branch: task/0003-sqlite-and-image-cache
base: main
design: specs/sppoti-mvp/design.md
requirements: R8, R9, R11
budget: files<=10, lines<=+850
deps: stb
---

## Goal
Implement the SQLite3 WAL+FTS5 local metadata cache for sub-300 ms startup and sub-50 ms local library filtering, plus the async bounded on-disk/in-memory LRU artwork cache with off-UI-thread dominant accent color extraction.

## Scope
- In: `src/core/cache/library_db.hpp`, `src/core/cache/library_db.cpp`, `src/core/cache/image_cache.hpp`, `src/core/cache/image_cache.cpp`, `src/core/cache/accent_color.hpp`, `src/core/cache/accent_color.cpp`, `src/core/CMakeLists.txt`, `tests/core/library_db_test.cpp`, `tests/core/image_cache_test.cpp`, `tests/CMakeLists.txt`
- Out: Spotify Web API fetching (T4), `AppService` wiring (T6), Qt `ArtImageProvider` (T7)
- Reuse: `src/core/types.hpp` domain structs and CMake/GoogleTest setup from T1; system `sqlite3` via `pkg-config`

## Context
- Design spec: `specs/sppoti-mvp/design.md` (Requirements R8/R9/R11, Data model).
- Use the exact SQLite schema in `specs/sppoti-mvp/design.md` (`meta`, `tracks`, `playlists`, `playlist_tracks`, `tracks_fts` with triggers, WAL mode, prepared statements, transactions for bulk upserts).
- `ImageCache` accepts an injected `FetchFn` (`std::function<std::expected<std::vector<uint8_t>, AppError>(std::string_view url)>`) so tests verify deduplication, corrupt-file recovery, and LRU byte-cap eviction without real HTTP.
- Use `stb_image.h` (single-header, pure C++23, zero Qt dependency) to decode cached PNG/JPEG bytes on a worker thread and compute a legible dark-UI dominant accent RGB color (filtering near-black/near-white low-saturation pixels), persisted alongside the artwork index entry.

## Acceptance criteria
- [ ] AC1 (R8): WHEN `LibraryDb` loads 10,000 cached tracks and playlists from SQLite on disk THE SYSTEM SHALL return playlists and Liked Songs in under 300 ms and execute `tracks_fts` prefix/substring local search queries in under 50 ms.
- [ ] AC2 (R9): WHEN multiple concurrent callers request the same artwork URL THE SYSTEM SHALL deduplicate in-flight fetches to a single download, cache bytes in memory and on disk under the configured cache directory, and evict least-recently-used entries when total size exceeds the configured byte cap (default 256 MB).
- [ ] AC3 (R11): WHEN artwork bytes are cached or decoded THE SYSTEM SHALL extract a deterministic dominant accent RGB color off the UI thread and fall back gracefully on corrupt/unreadable image bytes.
- [ ] AC4 (R8): THE SYSTEM SHALL CONTINUE TO build and pass all existing core tests.
- Check command: `cmake --build --preset dev && ctest --preset dev --output-on-failure`

## Log

## Handoff
