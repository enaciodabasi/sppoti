#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

#include "core/audio/playback_backend.hpp"

namespace sppoti::core {

struct SoloistConfig {
    std::string host{};
    uint16_t port{0};
    std::filesystem::path data_dir{};

    static std::optional<std::pair<std::string, uint16_t>> parse_endpoint(std::string_view spec);
    static std::optional<std::pair<std::string, uint16_t>> discover_endpoint(
        const std::filesystem::path& data_dir = {});
};

class SoloistPlaybackBackend final : public IPlaybackBackend {
public:
    explicit SoloistPlaybackBackend(SoloistConfig config = {});
    ~SoloistPlaybackBackend() override;

    SoloistPlaybackBackend(const SoloistPlaybackBackend&) = delete;
    SoloistPlaybackBackend& operator=(const SoloistPlaybackBackend&) = delete;

    bool play(std::string_view uri, uint32_t start_pos_ms = 0) override;
    void pause() override;
    void resume() override;
    void stop() override;
    void seek_ms(uint32_t pos_ms) override;
    void set_volume(float linear_0_to_1) override;
    void set_muted(bool muted) override;
    void set_on_track_ended(std::function<void()> cb) override;
    void set_on_error(std::function<void(const AppError&)> cb) override;

private:
    bool ensure_connected();
    void disconnect();
    bool send_text_frame(std::string_view payload);
    bool send_raw_frame(uint8_t opcode, std::string_view payload);
    void reader_loop();
    void handle_server_message(std::string_view json_text);
    void emit_error(int32_t code, std::string msg, bool recoverable = true);

    SoloistConfig config_;

    std::mutex io_mutex_;
    int sock_fd_{-1};
    std::atomic<bool> stop_reader_{false};
    std::thread reader_thread_;

    std::atomic<float> volume_{1.0f};
    std::atomic<bool> muted_{false};

    std::mutex state_mutex_;
    std::string active_uri_;
    bool was_playing_{false};

    std::mutex cb_mutex_;
    std::function<void()> on_track_ended_{};
    std::function<void(const AppError&)> on_error_{};
};

}  // namespace sppoti::core
