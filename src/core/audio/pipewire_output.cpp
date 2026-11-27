#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

#include "core/audio/audio_output.hpp"

namespace sppoti::core {
namespace {

using namespace std::chrono_literals;

class PipeWireOutput final : public IAudioOutput {
public:
    PipeWireOutput() {
        static std::once_flag once;
        std::call_once(once, [] { pw_init(nullptr, nullptr); });
        events_.version = PW_VERSION_STREAM_EVENTS;
        events_.state_changed = &PipeWireOutput::on_state_changed;
        events_.process = &PipeWireOutput::on_process;
    }
    ~PipeWireOutput() override { stop(); }
    void set_render_callback(RenderCallback cb, void* ud) override {
        render_ud_.store(ud, std::memory_order_release),
            render_cb_.store(cb, std::memory_order_release);
    }
    void set_error_callback(ErrorCallback cb) override {
        std::lock_guard l(mutex_);
        error_cb_ = std::move(cb);
    }
    uint32_t sample_rate() const override { return kAudioSampleRate; }
    uint32_t channels() const override { return kAudioChannels; }
    bool start() override {
        if (active_.load(std::memory_order_acquire)) return true;
        loop_ = pw_thread_loop_new("sppoti-pw", nullptr);
        if (!loop_ || pw_thread_loop_start(loop_) < 0) return stop(), false;
        {
            std::lock_guard l(mutex_);
            pending_err_.reset(), retry_connect_ = false;
            backoff_reset_.store(false, std::memory_order_release);
            active_.store(true, std::memory_order_release);
        }
        pw_thread_loop_lock(loop_);
        const bool ok = connect_locked();
        pw_thread_loop_unlock(loop_);
        if (!ok) return stop(), false;
        reconnect_ = std::thread(&PipeWireOutput::reconnect_loop, this);
        return true;
    }
    void stop() override {
        {
            std::lock_guard l(mutex_);
            if (!active_.exchange(false, std::memory_order_acq_rel) && !loop_) return;
            pending_err_.reset(), retry_connect_ = false;
            backoff_reset_.store(false, std::memory_order_release);
        }
        cv_.notify_all();
        if (reconnect_.joinable()) reconnect_.join();
        if (!loop_) return;
        pw_thread_loop_lock(loop_);
        destroy_stream_locked();
        pw_thread_loop_unlock(loop_);
        pw_thread_loop_stop(loop_);
        pw_thread_loop_destroy(std::exchange(loop_, nullptr));
    }

private:
    void destroy_stream_locked() {
        if (!stream_) return;
        suppress_disconnect_.store(true, std::memory_order_release);
        pw_stream_destroy(std::exchange(stream_, nullptr));
        suppress_disconnect_.store(false, std::memory_order_release);
    }
    bool connect_locked() {
        destroy_stream_locked();
        auto* props = pw_properties_new(PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY,
                                        "Playback", PW_KEY_APP_NAME, "Sppoti", nullptr);
        stream_ = pw_stream_new_simple(pw_thread_loop_get_loop(loop_), "sppoti-audio", props,
                                       &events_, this);
        if (!stream_) return false;
        uint8_t pod[512];
        spa_pod_builder b{};
        spa_pod_builder_init(&b, pod, sizeof(pod));
        spa_audio_info_raw info{SPA_AUDIO_FORMAT_F32_LE,
                                0,
                                kAudioSampleRate,
                                kAudioChannels,
                                {SPA_AUDIO_CHANNEL_FL, SPA_AUDIO_CHANNEL_FR}};
        const spa_pod* p[1] = {spa_format_audio_raw_build(&b, SPA_PARAM_EnumFormat, &info)};
        const auto flags = static_cast<pw_stream_flags>(
            PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS | PW_STREAM_FLAG_RT_PROCESS);
        return pw_stream_connect(stream_, PW_DIRECTION_OUTPUT, PW_ID_ANY, flags, p, 1) >= 0;
    }
    static void on_state_changed(void* d, pw_stream_state old, pw_stream_state st, const char* e) {
        auto* s = static_cast<PipeWireOutput*>(d);
        if (st == PW_STREAM_STATE_STREAMING || st == PW_STREAM_STATE_PAUSED) {
            s->backoff_reset_.store(true, std::memory_order_release);
        } else if (!s->suppress_disconnect_.load(std::memory_order_acquire) &&
                   (st == PW_STREAM_STATE_ERROR ||
                    (st == PW_STREAM_STATE_UNCONNECTED && old != PW_STREAM_STATE_UNCONNECTED))) {
            std::lock_guard l(s->mutex_);
            if (!s->active_.load(std::memory_order_acquire)) return;
            s->pending_err_ = AppError{-1, e ? e : "PipeWire stream disconnected", true};
            s->cv_.notify_one();
        }
    }
    static void on_process(void* d) {
        auto* s = static_cast<PipeWireOutput*>(d);
        pw_buffer* b = pw_stream_dequeue_buffer(s->stream_);
        if (!b) return;
        constexpr uint32_t kStride = sizeof(float) * kAudioChannels;
        if (auto* dst = static_cast<float*>(b->buffer->datas[0].data)) {
            uint32_t n = b->buffer->datas[0].maxsize / kStride;
            if (b->requested > 0 && b->requested < n) n = static_cast<uint32_t>(b->requested);
            if (auto cb = s->render_cb_.load(std::memory_order_acquire))
                cb(dst, n, s->render_ud_.load(std::memory_order_acquire));
            else
                std::fill_n(dst, n * kAudioChannels, 0.0f);
            b->buffer->datas[0].chunk->offset = 0, b->buffer->datas[0].chunk->stride = kStride;
            b->buffer->datas[0].chunk->size = n * kStride, b->size = n;
        }
        pw_stream_queue_buffer(s->stream_, b);
    }
    void reconnect_loop() {
        auto backoff = 500ms;
        for (std::unique_lock l(mutex_); active_.load(std::memory_order_acquire);) {
            cv_.wait(l, [&] {
                return !active_.load(std::memory_order_acquire) || pending_err_ || retry_connect_;
            });
            if (!active_.load(std::memory_order_acquire)) break;
            auto err = std::exchange(pending_err_, std::nullopt);
            retry_connect_ = false;
            auto cb = error_cb_;
            l.unlock();
            if (err && cb) cb(*err);
            if (backoff_reset_.exchange(false, std::memory_order_acq_rel)) backoff = 500ms;
            l.lock();
            if (cv_.wait_for(l, backoff, [&] { return !active_.load(std::memory_order_acquire); }))
                break;
            backoff = std::min(backoff * 2, 5000ms), l.unlock();
            bool ok = false;
            if (active_.load(std::memory_order_acquire)) {
                pw_thread_loop_lock(loop_);
                ok = connect_locked();
                pw_thread_loop_unlock(loop_);
            }
            l.lock();
            if (!ok && active_.load(std::memory_order_acquire)) retry_connect_ = true;
        }
    }

    pw_thread_loop* loop_{nullptr};
    pw_stream* stream_{nullptr};
    pw_stream_events events_{};
    std::atomic<RenderCallback> render_cb_{nullptr};
    std::atomic<void*> render_ud_{nullptr};
    std::atomic<bool> active_{false}, backoff_reset_{false}, suppress_disconnect_{false};
    std::mutex mutex_;
    std::condition_variable cv_;
    std::optional<AppError> pending_err_{};
    bool retry_connect_{false};
    ErrorCallback error_cb_{};
    std::thread reconnect_;
};
}  // namespace
std::unique_ptr<IAudioOutput> make_pipewire_output() { return std::make_unique<PipeWireOutput>(); }
}  // namespace sppoti::core
