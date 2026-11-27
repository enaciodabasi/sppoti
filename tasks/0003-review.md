# Task 0003 Review — Round 1

- **Date:** 2026-11-27
- **Task:** `tasks/0003-sqlite-and-image-cache.md`
- **Reviewer:** `reviewer-pro`
- **Verdict:** `CHANGES_REQUESTED`
- **Budget:** +174 line overrun (+1024 vs +850, 10 files <= 10) is **justified** by replacing offline-unavailable `stb_image` with `libpng`/`libjpeg`/`libcrypto` C APIs, SQLite WAL/FTS5 triggers, and async LRU worker pool; no bloat found.

## Blocking Findings

1. **`src/core/cache/image_cache.cpp:141`** — Use-after-move in aggregate initialization (`std::move(*fetched)` evaluates before `extract_accent_color(*fetched)` per `[dcl.init.list]/4`), so `extract_accent_color` always receives an empty buffer and `ImageCache` always stores `kDefaultAccentColor` (breaks AC3).
   - **Fix:** Compute `extract_accent_color(*fetched)` before moving `*fetched` into `CachedImage`.

2. **`tests/core/image_cache_test.cpp:85`** — `ImageCacheTest` never asserts that `ImageCache::get_async` extracts and persists a non-default accent color (letting the `image_cache.cpp:141` bug pass), and `decode_jpeg` (`accent_color.cpp:58-87`) has zero valid or corrupt JPEG test coverage.
   - **Fix:** Assert non-default accent extraction/persistence via `get_async` and add valid + corrupt JPEG tests.

3. **`src/core/cache/library_db.cpp:22`** — `err_of(sqlite3* db)` calls `sqlite3_errcode(db)` before null-checking `db`, and `LibraryDb` methods do not check `db_ == nullptr` on moved-from instances; system `libsqlite3` lacks `SQLITE_ENABLE_API_ARMOR`, so `nullptr` (e.g., OOM in `sqlite3_open_v2` or moved-from use) segfaults.
   - **Fix:** Guard `if (!db)` in `err_of` and `!db_` in `exec_sql`/`prep_bind`.

## Minor Findings

1. **`src/core/cache/accent_color.cpp:47`** — `decode_png` calls `png_read_update_info` without `png_set_interlace_handling(png)` beforehand, which `libpng` requires before `png_read_update_info` when reading Adam7 interlaced PNGs with `png_read_image`.
   - **Fix:** Call `png_set_interlace_handling(png)` before `png_read_update_info(png, info)`.

2. **`src/core/cache/accent_color.cpp:74`** — `decode_jpeg` enforces `w <= 8192 && h <= 8192` only after `jpeg_start_decompress`, allowing crafted large-dimension progressive JPEGs to allocate oversized internal coefficient buffers first.
   - **Fix:** Check `c.image_width`/`c.image_height` against `1..8192` right after `jpeg_read_header`.

3. **`src/core/cache/accent_color.cpp:32`** — `sl->p + len > sl->n` in the PNG read callback risks unsigned wraparound on huge `len`.
   - **Fix:** Use `len > sl->n - sl->p`.

4. **`src/core/cache/image_cache.cpp:192`** — `save_disk` leaks `.img.tmp` when `out.write` fails, does not explicitly `out.close()`/check flush before `rename`, and writes+evicts when `max_disk_bytes_ == 0`.
   - **Fix:** Check `out.close()`, remove `tmp` on write/close failure, and skip disk caching if `max_disk_bytes_ == 0`.

5. **`src/core/cache/library_db.cpp:195`** — `load_liked_tracks()` selects all rows from `tracks`, so tracks inserted only via `replace_playlist_tracks()` will also be returned as liked tracks unless distinguished (uncertain whether T6 intends `tracks` to be liked-only or needs a column/sentinel within the `design.md` schema).
   - **Fix:** Clarify or distinguish liked tracks via `added_at` or a dedicated sentinel if T6 loads both independently.

6. **`src/core/cache/library_db.cpp:69`** — `LibraryDb` has no internal mutex; while SQLite `THREADSAFE=1` serializes single statements, concurrent `in_tx` (`BEGIN IMMEDIATE`) or `err_of` calls from multiple threads on one `LibraryDb` instance will fail or race.
   - **Fix:** Document external synchronization requirement or guard `db_` with a mutex if shared across T6 threads.
