#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>

#include "core/audio/pcm_source.hpp"
#include "core/types.hpp"

extern "C" {
#include "sp_bridge.h"
}

namespace sppoti::core {

class LibrespotPcmSource final : public IPcmSource {
public:
    explicit LibrespotPcmSource(const char* cache_dir = "/tmp/sppoti_cache");
    ~LibrespotPcmSource() override;

    void set_callbacks(PcmCallback p, EndCallback e, ErrorCallback err) override;
    bool open(std::string_view uri, uint32_t start_pos_ms) override;
    void pause() override;
    void resume() override;
    void seek_ms(uint32_t pos_ms) override;
    void stop() override;
    bool connect_oauth(std::string_view access_token);
    bool connect_streaming();

private:
    static void on_pcm_bridge(const float* frames, size_t count, void* ud);
    static void on_event_bridge(SpEventType type, int32_t code, uint32_t, const char* msg,
                                void* ud);
    void emit_error(int32_t code, std::string msg, bool rec = true);

    SpBridgeHandle* handle_{nullptr};
    std::atomic<bool> authenticated_{false};
    std::mutex mutex_;
    PcmCallback on_pcm_{};
    EndCallback on_end_{};
    ErrorCallback on_error_{};
};

}  // namespace sppoti::core
