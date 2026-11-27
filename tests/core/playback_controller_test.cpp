#include "core/playback/playback_controller.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

namespace sppoti::core {
namespace {

std::vector<Track> make_tracks(size_t count) {
    std::vector<Track> out(count);
    for (size_t i = 0; i < count; ++i) {
        out[i].id = "id_" + std::to_string(i);
        out[i].uri = "spotify:track:" + out[i].id;
        out[i].title = "Track " + std::to_string(i);
        out[i].duration_ms = 180000;
    }
    return out;
}

TEST(PlaybackControllerTest, AC2_TransportAndObserverSnapshots) {
    PlaybackController ctrl;
    int notifications = 0;
    PlaybackState last_pb{};
    QueueState last_q{};
    const uint64_t sub_id = ctrl.subscribe([&](const PlaybackState& pb, const QueueState& q) {
        ++notifications;
        last_pb = pb;
        last_q = q;
    });

    ctrl.play(make_tracks(3), 1);
    EXPECT_EQ(last_pb.status, PlaybackStatus::Playing);
    ASSERT_TRUE(last_pb.current_track.has_value());
    EXPECT_EQ(last_pb.current_track->id, "id_1");
    EXPECT_EQ(last_q.current_index, 1u);

    ctrl.pause();
    EXPECT_EQ(last_pb.status, PlaybackStatus::Paused);
    ctrl.resume();
    EXPECT_EQ(last_pb.status, PlaybackStatus::Playing);
    ctrl.toggle_play_pause();
    EXPECT_EQ(last_pb.status, PlaybackStatus::Paused);

    ctrl.seek_ms(42000);
    EXPECT_EQ(last_pb.position_ms, 42000u);
    ctrl.seek_ms(999999);
    EXPECT_EQ(last_pb.position_ms, 180000u);

    ctrl.previous();
    EXPECT_EQ(last_q.current_index, 0u);
    ctrl.next();
    EXPECT_EQ(last_q.current_index, 1u);
    EXPECT_GE(notifications, 7);

    const int before_unsub = notifications;
    ctrl.unsubscribe(sub_id);
    ctrl.resume();
    EXPECT_EQ(notifications, before_unsub);

    ctrl.play({}, 0);
    EXPECT_EQ(ctrl.playback_state().status, PlaybackStatus::Stopped);
    EXPECT_FALSE(ctrl.queue_state().current_index.has_value());
    ctrl.play(make_tracks(3), 99);
    EXPECT_EQ(ctrl.queue_state().current_index, 0u);
    ctrl.previous();
    EXPECT_EQ(ctrl.queue_state().current_index, 0u);
    ctrl.set_repeat(RepeatMode::Context);
    ctrl.previous();
    EXPECT_EQ(ctrl.queue_state().current_index, 2u);
}

TEST(PlaybackControllerTest, AC2_QueueEnqueueMoveAndClear) {
    PlaybackController ctrl;
    ctrl.play(make_tracks(3), 0);

    Track extra{.id = "extra", .uri = "spotify:track:extra"};
    ctrl.enqueue(extra);
    ASSERT_EQ(ctrl.queue_state().items.size(), 4u);
    EXPECT_EQ(ctrl.queue_state().items.back().id, "extra");

    // Moving active item 0 -> 2 and back 2 -> 0 keeps current_index tracking the active track.
    ctrl.move_queue_item(0, 2);
    EXPECT_EQ(ctrl.queue_state().current_index, 2u);
    EXPECT_EQ(ctrl.queue_state().items[2].id, "id_0");
    ctrl.move_queue_item(2, 0);
    EXPECT_EQ(ctrl.queue_state().current_index, 0u);
    EXPECT_EQ(ctrl.queue_state().items[0].id, "id_0");

    ctrl.clear_queue();
    EXPECT_TRUE(ctrl.queue_state().items.empty());
    EXPECT_FALSE(ctrl.queue_state().current_index.has_value());
    EXPECT_EQ(ctrl.playback_state().status, PlaybackStatus::Stopped);
}

TEST(PlaybackControllerTest, AC2_DeterministicShuffleAndRepeatModes) {
    const auto tracks = make_tracks(6);
    PlaybackController a(12345u);
    PlaybackController b(12345u);
    a.play(tracks, 0);
    b.play(tracks, 0);
    a.set_shuffle(true);
    b.set_shuffle(true);
    EXPECT_EQ(a.queue_state().items, b.queue_state().items);
    EXPECT_TRUE(a.queue_state().shuffle);

    // Enqueue while shuffled preserves appended track when unshuffling.
    a.enqueue(Track{.id = "q1", .uri = "spotify:track:q1"});
    a.set_shuffle(false);
    ASSERT_EQ(a.queue_state().items.size(), 7u);
    EXPECT_EQ(a.queue_state().items.back().id, "q1");

    PlaybackController rep;
    rep.play(make_tracks(2), 0);
    rep.set_repeat(RepeatMode::Track);
    rep.next();
    EXPECT_EQ(rep.queue_state().current_index, 1u);
    rep.on_track_ended();
    EXPECT_EQ(rep.queue_state().current_index, 1u);
    EXPECT_EQ(rep.playback_state().status, PlaybackStatus::Playing);

    rep.set_repeat(RepeatMode::Context);
    rep.on_track_ended();
    EXPECT_EQ(rep.queue_state().current_index, 0u);
    EXPECT_EQ(rep.playback_state().status, PlaybackStatus::Playing);

    rep.set_repeat(RepeatMode::Off);
    rep.on_track_ended();
    EXPECT_EQ(rep.queue_state().current_index, 1u);
    rep.on_track_ended();
    EXPECT_EQ(rep.playback_state().status, PlaybackStatus::Stopped);
}

}  // namespace
}  // namespace sppoti::core
