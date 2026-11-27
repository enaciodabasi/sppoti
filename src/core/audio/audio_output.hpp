#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

#include "core/types.hpp"

namespace sppoti::core {

inline constexpr uint32_t kAudioSampleRate = 44100;
inline constexpr uint32_t kAudioChannels = 2;

class IAudioOutput {
public:
    using RenderCallback = void (*)(float* interleaved_lr, size_t frame_count, void* userdata);
    using ErrorCallback = std::function<void(const AppError&)>;
    virtual ~IAudioOutput() = default;
    virtual void set_render_callback(RenderCallback cb, void* userdata) = 0;
    virtual void set_error_callback(ErrorCallback cb) = 0;
    virtual bool start() = 0;
    virtual void stop() = 0;
    virtual uint32_t sample_rate() const = 0;
    virtual uint32_t channels() const = 0;
};

class NullAudioOutput final : public IAudioOutput {
public:
    void set_render_callback(RenderCallback cb, void* ud) override { render_cb_ = cb, ud_ = ud; }
    void set_error_callback(ErrorCallback cb) override { error_cb_ = std::move(cb); }
    bool start() override { return true; }
    void stop() override {}
    uint32_t sample_rate() const override { return kAudioSampleRate; }
    uint32_t channels() const override { return kAudioChannels; }
    std::vector<float> pull_frames(size_t frames) {
        std::vector<float> buf(frames * kAudioChannels, 0.0f);
        if (render_cb_) render_cb_(buf.data(), frames, ud_);
        return buf;
    }
    void simulate_disconnect(const AppError& err) {
        if (error_cb_) error_cb_(err);
    }

private:
    RenderCallback render_cb_{nullptr};
    void* ud_{nullptr};
    ErrorCallback error_cb_{};
};

std::unique_ptr<IAudioOutput> make_pipewire_output();

}  // namespace sppoti::core
