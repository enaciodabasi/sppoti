---
id: 0005
title: Implement Rust librespot C-FFI bridge and C++ PCM source
status: todo
tester: agy:gemini-3.8-flash-medium
writer: agy:gemini-3.8-flash-medium
reviewer: agy-pro
worktree: .wt/sppoti-0005
branch: task/0005-librespot-ffi-bridge
base: main
design: specs/sppoti-mvp/design.md
requirements: R4, R13
budget: files<=10, lines<=+750
deps: librespot, tokio, libc
---

## Goal
Replace the T1 `crates/sp_bridge/` stub with a real `librespot`-backed Rust static library implementing `sp_bridge.h` and wire `LibrespotPcmSource` in `sppoti_core` to feed decrypted 44.1 kHz stereo `f32` PCM into `AudioEngine`.

## Scope
- In: `crates/sp_bridge/Cargo.toml`, `crates/sp_bridge/src/lib.rs`, `crates/sp_bridge/src/sink.rs`, `crates/sp_bridge/include/sp_bridge.h`, `src/core/audio/librespot_source.hpp`, `src/core/audio/librespot_source.cpp`, `src/core/CMakeLists.txt`, `tests/core/librespot_source_test.cpp`, `tests/CMakeLists.txt`
- Out: `AudioEngine` ring buffer / PipeWire implementation (T2), `AppService` orchestration (T6), Qt/QML UI
- Reuse: `src/core/audio/pcm_source.hpp` (`IPcmSource`) from T2 and `crates/sp_bridge/include/sp_bridge.h` C ABI from T1

## Context
- Design spec: `specs/sppoti-mvp/design.md` (Requirements R4/R13, Architecture, Interfaces #1, Risks).
- `crates/sp_bridge/` owns a dedicated Tokio runtime on a background worker thread; every exported `extern "C"` function must catch panics (`std::panic::catch_unwind`), validate null pointers/UTF-8, and never unwind across FFI.
- Implement a custom `librespot` audio sink (`sink.rs`) that converts decoded samples to interleaved stereo `f32` at 44.1 kHz and invokes `SpPcmCallback`, and maps `librespot` player/session events (`TrackChanged`/`Playing`/`EndOfTrack`/`Unavailable`/auth errors) to `SpEventCallback`.
- Never log Spotify OAuth access tokens or raw credentials.
- In `tests/core/librespot_source_test.cpp` and Rust unit tests, verify lifecycle safety (create/destroy, invalid URI, unauthenticated load, callback error propagation, and clean teardown) without requiring live Spotify Premium credentials in CI.

## Acceptance criteria
- [ ] AC1 (R4): WHEN a Spotify track URI is loaded with a valid Premium OAuth session THE SYSTEM SHALL authenticate the `librespot` session, decrypt and decode the stream via the custom PCM sink into `SpPcmCallback`, and emit `SP_EVENT_TRACK_READY`, position updates, and `SP_EVENT_TRACK_ENDED` to `LibrespotPcmSource`.
- [ ] AC2 (R4): WHEN pause, resume, seek, or stop is invoked on `LibrespotPcmSource` THE SYSTEM SHALL forward the command safely across the C FFI boundary and handle clean shutdown via `sp_bridge_destroy` without hangs or leaks.
- [ ] AC3 (R13): IF an invalid URI, null argument, non-Premium/auth failure, or session disconnect occurs THEN THE SYSTEM SHALL return a non-zero error code or emit `SP_EVENT_ERROR`/`SP_EVENT_DISCONNECTED` without panicking across FFI or crashing `sppoti_core`.
- [ ] AC4 (R4): THE SYSTEM SHALL CONTINUE TO build and pass all existing C++ and Rust tests.
- Check command: `cmake --build --preset dev && ctest --preset dev --output-on-failure && cargo test --manifest-path crates/sp_bridge/Cargo.toml`

## Log

## Handoff
