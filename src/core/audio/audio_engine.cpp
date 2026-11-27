#include "core/audio/audio_engine.hpp"

#include <span>

namespace sppoti::core {

AudioEngine::AudioEngine(std::unique_ptr<IPcmSource> source, std::unique_ptr<IAudioOutput> output,
                         size_t ring_capacity_frames)
    : source_(std::move(source)),
      output_(std::move(output)),
      ring_(ring_capacity_frames * kAudioChannels) {
    auto call = [this](auto& slot, auto&&... a) {
        std::unique_lock l(cb_mutex_);
        if (auto cb = slot) l.unlock(), cb(std::forward<decltype(a)>(a)...);
    };
    auto emit_err = [call, this](const AppError& err) { call(on_error_, err); };
    output_->set_render_callback(&AudioEngine::render_trampoline, this);
    output_->set_error_callback(emit_err);
    source_->set_callbacks([this](std::span<const float> s) { ring_.push(s); },
                           [call, this] { call(on_track_ended_); }, emit_err);
}
bool AudioEngine::play(std::string_view uri, uint32_t start_pos_ms) {
    paused_.store(false, std::memory_order_release);
    if (!output_started_ && !(output_started_ = output_->start())) return false;
    const bool ok = source_->open(uri, start_pos_ms);
    request_flush();
    return ok;
}
void AudioEngine::stop() {
    paused_.store(true, std::memory_order_release);
    if (source_) source_->stop();
    if (output_ && std::exchange(output_started_, false)) output_->stop();
    ring_.clear();
    consumed_flush_seq_ = flush_seq_.load(std::memory_order_acquire);
}
void AudioEngine::render_frames(float* out, size_t frames) {
    const size_t seq = flush_seq_.load(std::memory_order_acquire);
    if (seq != consumed_flush_seq_) {
        ring_.discard_up_to(flush_target_.load(std::memory_order_acquire));
        consumed_flush_seq_ = seq;
    }
    const size_t total = frames * kAudioChannels;
    if (paused_.load(std::memory_order_acquire)) {
        std::fill_n(out, total, 0.0f);
        return;
    }
    const size_t popped = ring_.pop(std::span<float>{out, total});
    if (popped < total) std::fill_n(out + popped, total - popped, 0.0f);
    const float v = volume_.load(std::memory_order_acquire);
    const float gain = muted_.load(std::memory_order_acquire) ? 0.0f : (v * v * v);
    if (gain != 1.0f)
        for (size_t i = 0; i < popped; ++i) out[i] = gain == 0.0f ? 0.0f : out[i] * gain;
}

}  // namespace sppoti::core
