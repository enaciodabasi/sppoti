#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string_view>
#include <utility>

#include "core/audio/audio_output.hpp"
#include "core/audio/pcm_source.hpp"
#include "core/audio/playback_backend.hpp"
#include "core/audio/ring_buffer.hpp"
#include "core/types.hpp"

namespace sppoti::core {

class AudioEngine final : public IPlaybackBackend {
public:
    AudioEngine(std::unique_ptr<IPcmSource> source, std::unique_ptr<IAudioOutput> output,
                size_t ring_capacity_frames = 16384);
    ~AudioEngine() override { stop(); }
    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    bool play(std::string_view uri, uint32_t start_pos_ms = 0) override;
    void pause() override { paused_.store(true, std::memory_order_release), source_->pause(); }
    void resume() override { paused_.store(false, std::memory_order_release), source_->resume(); }
    void stop() override;
    void seek_ms(uint32_t pos_ms) override { source_->seek_ms(pos_ms), request_flush(); }
    void set_volume(float v) override {
        volume_.store(std::clamp(v, 0.0f, 1.0f), std::memory_order_release);
    }
    void set_muted(bool muted) override { muted_.store(muted, std::memory_order_release); }
    void set_on_track_ended(std::function<void()> cb) override {
        std::lock_guard l(cb_mutex_);
        on_track_ended_ = std::move(cb);
    }
    void set_on_error(std::function<void(const AppError&)> cb) override {
        std::lock_guard l(cb_mutex_);
        on_error_ = std::move(cb);
    }

private:
    static void render_trampoline(float* out, size_t n, void* ud) {
        static_cast<AudioEngine*>(ud)->render_frames(out, n);
    }
    void render_frames(float* out, size_t frame_count);
    void request_flush() {
        flush_target_.store(ring_.write_index(), std::memory_order_release);
        flush_seq_.fetch_add(1, std::memory_order_release);
    }

    std::unique_ptr<IPcmSource> source_;
    std::unique_ptr<IAudioOutput> output_;
    RingBuffer<float> ring_;
    std::atomic<float> volume_{1.0f};
    std::atomic<bool> muted_{false};
    std::atomic<bool> paused_{false};
    std::atomic<size_t> flush_target_{0};
    std::atomic<size_t> flush_seq_{0};
    size_t consumed_flush_seq_{0};
    bool output_started_{false};
    std::mutex cb_mutex_;
    std::function<void()> on_track_ended_{};
    std::function<void(const AppError&)> on_error_{};
};

}  // namespace sppoti::core
