#pragma once

#include <cstdint>
#include <functional>
#include <string_view>

#include "core/types.hpp"

namespace sppoti::core {

class IPlaybackBackend {
public:
    virtual ~IPlaybackBackend() = default;

    virtual bool play(std::string_view uri, uint32_t start_pos_ms = 0) = 0;
    virtual void pause() = 0;
    virtual void resume() = 0;
    virtual void stop() = 0;
    virtual void seek_ms(uint32_t pos_ms) = 0;
    virtual void set_volume(float linear_0_to_1) = 0;
    virtual void set_muted(bool muted) = 0;
    virtual void set_on_track_ended(std::function<void()> cb) = 0;
    virtual void set_on_error(std::function<void(const AppError&)> cb) = 0;
};

}  // namespace sppoti::core
