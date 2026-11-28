#include "core/audio/librespot_source.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "core/audio/pcm_source.hpp"
#include "core/types.hpp"

extern "C" {
#include "sp_bridge.h"
}

namespace sppoti::core {
namespace {

struct BridgeContext {
    std::atomic<bool> session_ready{false};
    std::atomic<bool> track_ready{false};
    std::atomic<bool> track_ended{false};
    std::atomic<size_t> pcm_frames{0};
    std::atomic<int32_t> last_error_code{0};
    std::atomic<bool> got_disconnected{false};
};

extern "C" void test_pcm_cb(const float* frames, size_t frame_count, void* userdata) {
    if (userdata && frames && frame_count > 0) {
        static_cast<BridgeContext*>(userdata)->pcm_frames.fetch_add(frame_count);
    }
}

extern "C" void test_event_cb(SpEventType type, int32_t code, uint32_t /*pos_ms*/,
                              const char* /*msg*/, void* userdata) {
    if (!userdata) return;
    auto* ctx = static_cast<BridgeContext*>(userdata);
    if (type == SP_EVENT_SESSION_READY) {
        ctx->session_ready.store(true);
    } else if (type == SP_EVENT_TRACK_READY) {
        ctx->track_ready.store(true);
    } else if (type == SP_EVENT_TRACK_ENDED) {
        ctx->track_ended.store(true);
    } else if (type == SP_EVENT_ERROR) {
        ctx->last_error_code.store(code);
    } else if (type == SP_EVENT_DISCONNECTED) {
        ctx->got_disconnected.store(true);
    }
}

// -------------------------------------------------------------------------
// AC1 (R4): Async OAuth initiation, stream setup, and lifecycle safety
// -------------------------------------------------------------------------

TEST(LibrespotSourceTest, AC1_SpBridge_ConnectOAuthAndTeardownLifecycle) {
    BridgeContext ctx;
    SpBridgeHandle* h =
        sp_bridge_create("/tmp/sppoti_test_cache", test_pcm_cb, test_event_cb, &ctx);
    ASSERT_NE(h, nullptr);

    // WHEN an OAuth token is provided, connect initiates asynchronously
    const int32_t conn_res = sp_bridge_connect_oauth(h, "valid_mock_access_token");
    EXPECT_EQ(conn_res, 0);

    sp_bridge_destroy(h);
}

TEST(LibrespotSourceTest, AC1_LibrespotPcmSource_ConnectOAuthAndTeardownLifecycle) {
    auto source = std::make_unique<LibrespotPcmSource>("/tmp/sppoti_test_cache");
    source->set_callbacks([](std::span<const float>) {}, [] {}, [](const AppError&) {});

    const bool connected = source->connect_oauth("valid_mock_access_token");
    EXPECT_TRUE(connected);
}

// -------------------------------------------------------------------------
// AC2 (R4): Forward transport controls safely and handle clean shutdown
// -------------------------------------------------------------------------

TEST(LibrespotSourceTest, AC2_SpBridge_TransportControlsForwardSafelyAndTeardownCleanly) {
    BridgeContext ctx;
    SpBridgeHandle* h =
        sp_bridge_create("/tmp/sppoti_test_cache", test_pcm_cb, test_event_cb, &ctx);
    ASSERT_NE(h, nullptr);

    EXPECT_EQ(sp_bridge_pause(h), 0);
    EXPECT_EQ(sp_bridge_resume(h), 0);
    EXPECT_EQ(sp_bridge_seek(h, 5000), 0);
    EXPECT_EQ(sp_bridge_stop(h), 0);

    sp_bridge_destroy(h);
}

TEST(LibrespotSourceTest, AC2_LibrespotPcmSource_TransportMethodsAndTeardown) {
    auto source = std::make_unique<LibrespotPcmSource>("/tmp/sppoti_test_cache");
    source->pause();
    source->resume();
    source->seek_ms(3000);
    source->stop();
}

// -------------------------------------------------------------------------
// AC3 (R13): Error handling, null safety, invalid URIs, and unauthenticated rejection
// -------------------------------------------------------------------------

TEST(LibrespotSourceTest, AC3_SpBridge_NullArgsAndDestroyNull_SafeHandling) {
    EXPECT_EQ(sp_bridge_create(nullptr, nullptr, nullptr, nullptr), nullptr);
    sp_bridge_destroy(nullptr);

    EXPECT_NE(sp_bridge_connect_oauth(nullptr, "tok"), 0);
    EXPECT_NE(sp_bridge_load_track(nullptr, "spotify:track:4cOdK2wGLETKBW3PvgPWqT", 0, true), 0);
    EXPECT_NE(sp_bridge_pause(nullptr), 0);
    EXPECT_NE(sp_bridge_resume(nullptr), 0);
    EXPECT_NE(sp_bridge_seek(nullptr, 0), 0);
    EXPECT_NE(sp_bridge_stop(nullptr), 0);

    SpBridgeHandle* h = sp_bridge_create("/tmp/sppoti_test_cache", nullptr, nullptr, nullptr);
    ASSERT_NE(h, nullptr);
    EXPECT_NE(sp_bridge_connect_oauth(h, nullptr), 0);
    EXPECT_NE(sp_bridge_load_track(h, nullptr, 0, false), 0);
    sp_bridge_destroy(h);
}

TEST(LibrespotSourceTest, AC3_SpBridge_InvalidUriAndUnauthenticatedRejection) {
    SpBridgeHandle* h = sp_bridge_create("/tmp/sppoti_test_cache", nullptr, nullptr, nullptr);
    ASSERT_NE(h, nullptr);

    // Empty URI, malformed URI, or non-track URI must be rejected with non-zero code
    EXPECT_NE(sp_bridge_load_track(h, "", 0, false), 0);
    EXPECT_NE(sp_bridge_load_track(h, "http://not-a-spotify-uri", 0, false), 0);
    EXPECT_NE(sp_bridge_load_track(h, "spotify:artist:abc12345", 0, false), 0);

    // Loading a valid track when unauthenticated must return non-zero code
    EXPECT_NE(sp_bridge_load_track(h, "spotify:track:4cOdK2wGLETKBW3PvgPWqT", 0, false), 0);

    sp_bridge_destroy(h);
}

TEST(LibrespotSourceTest, AC3_LibrespotPcmSource_InvalidUriAndUnauthenticatedErrorPropagation) {
    auto source = std::make_unique<LibrespotPcmSource>("/tmp/sppoti_test_cache");
    std::atomic<bool> got_error{false};
    source->set_callbacks([](std::span<const float>) {}, [] {},
                          [&](const AppError& err) {
                              got_error.store(true);
                              EXPECT_FALSE(err.message.empty());
                          });

    // 1. Unauthenticated open must fail and emit AppError
    const bool opened_unauth = source->open("spotify:track:4cOdK2wGLETKBW3PvgPWqT", 0);
    EXPECT_FALSE(opened_unauth);
    EXPECT_TRUE(got_error.load());

    // 2. Open invalid URI must fail and emit AppError
    got_error.store(false);
    const bool opened_invalid = source->open("invalid-non-spotify-uri", 0);
    EXPECT_FALSE(opened_invalid);
    EXPECT_TRUE(got_error.load());
}

}  // namespace
}  // namespace sppoti::core
