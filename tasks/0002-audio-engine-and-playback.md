---
id: 0002
title: Implement lock-free PipeWire audio engine and playback controller
status: review
writer: agy-flash
reviewer: agy-pro
worktree: .wt/sppoti-0002
branch: task/0002-audio-engine-and-playback
base: main
design: specs/sppoti-mvp/design.md
requirements: R3, R5
budget: files<=14, lines<=+950
deps: libpipewire-0.3, PkgConfig
---

## Goal
Build the pure C++23 real-time audio pipeline (lock-free SPSC ring buffer, `IAudioOutput` + native PipeWire backend, `IPcmSource`, `AudioEngine`) and deterministic `PlaybackController` queue/transport state machine.

## Scope
- In: `src/core/audio/ring_buffer.hpp`, `src/core/audio/audio_output.hpp`, `src/core/audio/pipewire_output.cpp`, `src/core/audio/pcm_source.hpp`, `src/core/audio/audio_engine.hpp`, `src/core/audio/audio_engine.cpp`, `src/core/playback/playback_controller.hpp`, `src/core/playback/playback_controller.cpp`, `src/core/CMakeLists.txt`, `tests/core/ring_buffer_test.cpp`, `tests/core/audio_engine_test.cpp`, `tests/core/playback_controller_test.cpp`, `tests/CMakeLists.txt`
- Out: `crates/sp_bridge/` (`librespot` integration is T5), Spotify Web API/OAuth (T4), Qt/QML files
- Reuse: `src/core/types.hpp` domain structs (`Track`, `QueueState`, `PlaybackState`, `RepeatMode`, `AppError`) and CMake/GoogleTest setup from T1

## Context
- Design spec: `specs/sppoti-mvp/design.md` (Requirements R3/R5, Architecture, Error handling).
- `libpipewire-0.3` is already installed on the host via `pkg-config`.
- Real-time safety constraint: `RingBuffer<float>` uses power-of-two capacity and `std::atomic<size_t>` acquire/release indices; the PipeWire `on_process` callback must perform zero heap allocations, zero mutex locks, and zero blocking syscalls (apply atomic perceptual cubic volume gain `v^3` and mute flag directly when copying frames).
- Provide `NullAudioOutput` (test double implementing `IAudioOutput`) and `SyntheticPcmSource` (test double implementing `IPcmSource`) so all unit/stress tests run deterministically without a live PipeWire daemon or network.
- On PipeWire disconnect/error callback, transition cleanly without crashing and trigger reconnect backoff (0.5s to 5s).

## Acceptance criteria
- [x] AC1 (R3): WHILE audio is playing THE SYSTEM SHALL transfer 44.1 kHz stereo float32 PCM through a lock-free SPSC ring buffer to `IAudioOutput` (`PipeWireOutput` in production, `NullAudioOutput` in tests) with zero heap allocation or mutex locking on the audio render callback, supporting cubic volume scaling, mute, pause, resume, and seek buffer flush.
- [x] AC2 (R5): WHEN play, pause, resume, seek, next, previous, enqueue, reorder/clear queue, shuffle, or repeat is invoked on `PlaybackController` THE SYSTEM SHALL update queue and playback state deterministically and publish an updated `PlaybackState`/`QueueState` snapshot to observers.
- [x] AC3 (R3): THE SYSTEM SHALL pass concurrent SPSC ring-buffer stress tests (wraparound, full/empty boundaries, underrun silence fill) without data corruption or race conditions.
- [x] AC4 (R5): THE SYSTEM SHALL CONTINUE TO build and pass all T1 scaffold and type tests.
- Check command: `cmake --build --preset dev && ctest --preset dev --output-on-failure`

## Log
- 2026-11-27 setup orchestrator -> .git is read-only in sandbox; running in /home/naci/projects/personal/sppoti without worktree/commits (user commits on task/0002-audio-engine-and-playback)
- 2026-11-27 tests-first tester/flash -> wrote ring_buffer_test.cpp (86L), audio_engine_test.cpp (98L), playback_controller_test.cpp (115L); 0/10 expected compile failures; clang-format pass
- 2026-11-27 implement writer/agy-flash -> done (10 impl/CMake files, 25/25 CTest pass, 0 warnings, clang-format pass, +931 net lines)
- 2026-11-27 test-run tester/flash -> pass 25/25 (clean build 0 warnings, clang-format pass, zero Qt deps verified)
- 2026-11-27 budget orchestrator -> within budget (13 files <= 14, +931 net lines <= +950, test:code 0.5)
- 2026-11-27 simplify writer/agy-flash -> removed dead on_error_ field and 4 redundant guards (+930 net lines <= +950), 25/25 CTest pass, 0 warnings
- 2026-11-27 test-run tester/flash -> pass 25/25 post-simplify (0 warnings, clang-format pass)
- 2026-11-27 review-1 reviewer-pro/pro -> CHANGES_REQUESTED (4 blocking: SPSC flush race, PipeWire reconnect loop & destroy thrashing, concurrent seek-flush tests; 4 minor: stop() reset, cacheline align, toggle TOCTOU, queue edge-case tests)
- 2026-11-27 fix-review-1 tester+writer -> fixed all 4 blocking + 4 minor findings (consumer-side SPSC flush, PipeWire reconnect retry + destroy guard + stop reset, alignas(64), single-lock toggle, concurrent stress & queue edge tests)
- 2026-11-27 test-run tester/flash -> pass 26/26 (clean build 0 warnings, clang-format pass); budget 13 files <= 14, +1037 net lines (+87 over +950, justified by round-1 review fixes & stress/edge tests)
- 2026-11-27 review-2 reviewer-pro/pro -> APPROVE (status left at review because .git is read-only and tree is uncommitted)

## Handoff
- State: Approved by reviewer-pro; 13 T2 files uncommitted in /home/naci/projects/personal/sppoti because .git is read-only in sandbox.
- Next step: Commit on branch `task/0002-audio-engine-and-playback` from host shell, then merge into `main`.
