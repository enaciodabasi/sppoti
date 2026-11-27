#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "core/types.hpp"

namespace sppoti::core {

class IPcmSource {
public:
    using PcmCallback = std::function<void(std::span<const float>)>;
    using EndCallback = std::function<void()>;
    using ErrorCallback = std::function<void(const AppError&)>;
    virtual ~IPcmSource() = default;
    virtual void set_callbacks(PcmCallback on_pcm, EndCallback on_end, ErrorCallback on_error) = 0;
    virtual bool open(std::string_view uri, uint32_t start_pos_ms) = 0;
    virtual void pause() = 0;
    virtual void resume() = 0;
    virtual void seek_ms(uint32_t pos_ms) = 0;
    virtual void stop() = 0;
};

class SyntheticPcmSource final : public IPcmSource {
public:
    void set_callbacks(PcmCallback p, EndCallback e, ErrorCallback) override {
        on_pcm_ = std::move(p), on_end_ = std::move(e);
    }
    bool open(std::string_view, uint32_t pos) override { return (last_seek_ms_ = pos), true; }
    void pause() override {}
    void resume() override {}
    void seek_ms(uint32_t pos) override { last_seek_ms_ = pos; }
    void stop() override {}
    void emit_frames(size_t frames, float val) {
        if (on_pcm_) on_pcm_(std::vector<float>(frames * 2, val));
    }
    void emit_end() {
        if (on_end_) on_end_();
    }
    uint32_t last_seek_ms() const { return last_seek_ms_; }

private:
    PcmCallback on_pcm_{};
    EndCallback on_end_{};
    uint32_t last_seek_ms_{0};
};

}  // namespace sppoti::core
