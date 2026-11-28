#include "core/audio/librespot_source.hpp"

namespace sppoti::core {

LibrespotPcmSource::LibrespotPcmSource(const char* cache_dir) {
    handle_ = sp_bridge_create(cache_dir, on_pcm_bridge, on_event_bridge, this);
}

LibrespotPcmSource::~LibrespotPcmSource() {
    if (handle_) {
        sp_bridge_destroy(handle_);
        handle_ = nullptr;
    }
}

void LibrespotPcmSource::set_callbacks(PcmCallback p, EndCallback e, ErrorCallback err) {
    std::lock_guard lock(mutex_);
    on_pcm_ = std::move(p);
    on_end_ = std::move(e);
    on_error_ = std::move(err);
}

void LibrespotPcmSource::emit_error(int32_t code, std::string msg, bool rec) {
    ErrorCallback cb;
    {
        std::lock_guard lock(mutex_);
        cb = on_error_;
    }
    if (cb) {
        cb(AppError{.code = code, .message = std::move(msg), .recoverable = rec});
    }
}

bool LibrespotPcmSource::connect_oauth(std::string_view access_token) {
    if (!handle_ || access_token.empty()) return false;
    authenticated_.store(false, std::memory_order_release);
    std::string tok(access_token);
    return sp_bridge_connect_oauth(handle_, tok.c_str()) == 0;
}

bool LibrespotPcmSource::connect_streaming() {
    if (!handle_) return false;
    authenticated_.store(false, std::memory_order_release);
    return sp_bridge_connect_streaming(handle_) == 0;
}

bool LibrespotPcmSource::open(std::string_view uri, uint32_t start_pos_ms) {
    if (!authenticated_.load(std::memory_order_acquire)) {
        emit_error(-1, "Not authenticated with Spotify");
        return false;
    }
    if (!handle_ || uri.empty()) {
        emit_error(-1, "Invalid Spotify track URI or uninitialized bridge", false);
        return false;
    }
    std::string uri_str(uri);
    const int32_t res = sp_bridge_load_track(handle_, uri_str.c_str(), start_pos_ms, true);
    if (res != 0) {
        emit_error(res, "Failed to load Spotify track URI: " + uri_str);
        return false;
    }
    return true;
}

void LibrespotPcmSource::pause() {
    if (handle_) sp_bridge_pause(handle_);
}
void LibrespotPcmSource::resume() {
    if (handle_) sp_bridge_resume(handle_);
}
void LibrespotPcmSource::seek_ms(uint32_t pos) {
    if (handle_) sp_bridge_seek(handle_, pos);
}
void LibrespotPcmSource::stop() {
    if (handle_) sp_bridge_stop(handle_);
}

void LibrespotPcmSource::on_pcm_bridge(const float* frames, size_t count, void* ud) {
    if (!ud || !frames || count == 0) return;
    auto* self = static_cast<LibrespotPcmSource*>(ud);
    PcmCallback cb;
    {
        std::lock_guard lock(self->mutex_);
        cb = self->on_pcm_;
    }
    if (cb) cb(std::span<const float>(frames, count * 2));
}

void LibrespotPcmSource::on_event_bridge(SpEventType type, int32_t code, uint32_t, const char* msg,
                                         void* ud) {
    if (!ud) return;
    auto* self = static_cast<LibrespotPcmSource*>(ud);
    if (type == SP_EVENT_SESSION_READY) {
        self->authenticated_.store(true, std::memory_order_release);
    } else if (type == SP_EVENT_TRACK_ENDED) {
        EndCallback end_cb;
        {
            std::lock_guard lock(self->mutex_);
            end_cb = self->on_end_;
        }
        if (end_cb) end_cb();
    } else if (type == SP_EVENT_DISCONNECTED) {
        self->authenticated_.store(false, std::memory_order_release);
        self->emit_error(code, msg ? msg : "Session disconnected");
    } else if (type == SP_EVENT_ERROR) {
        self->emit_error(code, msg ? msg : "Playback error");
    }
}

}  // namespace sppoti::core
