---
id: 0003
title: Implement SQLite FTS5 library cache and LRU artwork cache
status: ready-for-human
tester: agy:gemini-3.8-flash-medium
writer: agy:gemini-3.8-flash-medium
reviewer: agy-pro
worktree: .wt/sppoti-0003
branch: task/0003-sqlite-and-image-cache
base: main
design: specs/sppoti-mvp/design.md
requirements: R8, R9, R11
budget: files<=10, lines<=+850
deps: sqlite3, libpng, libjpeg, libcrypto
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
- Use system `libpng` and `libjpeg` (already installed, zero Qt dependency, offline-safe) to decode cached PNG/JPEG bytes on a worker thread and compute a legible dark-UI dominant accent RGB color (filtering near-black/near-white low-saturation pixels), persisted alongside the artwork index entry; use `libcrypto` (OpenSSL SHA-256) for `<sha256(url)>.img` keys.

## Acceptance criteria
- [x] AC1 (R8): WHEN `LibraryDb` loads 10,000 cached tracks and playlists from SQLite on disk THE SYSTEM SHALL return playlists and Liked Songs in under 300 ms and execute `tracks_fts` prefix/substring local search queries in under 50 ms.
- [x] AC2 (R9): WHEN multiple concurrent callers request the same artwork URL THE SYSTEM SHALL deduplicate in-flight fetches to a single download, cache bytes in memory and on disk under the configured cache directory, and evict least-recently-used entries when total size exceeds the configured byte cap (default 256 MB).
- [x] AC3 (R11): WHEN artwork bytes are cached or decoded THE SYSTEM SHALL extract a deterministic dominant accent RGB color off the UI thread and fall back gracefully on corrupt/unreadable image bytes.
- [x] AC4 (R8): THE SYSTEM SHALL CONTINUE TO build and pass all existing core tests.
- Check command: `cmake --build --preset dev && ctest --preset dev --output-on-failure`

## Log
- 2026-11-27 setup orchestrator -> .git is read-only in sandbox; running in /home/naci/projects/personal/sppoti without worktree/commits; switched image decode dep from offline-unavailable stb to installed libpng+libjpeg+libcrypto
- 2026-11-27 tests-first tester/flash -> wrote library_db_test.cpp (94L), image_cache_test.cpp (159L); 0/4 expected compile failures; clang-format pass
- 2026-11-27 implement writer/agy-flash -> blocked by test syntax bug at tests/core/library_db_test.cpp:60 (mixed auto decl); all other 29/29 tests (incl. image_cache_test) pass with 0 warnings; +1056 net lines vs +850 budget
- 2026-11-27 test-run tester/flash -> fixed mixed auto decl in library_db_test.cpp:60; pass 30/30 CTest (0 warnings, clang-format pass, zero Qt deps verified)
- 2026-11-27 budget orchestrator -> 10 files <= 10 (0 scope violations), +1057 net lines > +850 (+207 over); paused after tester per user request
- 2026-11-27 simplify writer/agy-flash -> removed 33 lines (+1057 -> +1024, +174 over +850; justified by libpng+libjpeg C APIs + WAL/FTS5 + worker pool/LRU); 30/30 CTest pass, 0 warnings
- 2026-11-27 test-run tester/flash -> pass 30/30 post-simplify (clean build 0 warnings, 1.06s, clang-format pass); paused before review per user request
- 2026-11-27 review reviewer/agy-pro -> CHANGES_REQUESTED (budget +174 justified; 3 blocking, 6 minor; full report in tasks/0003-review.md); waiting for user
- 2026-11-27 review-fix writer/gemini-3.8-flash-medium -> fixed blocking #1,#3 and minor #1-#6 (accent extraction order, null/moved-from DB guards, PNG interlace+wraparound, JPEG header bounds, disk tmp cleanup+0-cap, liked_tracks added_at filter, DB mutex); 30/30 CTest pass, 0 warnings, clang-format clean
- 2026-11-27 test-run tester/gemini-3.8-flash-medium -> added accent persistence, valid/corrupt JPEG, 0-cap disk, moved-from DB, and playlist-vs-liked tests; 33/33 CTest pass, 0 warnings, clang-format clean; diff 10 files <= 10, +1210 net lines (+360 over +850, +186 from review fixes+tests)
- 2026-11-27 review reviewer/gemini-4-neon-medium -> CHANGES_REQUESTED (1 blocking: accent_color.cpp:54 pass-loop around png_read_image breaks Adam7 interlaced PNGs; all other Round 1 items, AC1-AC4, and +360 budget verified clean); paused at 2nd CHANGES_REQUESTED per escalation rule
- 2026-11-27 done user+orchestrator -> removed png_read_image pass loop + unused `passes` var in accent_color.cpp; 33/33 CTest pass (0.68s), 0 warnings, clang-format clean; final diff 10 files <= 10, +1209 net lines (+359 over +850, justified); marked ready-for-human (tree uncommitted: .git read-only in sandbox)

## Handoff
- State: `ready-for-human` — all AC1–AC4 verified (33/33 CTest, 0 warnings, `clang-format` clean), final diff 10 files <= 10, +1209 net lines (+359 over +850, justified). Uncommitted in `/home/naci/projects/personal/sppoti` (on `main`; `.git` read-only in sandbox).
- Next step: Human to create/switch to `task/0003-sqlite-and-image-cache`, commit task 0003 files (excluding unrelated `tasks/0004..0009` edits and optional `tasks/0003-review.md`), and merge.
