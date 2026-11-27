---
id: 0002
title: Implement lock-free PipeWire audio engine and playback controller
status: todo
writer: agy-flash
reviewer: agy-pro
worktree: ../wt/sppoti-0002
branch: task/0002-audio-engine-and-playback
base: main
design: specs/sppoti-mvp/design.md
requirements: R3, R5
budget: files<=14, lines<=+950
deps: none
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
- [ ] AC1 (R3): WHILE audio is playing THE SYSTEM SHALL transfer 44.1 kHz stereo float32 PCM through a lock-free SPSC ring buffer to `IAudioOutput` (`PipeWireOutput` in production, `NullAudioOutput` in tests) with zero heap allocation or mutex locking on the audio render callback, supporting cubic volume scaling, mute, pause, resume, and seek buffer flush.
- [ ] AC2 (R5): WHEN play, pause, resume, seek, next, previous, enqueue, reorder/clear queue, shuffle, or repeat is invoked on `PlaybackController` THE SYSTEM SHALL update queue and playback state deterministically and publish an updated `PlaybackState`/`QueueState` snapshot to observers.
- [ ] AC3 (R3): THE SYSTEM SHALL pass concurrent SPSC ring-buffer stress tests (wraparound, full/empty boundaries, underrun silence fill) without data corruption or race conditions.
- [ ] AC4 (R5): THE SYSTEM SHALL CONTINUE TO build and pass all T1 scaffold and type tests.
- Check command: `cmake --build --preset dev && ctest --preset dev --output-on-failure`

## Log

## Handoff
