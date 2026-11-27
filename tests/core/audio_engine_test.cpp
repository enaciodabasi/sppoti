#include "core/audio/audio_engine.hpp"

#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

#include "core/audio/audio_output.hpp"
#include "core/audio/pcm_source.hpp"

namespace sppoti::core {
namespace {

struct EngineRig {
    SyntheticPcmSource* source{nullptr};
    NullAudioOutput* output{nullptr};
    std::unique_ptr<AudioEngine> engine;
};

EngineRig make_rig() {
    auto src = std::make_unique<SyntheticPcmSource>();
    auto out = std::make_unique<NullAudioOutput>();
    EngineRig rig{src.get(), out.get(), nullptr};
    rig.engine = std::make_unique<AudioEngine>(std::move(src), std::move(out));
    return rig;
}

void expect_all_near(const std::vector<float>& samples, float expected, size_t expected_len) {
    ASSERT_EQ(samples.size(), expected_len);
    for (float s : samples) EXPECT_NEAR(s, expected, 1e-5f);
}

TEST(AudioEngineTest, AC1_Stereo44100FlowAndUnderrunSilenceFill) {
    auto rig = make_rig();
    EXPECT_EQ(rig.output->sample_rate(), 44100u);
    EXPECT_EQ(rig.output->channels(), 2u);
    ASSERT_TRUE(rig.engine->play("spotify:track:t1", 0));

    // Underrun before source pushes frames must fill stereo buffer with 0.0f.
    expect_all_near(rig.output->pull_frames(16), 0.0f, 32u);

    rig.source->emit_frames(16, 0.75f);
    expect_all_near(rig.output->pull_frames(16), 0.75f, 32u);

    // Partial underrun: available scaled frames followed by 0.0f silence tail.
    rig.source->emit_frames(4, 0.6f);
    const auto partial = rig.output->pull_frames(8);
    ASSERT_EQ(partial.size(), 16u);
    for (size_t i = 0; i < 16; ++i) EXPECT_NEAR(partial[i], i < 8 ? 0.6f : 0.0f, 1e-5f);
}

TEST(AudioEngineTest, AC1_CubicVolumeAndMute) {
    auto rig = make_rig();
    ASSERT_TRUE(rig.engine->play("spotify:track:t1", 0));

    rig.engine->set_volume(0.5f);
    rig.source->emit_frames(8, 1.0f);
    expect_all_near(rig.output->pull_frames(8), 0.125f, 16u);

    rig.engine->set_muted(true);
    rig.source->emit_frames(8, 1.0f);
    expect_all_near(rig.output->pull_frames(8), 0.0f, 16u);

    rig.engine->set_muted(false);
    rig.source->emit_frames(8, 1.0f);
    expect_all_near(rig.output->pull_frames(8), 0.125f, 16u);

    for (auto [v, exp] : std::array<std::pair<float, float>, 2>{{{-0.5f, 0.0f}, {2.0f, 0.5f}}}) {
        rig.engine->set_volume(v), rig.source->emit_frames(4, 0.5f);
        expect_all_near(rig.output->pull_frames(4), exp, 8u);
    }
}

TEST(AudioEngineTest, AC1_PauseResumeAndSeekBufferFlush) {
    auto rig = make_rig();
    ASSERT_TRUE(rig.engine->play("spotify:track:t1", 0));

    rig.source->emit_frames(16, 0.4f);
    rig.engine->pause();
    expect_all_near(rig.output->pull_frames(8), 0.0f, 16u);
    rig.engine->resume();
    expect_all_near(rig.output->pull_frames(8), 0.4f, 16u);

    // Stale 0.4f frames in ring buffer must be flushed on seek and stop.
    rig.engine->seek_ms(45000);
    EXPECT_EQ(rig.source->last_seek_ms(), 45000u);
    rig.source->emit_frames(8, 0.9f);
    expect_all_near(rig.output->pull_frames(8), 0.9f, 16u);
    rig.source->emit_frames(8, 0.5f);
    rig.engine->stop();
    expect_all_near(rig.output->pull_frames(8), 0.0f, 16u);
}

TEST(AudioEngineTest, AC1_ConcurrentProduceConsumeAndSeekStress) {
    auto rig = make_rig();
    ASSERT_TRUE(rig.engine->play("spotify:track:stress", 0));
    std::atomic<bool> done{false};
    std::thread prod([&] {
        for (int i = 0; i < 400; ++i) rig.source->emit_frames(32, 0.5f);
        done.store(true);
    });
    std::thread seeker([&] {
        for (uint32_t ms = 0; !done.load(); ms += 100) rig.engine->seek_ms(ms);
    });
    while (!done.load())
        for (float s : rig.output->pull_frames(24))
            ASSERT_TRUE(std::isfinite(s) && s >= 0.0f && s <= 0.5f);
    prod.join(), seeker.join();
}

TEST(AudioEngineTest, AC1_TrackEndedAndOutputDisconnectCallbacks) {
    auto rig = make_rig();
    int ended_count = 0;
    AppError observed_error{};
    rig.engine->set_on_track_ended([&] { ++ended_count; });
    rig.engine->set_on_error([&](const AppError& err) { observed_error = err; });

    ASSERT_TRUE(rig.engine->play("spotify:track:t1", 0));
    rig.source->emit_end();
    EXPECT_EQ(ended_count, 1);

    rig.output->simulate_disconnect(AppError{42, "PipeWire stream disconnected", true});
    EXPECT_EQ(observed_error.code, 42);
    EXPECT_FALSE(observed_error.message.empty());
}

}  // namespace
}  // namespace sppoti::core
