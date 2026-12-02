#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <utility>
#include <vector>

#include "core/types.hpp"

namespace sppoti::core {

class PlaybackController {
public:
    using Observer = std::function<void(const PlaybackState&, const QueueState&)>;
    explicit PlaybackController(uint32_t shuffle_seed = 0x517cc1b7u)
        : shuffle_seed_(shuffle_seed) {}
    uint64_t subscribe(Observer cb) {
        std::lock_guard l(mutex_);
        observers_.emplace_back(next_sub_id_, std::move(cb));
        return next_sub_id_++;
    }
    void unsubscribe(uint64_t id) {
        std::lock_guard l(mutex_);
        std::erase_if(observers_, [id](const auto& e) { return e.first == id; });
    }
    PlaybackState playback_state() const {
        std::lock_guard l(mutex_);
        return playback_;
    }
    QueueState queue_state() const {
        std::lock_guard l(mutex_);
        return queue_;
    }

    void play(std::vector<Track> tracks, size_t start_index = 0);
    void restore_paused(std::vector<Track> tracks, size_t start_index, uint32_t position_ms,
                        bool shuffle, RepeatMode repeat);
    void pause() { set_playing(false); }
    void resume() { set_playing(true); }
    void toggle_play_pause();
    void seek_ms(uint32_t pos_ms);
    void next() { advance(false); }
    void previous();
    void on_track_ended() { advance(true); }
    void enqueue(Track track);
    void jump_to_index(size_t index);
    void remove_queue_item(size_t index);
    void move_queue_item(size_t from, size_t to);
    void clear_queue();
    void set_shuffle(bool enabled);
    void set_repeat(RepeatMode mode);

private:
    void set_playing(bool playing);
    void set_playing_locked(bool playing);
    void advance(bool allow_repeat_track);
    void notify_locked(std::unique_lock<std::mutex>& lock);
    void start_current_locked();
    void apply_shuffle_locked();

    uint32_t shuffle_seed_;
    mutable std::mutex mutex_;
    PlaybackState playback_{};
    QueueState queue_{};
    std::vector<Track> original_order_{};
    uint64_t next_sub_id_{1};
    std::vector<std::pair<uint64_t, Observer>> observers_{};
};

}  // namespace sppoti::core
