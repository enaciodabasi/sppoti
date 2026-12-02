#include "core/playback/playback_controller.hpp"

#include <algorithm>
#include <random>
#include <utility>

namespace sppoti::core {
using enum PlaybackStatus;

void PlaybackController::play(std::vector<Track> tracks, size_t start_index) {
    std::unique_lock l(mutex_);
    original_order_ = tracks, queue_.items = std::move(tracks);
    if (queue_.items.empty()) {
        queue_.current_index.reset(), playback_.status = Stopped, playback_.position_ms = 0;
        playback_.current_track.reset();
    } else {
        queue_.current_index = start_index < queue_.items.size() ? start_index : 0;
        if (queue_.shuffle) apply_shuffle_locked();
        start_current_locked();
    }
    notify_locked(l);
}
void PlaybackController::restore_paused(std::vector<Track> tracks, size_t start_index,
                                        uint32_t position_ms, bool shuffle, RepeatMode repeat) {
    std::unique_lock l(mutex_);
    queue_.shuffle = shuffle;
    queue_.repeat = repeat;
    original_order_ = tracks;
    queue_.items = std::move(tracks);
    if (queue_.items.empty()) {
        queue_.current_index.reset();
        playback_.status = Stopped;
        playback_.position_ms = 0;
        playback_.current_track.reset();
    } else {
        queue_.current_index = start_index < queue_.items.size() ? start_index : 0;
        playback_.current_track = queue_.items[*queue_.current_index];
        playback_.position_ms = std::min(position_ms, playback_.current_track->duration_ms);
        playback_.status = Paused;
    }
    notify_locked(l);
}
void PlaybackController::set_playing_locked(bool playing) {
    if (!playing && (playback_.status == Playing || playback_.status == Buffering))
        playback_.status = Paused;
    else if (playing && queue_.current_index && playback_.status == Paused)
        playback_.status = Playing;
}
void PlaybackController::set_playing(bool playing) {
    std::unique_lock l(mutex_);
    set_playing_locked(playing), notify_locked(l);
}
void PlaybackController::toggle_play_pause() {
    std::unique_lock l(mutex_);
    set_playing_locked(playback_.status == Paused), notify_locked(l);
}
void PlaybackController::seek_ms(uint32_t pos_ms) {
    std::unique_lock l(mutex_);
    playback_.position_ms =
        playback_.current_track ? std::min(pos_ms, playback_.current_track->duration_ms) : 0;
    notify_locked(l);
}
void PlaybackController::previous() {
    std::unique_lock l(mutex_);
    if (queue_.current_index) {
        if (*queue_.current_index > 0)
            --(*queue_.current_index);
        else if (queue_.repeat == RepeatMode::Context)
            *queue_.current_index = queue_.items.size() - 1;
        start_current_locked();
    }
    notify_locked(l);
}
void PlaybackController::enqueue(Track track) {
    std::unique_lock l(mutex_);
    original_order_.push_back(track), queue_.items.push_back(std::move(track)), notify_locked(l);
}
void PlaybackController::jump_to_index(size_t index) {
    std::unique_lock l(mutex_);
    if (index < queue_.items.size()) {
        queue_.current_index = index;
        start_current_locked();
    }
    notify_locked(l);
}
void PlaybackController::remove_queue_item(size_t index) {
    std::unique_lock l(mutex_);
    if (index < queue_.items.size()) {
        const auto removed_uri = queue_.items[index].uri;
        queue_.items.erase(queue_.items.begin() + static_cast<ptrdiff_t>(index));
        if (!queue_.shuffle) {
            original_order_ = queue_.items;
        } else {
            std::erase_if(original_order_, [&](const Track& t) { return t.uri == removed_uri; });
        }
        if (queue_.items.empty()) {
            queue_.current_index.reset();
            playback_.status = Stopped;
            playback_.position_ms = 0;
            playback_.current_track.reset();
        } else if (queue_.current_index) {
            if (index < *queue_.current_index) {
                --(*queue_.current_index);
            } else if (index == *queue_.current_index) {
                if (*queue_.current_index >= queue_.items.size()) {
                    *queue_.current_index = queue_.items.size() - 1;
                }
                start_current_locked();
            }
        }
    }
    notify_locked(l);
}
void PlaybackController::move_queue_item(size_t from, size_t to) {
    std::unique_lock l(mutex_);
    if (from < queue_.items.size() && to < queue_.items.size() && from != to) {
        auto b = queue_.items.begin();
        if (from < to)
            std::rotate(b + from, b + from + 1, b + to + 1);
        else
            std::rotate(b + to, b + from, b + from + 1);
        if (queue_.current_index) {
            size_t& c = *queue_.current_index;
            c = (c == from) ? to
                            : (from < c && c <= to ? c - 1 : (to <= c && c < from ? c + 1 : c));
        }
        if (!queue_.shuffle) original_order_ = queue_.items;
    }
    notify_locked(l);
}
void PlaybackController::clear_queue() {
    std::unique_lock l(mutex_);
    queue_.items.clear(), original_order_.clear(), queue_.current_index.reset();
    playback_.status = Stopped, playback_.position_ms = 0, playback_.current_track.reset();
    notify_locked(l);
}
void PlaybackController::set_shuffle(bool enabled) {
    std::unique_lock l(mutex_);
    if (queue_.shuffle == enabled) return notify_locked(l);
    queue_.shuffle = enabled;
    if (enabled)
        original_order_ = queue_.items, apply_shuffle_locked();
    else {
        queue_.items = original_order_;
        if (playback_.current_track)
            if (auto it = std::ranges::find(queue_.items, *playback_.current_track);
                it != queue_.items.end())
                queue_.current_index = static_cast<size_t>(it - queue_.items.begin());
    }
    notify_locked(l);
}
void PlaybackController::set_repeat(RepeatMode mode) {
    std::unique_lock l(mutex_);
    queue_.repeat = mode, notify_locked(l);
}
void PlaybackController::notify_locked(std::unique_lock<std::mutex>& lock) {
    auto pb = playback_;
    auto q = queue_;
    std::vector<Observer> obs;
    for (const auto& [_, cb] : observers_) obs.push_back(cb);
    lock.unlock();
    for (const auto& cb : obs)
        if (cb) cb(pb, q);
}
void PlaybackController::start_current_locked() {
    playback_.current_track = queue_.items[*queue_.current_index];
    playback_.position_ms = 0, playback_.status = Playing;
}
void PlaybackController::advance(bool allow_repeat_track) {
    std::unique_lock l(mutex_);
    if (queue_.current_index) {
        if (allow_repeat_track && queue_.repeat == RepeatMode::Track)
            playback_.position_ms = 0, playback_.status = Playing;
        else if (*queue_.current_index + 1 < queue_.items.size())
            ++(*queue_.current_index), start_current_locked();
        else if (queue_.repeat == RepeatMode::Context)
            *queue_.current_index = 0, start_current_locked();
        else
            playback_.position_ms = 0, playback_.status = Stopped;
    }
    notify_locked(l);
}
void PlaybackController::apply_shuffle_locked() {
    if (queue_.items.size() <= 1) return;
    size_t start = 0;
    if (queue_.current_index)
        std::swap(queue_.items[0], queue_.items[*queue_.current_index]), queue_.current_index = 0,
                                                                         start = 1;
    std::mt19937 rng(shuffle_seed_);
    for (size_t i = queue_.items.size() - 1; i > start; --i)
        std::swap(queue_.items[i], queue_.items[start + (rng() % (i - start + 1))]);
}

}  // namespace sppoti::core
