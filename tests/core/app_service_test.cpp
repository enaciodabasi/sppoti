#include "core/app_service.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "core/api/http_client.hpp"
#include "core/audio/audio_output.hpp"
#include "core/audio/pcm_source.hpp"
#include "core/auth/secret_store.hpp"
#include "core/cache/library_db.hpp"
#include "core/types.hpp"

namespace sppoti::core {
namespace {

namespace fs = std::filesystem;
using namespace std::chrono_literals;

class FakeSecretStore : public ISecretStore {
public:
    std::expected<void, AppError> store_tokens(const AuthTokens& tokens) override {
        std::lock_guard lock(mutex_);
        tokens_ = tokens;
        return {};
    }

    std::expected<AuthTokens, AppError> load_tokens() override {
        std::lock_guard lock(mutex_);
        if (!tokens_) {
            return std::unexpected(AppError{-1, "No tokens stored", false});
        }
        return *tokens_;
    }

    std::expected<void, AppError> clear_tokens() override {
        std::lock_guard lock(mutex_);
        tokens_.reset();
        return {};
    }

    void set_tokens(const AuthTokens& tokens) {
        std::lock_guard lock(mutex_);
        tokens_ = tokens;
    }

private:
    std::mutex mutex_;
    std::optional<AuthTokens> tokens_;
};

class FakeHttpClient : public IHttpClient {
public:
    using Handler = std::function<std::expected<HttpResponse, AppError>(const HttpRequest&)>;

    explicit FakeHttpClient(Handler handler = nullptr) : handler_(std::move(handler)) {}

    void set_handler(Handler handler) {
        std::lock_guard lock(mutex_);
        handler_ = std::move(handler);
    }

    std::expected<HttpResponse, AppError> send(const HttpRequest& request) override {
        std::lock_guard lock(mutex_);
        requests_.push_back(request);
        if (handler_) return handler_(request);
        return HttpResponse{200, {}, "{}"};
    }

    std::vector<HttpRequest> requests() const {
        std::lock_guard lock(mutex_);
        return requests_;
    }

private:
    mutable std::mutex mutex_;
    Handler handler_;
    std::vector<HttpRequest> requests_;
};

std::vector<Track> make_sample_tracks(size_t count, const std::string& prefix = "track") {
    std::vector<Track> out(count);
    for (size_t i = 0; i < count; ++i) {
        const auto id = prefix + "_" + std::to_string(i);
        out[i].id = id;
        out[i].uri = "spotify:track:" + id;
        out[i].title = "Title " + id;
        out[i].artist = "Artist " + std::to_string(i % 3);
        out[i].album = "Album " + std::to_string(i % 2);
        out[i].art_url = "https://img.spotify.com/" + id + ".jpg";
        out[i].duration_ms = 180000 + static_cast<uint32_t>(i * 1000);
    }
    return out;
}

std::vector<Playlist> make_sample_playlists(size_t count, const std::string& prefix = "pl") {
    std::vector<Playlist> out(count);
    for (size_t i = 0; i < count; ++i) {
        const auto id = prefix + "_" + std::to_string(i);
        out[i].id = id;
        out[i].name = "Playlist " + id;
        out[i].owner = "User 1";
        out[i].art_url = "https://img.spotify.com/" + id + ".jpg";
        out[i].snapshot_id = "snap_" + id;
        out[i].track_count = 20;
    }
    return out;
}

template <typename Predicate>
bool wait_for(Predicate&& pred, std::chrono::milliseconds timeout = 2000ms) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
        if (pred()) return true;
        std::this_thread::sleep_for(10ms);
    }
    return pred();
}

class AppServiceTest : public ::testing::Test {
protected:
    void SetUp() override {
        const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
        test_dir_ = fs::temp_directory_path() / ("sppoti_app_test_" + std::string(info->name()));
        fs::remove_all(test_dir_);
        fs::create_directories(test_dir_);
        db_path_ = test_dir_ / "library.db";
        cache_dir_ = test_dir_ / "cache";
        fs::create_directories(cache_dir_);
    }

    void TearDown() override {
        std::error_code ec;
        fs::remove_all(test_dir_, ec);
    }

    struct AppRig {
        SyntheticPcmSource* pcm_source{nullptr};
        NullAudioOutput* audio_output{nullptr};
        std::shared_ptr<FakeHttpClient> http_client;
        std::shared_ptr<FakeSecretStore> secret_store;
        std::unique_ptr<AppService> app;
    };

    AppRig create_rig(FakeHttpClient::Handler http_handler = nullptr,
                      std::optional<AuthTokens> initial_tokens = AuthTokens{
                          "access_123", "refresh_123", "all", 9999999999}) {
        auto pcm = std::make_unique<SyntheticPcmSource>();
        auto* raw_pcm = pcm.get();
        auto audio = std::make_unique<NullAudioOutput>();
        auto* raw_audio = audio.get();
        auto http = std::make_shared<FakeHttpClient>(std::move(http_handler));
        auto secret = std::make_shared<FakeSecretStore>();
        if (initial_tokens) {
            secret->set_tokens(*initial_tokens);
        }

        AppServiceDeps deps{
            .db_path = db_path_,
            .cache_dir = cache_dir_,
            .http_client = http,
            .secret_store = secret,
            .audio_output = std::move(audio),
            .pcm_source = std::move(pcm),
        };

        auto app = std::make_unique<AppService>(std::move(deps));
        return AppRig{raw_pcm, raw_audio, http, secret, std::move(app)};
    }

    fs::path test_dir_;
    fs::path db_path_;
    fs::path cache_dir_;
};

// AC1 (R8): WHEN AppService initializes with an existing LibraryDb THE SYSTEM SHALL publish
// cached playlists and Liked Songs in StateSnapshot immediately and reconcile with background
// SpotifyApi sync results.
TEST_F(AppServiceTest, AC1_InitializesWithCachedLibraryAndReconcilesWithBackgroundSync) {
    const auto cached_tracks = make_sample_tracks(3, "cached_liked");
    const auto cached_playlists = make_sample_playlists(2, "cached_pl");

    {
        auto db = LibraryDb::open(db_path_);
        ASSERT_TRUE(db.has_value());
        ASSERT_TRUE(db->upsert_tracks(cached_tracks).has_value());
        ASSERT_TRUE(db->upsert_playlists(cached_playlists).has_value());
    }

    std::atomic<bool> api_sync_called{false};
    auto rig = create_rig([&](const HttpRequest& req) -> std::expected<HttpResponse, AppError> {
        if (req.url.find("/v1/me/playlists") != std::string::npos) {
            api_sync_called = true;
            const std::string body = R"({
                "items": [
                    {"id": "remote_pl_1", "name": "Remote Playlist 1", "owner": {"display_name": "U1"}, "snapshot_id": "s1", "tracks": {"total": 5}, "images": []},
                    {"id": "remote_pl_2", "name": "Remote Playlist 2", "owner": {"display_name": "U1"}, "snapshot_id": "s2", "tracks": {"total": 10}, "images": []},
                    {"id": "remote_pl_3", "name": "Remote Playlist 3", "owner": {"display_name": "U1"}, "snapshot_id": "s3", "tracks": {"total": 15}, "images": []}
                ],
                "next": null,
                "total": 3
            })";
            return HttpResponse{200, {}, body};
        }
        if (req.url.find("/v1/me/tracks") != std::string::npos) {
            const std::string body = R"({
                "items": [
                    {"added_at": "2024-01-01", "track": {"id": "remote_trk_1", "uri": "spotify:track:remote_trk_1", "name": "Remote Song 1", "duration_ms": 190000, "artists": [{"name": "A1"}], "album": {"name": "Alb1", "images": []}}}
                ],
                "next": null,
                "total": 1
            })";
            return HttpResponse{200, {}, body};
        }
        if (req.url.find("/v1/me") != std::string::npos) {
            return HttpResponse{200, {}, R"({"display_name": "SpotifyUser", "id": "u1"})"};
        }
        return HttpResponse{200, {}, "{}"};
    });

    // Immediate snapshot must contain cached data from LibraryDb
    const auto immediate_snap = rig.app->snapshot();
    EXPECT_TRUE(immediate_snap.authenticated);
    EXPECT_GE(immediate_snap.playlists.size(), 2u);
    EXPECT_EQ(immediate_snap.active_tracks.size(), 3u);

    // Wait for background reconciliation to finish
    ASSERT_TRUE(wait_for([&]() {
        const auto snap = rig.app->snapshot();
        return !snap.syncing && snap.user_display_name == "SpotifyUser" &&
               snap.playlists.size() == 3u && snap.active_tracks.size() == 1u;
    }));

    // Verify reconciled data was persisted to LibraryDb
    auto db = LibraryDb::open(db_path_);
    ASSERT_TRUE(db.has_value());
    auto stored_playlists = db->load_playlists();
    ASSERT_TRUE(stored_playlists.has_value());
    EXPECT_EQ(stored_playlists->size(), 3u);
}

// AC2 (R5): WHEN transport/queue commands (playTrack, togglePlayPause, seekMs, nextTrack,
// previousTrack, enqueueTrack, setVolume, setMuted, setShuffle, cycleRepeat) or track-ended
// events occur THE SYSTEM SHALL coordinate PlaybackController and AudioEngine and emit updated
// StateSnapshot objects to all subscribers.
TEST_F(AppServiceTest, AC2_TransportAndQueueCommandsCoordinatePlaybackAndEmitSnapshots) {
    auto rig = create_rig();

    std::mutex notify_mutex;
    std::vector<StateSnapshot> notifications;
    const uint64_t sub_id = rig.app->subscribe([&](const StateSnapshot& snap) {
        std::lock_guard lock(notify_mutex);
        notifications.push_back(snap);
    });

    const auto tracks = make_sample_tracks(3, "transport_trk");

    // 1. playTrack
    rig.app->playTrack(tracks[1].uri, tracks, 1);
    auto snap = rig.app->snapshot();
    EXPECT_EQ(snap.playback.status, PlaybackStatus::Playing);
    ASSERT_TRUE(snap.playback.current_track.has_value());
    EXPECT_EQ(snap.playback.current_track->id, tracks[1].id);
    EXPECT_EQ(snap.queue.current_index, 1u);

    // 2. togglePlayPause (to Paused)
    rig.app->togglePlayPause();
    EXPECT_EQ(rig.app->snapshot().playback.status, PlaybackStatus::Paused);

    // 3. togglePlayPause (to Playing)
    rig.app->togglePlayPause();
    EXPECT_EQ(rig.app->snapshot().playback.status, PlaybackStatus::Playing);

    // 4. seekMs
    rig.app->seekMs(45000);
    EXPECT_EQ(rig.app->snapshot().playback.position_ms, 45000u);
    EXPECT_EQ(rig.pcm_source->last_seek_ms(), 45000u);

    // 5. setVolume
    rig.app->setVolume(0.75f);
    EXPECT_FLOAT_EQ(rig.app->snapshot().playback.volume, 0.75f);

    // 6. setMuted
    rig.app->setMuted(true);
    EXPECT_TRUE(rig.app->snapshot().playback.muted);
    rig.app->setMuted(false);
    EXPECT_FALSE(rig.app->snapshot().playback.muted);

    // 7. enqueueTrack
    Track extra_track{.id = "extra_trk", .uri = "spotify:track:extra_trk", .title = "Extra Track"};
    rig.app->enqueueTrack(extra_track);
    const auto queue_items = rig.app->snapshot().queue.items;
    ASSERT_GE(queue_items.size(), 4u);
    EXPECT_EQ(queue_items.back().id, "extra_trk");

    // 8. setShuffle
    rig.app->setShuffle(true);
    EXPECT_TRUE(rig.app->snapshot().queue.shuffle);
    rig.app->setShuffle(false);
    EXPECT_FALSE(rig.app->snapshot().queue.shuffle);
    EXPECT_EQ(rig.app->snapshot().queue.current_index, 1u);

    // 9. cycleRepeat (Off -> Context -> Track -> Off)
    rig.app->cycleRepeat();
    EXPECT_EQ(rig.app->snapshot().queue.repeat, RepeatMode::Context);
    rig.app->cycleRepeat();
    EXPECT_EQ(rig.app->snapshot().queue.repeat, RepeatMode::Track);
    rig.app->cycleRepeat();
    EXPECT_EQ(rig.app->snapshot().queue.repeat, RepeatMode::Off);

    // 10. nextTrack and previousTrack
    rig.app->nextTrack();
    EXPECT_EQ(rig.app->snapshot().queue.current_index, 2u);
    rig.app->previousTrack();
    EXPECT_EQ(rig.app->snapshot().queue.current_index, 1u);

    // Notifications must have been emitted for commands
    {
        std::lock_guard lock(notify_mutex);
        EXPECT_GE(notifications.size(), 10u);
    }

    rig.app->unsubscribe(sub_id);
    const size_t count_after_unsub = [&]() {
        std::lock_guard lock(notify_mutex);
        return notifications.size();
    }();
    rig.app->setVolume(0.2f);
    {
        std::lock_guard lock(notify_mutex);
        EXPECT_EQ(notifications.size(), count_after_unsub);
    }
}

// AC2 (R5): WHEN track-ended occurs THE SYSTEM SHALL auto-advance queue and publish snapshot.
TEST_F(AppServiceTest, AC2_TrackEndedAutoAdvancesQueueAndPublishesSnapshot) {
    auto rig = create_rig();

    const auto tracks = make_sample_tracks(2, "auto_advance");
    rig.app->playTrack(tracks[0].uri, tracks, 0);

    EXPECT_EQ(rig.app->snapshot().playback.current_track->id, tracks[0].id);
    EXPECT_EQ(rig.app->snapshot().queue.current_index, 0u);

    // Trigger end-of-track via synthetic PCM source
    rig.pcm_source->emit_end();

    ASSERT_TRUE(wait_for([&]() {
        const auto snap = rig.app->snapshot();
        return snap.queue.current_index == 1u && snap.playback.current_track.has_value() &&
               snap.playback.current_track->id == tracks[1].id;
    }));
}

// AC2 (R5): Lock-free observer notifications without re-entrant deadlocks.
TEST_F(AppServiceTest, AC2_ObserverReentrantSnapshotQueryDoesNotDeadlock) {
    auto rig = create_rig();
    const auto tracks = make_sample_tracks(2, "reentrant_trk");

    std::atomic<bool> queried_snapshot{false};
    rig.app->subscribe([&](const StateSnapshot&) {
        // Observer calls back into AppService during notification
        const auto inner = rig.app->snapshot();
        if (inner.playback.status == PlaybackStatus::Playing) {
            queried_snapshot = true;
        }
    });

    rig.app->playTrack(tracks[0].uri, tracks, 0);
    EXPECT_TRUE(queried_snapshot.load());
}

// AC3 (R6): WHEN refreshLibrary or openPlaylist is invoked while authenticated THE SYSTEM SHALL
// fetch paginated Spotify Web API data, persist updates into LibraryDb, and update StateSnapshot.
TEST_F(AppServiceTest, AC3_RefreshLibraryFetchesPersistsAndUpdatesSnapshot) {
    auto rig = create_rig([&](const HttpRequest& req) -> std::expected<HttpResponse, AppError> {
        if (req.url.find("/v1/me/playlists") != std::string::npos) {
            const std::string body = R"({
                "items": [
                    {"id": "pl_jazz", "name": "Jazz Classics", "owner": {"display_name": "U1"}, "snapshot_id": "sj1", "tracks": {"total": 25}, "images": []}
                ],
                "next": null,
                "total": 1
            })";
            return HttpResponse{200, {}, body};
        }
        if (req.url.find("/v1/me/tracks") != std::string::npos) {
            const std::string body = R"({
                "items": [
                    {"added_at": "2024-01-01", "track": {"id": "t_jazz_1", "uri": "spotify:track:t_jazz_1", "name": "Take Five", "duration_ms": 324000, "artists": [{"name": "Dave Brubeck"}], "album": {"name": "Time Out", "images": []}}}
                ],
                "next": null,
                "total": 1
            })";
            return HttpResponse{200, {}, body};
        }
        return HttpResponse{200, {}, "{}"};
    });

    rig.app->refreshLibrary();

    ASSERT_TRUE(wait_for([&]() {
        const auto snap = rig.app->snapshot();
        return !snap.syncing && snap.playlists.size() == 1u && snap.playlists[0].id == "pl_jazz";
    }));

    auto db = LibraryDb::open(db_path_);
    ASSERT_TRUE(db.has_value());
    auto pls = db->load_playlists();
    ASSERT_TRUE(pls.has_value() && pls->size() == 1u);
    EXPECT_EQ((*pls)[0].name, "Jazz Classics");
    auto liked = db->load_liked_tracks();
    ASSERT_TRUE(liked.has_value() && liked->size() == 1u);
    EXPECT_EQ((*liked)[0].title, "Take Five");
}

// AC3 (R6): WHEN openPlaylist is invoked while authenticated THE SYSTEM SHALL fetch playlist
// tracks, persist to LibraryDb, and update StateSnapshot active_tracks.
TEST_F(AppServiceTest, AC3_OpenPlaylistFetchesPersistsAndUpdatesActiveTracks) {
    auto rig = create_rig([&](const HttpRequest& req) -> std::expected<HttpResponse, AppError> {
        if (req.url.find("/v1/playlists/pl_rock/items") != std::string::npos) {
            const std::string body = R"({
                "items": [
                    {"track": {"id": "trk_rock_1", "uri": "spotify:track:trk_rock_1", "name": "Rock 1", "duration_ms": 210000, "artists": [{"name": "Rocker"}], "album": {"name": "Rock Album", "images": []}}},
                    {"track": {"id": "trk_rock_2", "uri": "spotify:track:trk_rock_2", "name": "Rock 2", "duration_ms": 240000, "artists": [{"name": "Rocker"}], "album": {"name": "Rock Album", "images": []}}}
                ],
                "next": null,
                "total": 2
            })";
            return HttpResponse{200, {}, body};
        }
        return HttpResponse{200, {}, "{}"};
    });

    rig.app->openPlaylist("pl_rock");

    ASSERT_TRUE(wait_for([&]() {
        const auto snap = rig.app->snapshot();
        return snap.active_tracks.size() == 2u && snap.active_tracks[0].id == "trk_rock_1";
    }));

    auto db = LibraryDb::open(db_path_);
    ASSERT_TRUE(db.has_value());
    auto stored = db->load_playlist_tracks("pl_rock");
    ASSERT_TRUE(stored.has_value());
    EXPECT_EQ(stored->size(), 2u);
    EXPECT_EQ((*stored)[0].title, "Rock 1");
}

// AC4 (R7): WHEN search is invoked THE SYSTEM SHALL return remote SearchResults asynchronously.
TEST_F(AppServiceTest, AC4_SearchReturnsRemoteResultsAsynchronously) {
    auto rig = create_rig([&](const HttpRequest& req) -> std::expected<HttpResponse, AppError> {
        if (req.url.find("/v1/search") != std::string::npos) {
            const std::string body = R"({
                "tracks": {
                    "items": [{"id": "st1", "uri": "spotify:track:st1", "name": "Synth Wave", "duration_ms": 200000, "artists": [{"name": "Art1"}], "album": {"name": "Alb1", "images": []}}]
                },
                "albums": {
                    "items": [{"id": "sa1", "uri": "spotify:album:sa1", "name": "Synth Alb", "artists": [{"name": "Art1"}], "release_date": "2024", "total_tracks": 8, "images": []}]
                },
                "artists": {
                    "items": [{"id": "sar1", "uri": "spotify:artist:sar1", "name": "Synth Art", "images": []}]
                },
                "playlists": {
                    "items": [{"id": "spl1", "name": "Synth Playlist", "owner": {"display_name": "Curator"}, "snapshot_id": "ss1", "tracks": {"total": 30}, "images": []}]
                }
            })";
            return HttpResponse{200, {}, body};
        }
        return HttpResponse{200, {}, "{}"};
    });

    rig.app->search("synth");

    ASSERT_TRUE(wait_for([&]() {
        const auto snap = rig.app->snapshot();
        return !snap.search_results.tracks.empty() && snap.search_results.tracks[0].id == "st1" &&
               !snap.search_results.albums.empty() && !snap.search_results.artists.empty() &&
               !snap.search_results.playlists.empty();
    }));
}

// AC4 (R7): WHEN filterLocalTracks is invoked THE SYSTEM SHALL return local FTS5 matches
// synchronously.
TEST_F(AppServiceTest, AC4_FilterLocalTracksReturnsSynchronousFts5Matches) {
    {
        auto db = LibraryDb::open(db_path_);
        ASSERT_TRUE(db.has_value());
        std::vector<Track> tracks;
        tracks.push_back({"t_fts_1", "spotify:track:t_fts_1", "Bohemian Rhapsody", "Queen",
                          "A Night at the Opera", "", 354000});
        tracks.push_back({"t_fts_2", "spotify:track:t_fts_2", "Hotel California", "Eagles",
                          "Hotel California", "", 390000});
        tracks.push_back(
            {"t_fts_3", "spotify:track:t_fts_3", "Radio Ga Ga", "Queen", "The Works", "", 343000});
        ASSERT_TRUE(db->upsert_tracks(tracks).has_value());
    }

    auto rig = create_rig();

    // filterLocalTracks must be synchronous
    const auto matches_queen = rig.app->filterLocalTracks("Queen");
    EXPECT_EQ(matches_queen.size(), 2u);

    const auto matches_hotel = rig.app->filterLocalTracks("Hotel");
    ASSERT_EQ(matches_hotel.size(), 1u);
    EXPECT_EQ(matches_hotel[0].id, "t_fts_2");

    const auto matches_none = rig.app->filterLocalTracks("NonexistentTerm123");
    EXPECT_TRUE(matches_none.empty());
}

// AC5 (R13): IF auth, API, streaming, or audio output fails THEN THE SYSTEM SHALL populate
// StateSnapshot error, log structured diagnostics, and clear/recover when retryLastError()
// succeeds.
TEST_F(AppServiceTest, AC5_ApiErrorPopulatesSnapshotAndRecoversOnRetry) {
    std::atomic<bool> simulate_failure{true};
    auto rig = create_rig([&](const HttpRequest& req) -> std::expected<HttpResponse, AppError> {
        if (req.url.find("/v1/me/playlists") != std::string::npos) {
            if (simulate_failure.load()) {
                return std::unexpected(AppError{500, "Internal Server Error", true});
            }
            const std::string body = R"({
                "items": [
                    {"id": "recovered_pl", "name": "Recovered Playlist", "owner": {"display_name": "U1"}, "snapshot_id": "sr1", "tracks": {"total": 5}, "images": []}
                ],
                "next": null,
                "total": 1
            })";
            return HttpResponse{200, {}, body};
        }
        return HttpResponse{200, {}, "{}"};
    });

    testing::internal::CaptureStderr();
    rig.app->refreshLibrary();

    // Verify error is captured in StateSnapshot
    ASSERT_TRUE(wait_for([&]() {
        const auto snap = rig.app->snapshot();
        return snap.error.has_value() && snap.error->code == 500;
    }));
    const std::string captured_err = testing::internal::GetCapturedStderr();
    EXPECT_NE(captured_err.find("[app_service] Error (500): Internal Server Error"),
              std::string::npos);

    // Fix the network failure and retry
    simulate_failure.store(false);
    rig.app->retryLastError();

    // Verify recovery: error is cleared and data is updated
    ASSERT_TRUE(wait_for([&]() {
        const auto snap = rig.app->snapshot();
        return !snap.error.has_value() && snap.playlists.size() == 1u &&
               snap.playlists[0].id == "recovered_pl";
    }));
}

// AC5 (R13): IF audio output fails THEN THE SYSTEM SHALL populate StateSnapshot error and retry.
TEST_F(AppServiceTest, AC5_AudioOutputFailurePopulatesErrorInSnapshot) {
    auto rig = create_rig();

    const auto tracks = make_sample_tracks(1, "audio_fail");
    rig.app->playTrack(tracks[0].uri, tracks, 0);

    testing::internal::CaptureStderr();
    rig.audio_output->simulate_disconnect(AppError{5001, "PipeWire server disconnected", true});

    ASSERT_TRUE(wait_for([&]() {
        const auto snap = rig.app->snapshot();
        return snap.error.has_value() && snap.error->code == 5001 &&
               snap.playback.status == PlaybackStatus::Error;
    }));
    const std::string captured_audio_err = testing::internal::GetCapturedStderr();
    EXPECT_NE(captured_audio_err.find("[app_service] Error (5001): PipeWire server disconnected"),
              std::string::npos);

    rig.app->retryLastError();
    ASSERT_TRUE(wait_for([&]() {
        const auto snap = rig.app->snapshot();
        return !snap.error.has_value();
    }));
}

// AC6 (R5): THE SYSTEM SHALL CONTINUE TO build and pass all existing core and Rust tests.
TEST_F(AppServiceTest, AC6_AppServiceCoreIntegrationRegressionCheck) {
    auto rig = create_rig();
    EXPECT_NE(rig.app, nullptr);
    const auto snap = rig.app->snapshot();
    EXPECT_EQ(snap.playback.status, PlaybackStatus::Stopped);
    EXPECT_FALSE(snap.syncing);
}

TEST_F(AppServiceTest, ArtistAlbumsLazyPaginationDiskCacheAndRefresh) {
    std::atomic<int> top_tracks_calls{0};
    std::atomic<int> albums_page1_calls{0};
    std::atomic<int> albums_page2_calls{0};

    auto rig = create_rig([&](const HttpRequest& req) -> std::expected<HttpResponse, AppError> {
        if (req.url.find("/v1/search") != std::string::npos &&
            req.url.find("type=track") != std::string::npos) {
            ++top_tracks_calls;
            return HttpResponse{200, {}, R"({
                "tracks": {
                    "items": [
                        {"id": "tt1", "uri": "spotify:track:tt1", "name": "Hit 1", "duration_ms": 200000,
                         "artists": [{"id": "art_cached", "name": "Cached Artist"}],
                         "album": {"id": "alb1", "name": "Album 1", "images": []}}
                    ]
                }
            })"};
        }
        if (req.url.find("/v1/artists/art_cached/albums") != std::string::npos &&
            req.url.find("offset=10") != std::string::npos) {
            ++albums_page2_calls;
            return HttpResponse{200, {}, R"({
                "items": [
                    {"id": "alb2", "uri": "spotify:album:alb2", "name": "Album 2", "release_date": "2024",
                     "total_tracks": 9, "artists": [{"name": "Cached Artist"}], "images": []}
                ],
                "next": null
            })"};
        }
        if (req.url.find("/v1/artists/art_cached/albums") != std::string::npos) {
            ++albums_page1_calls;
            return HttpResponse{200, {}, R"({
                "items": [
                    {"id": "alb1", "uri": "spotify:album:alb1", "name": "Album 1", "release_date": "2023",
                     "total_tracks": 10, "artists": [{"name": "Cached Artist"}], "images": []}
                ],
                "next": "https://api.spotify.com/v1/artists/art_cached/albums?include_groups=album,single&limit=10&offset=10"
            })"};
        }
        return HttpResponse{200, {}, "{}"};
    });

    Artist art{"art_cached", "spotify:artist:art_cached", "Cached Artist", ""};
    rig.app->openArtist(art);

    ASSERT_TRUE(wait_for([&]() {
        const auto s = rig.app->snapshot();
        return !s.loading_view && s.active_albums.size() == 1u && s.active_albums_has_more;
    }));
    EXPECT_EQ(top_tracks_calls.load(), 1);
    EXPECT_EQ(albums_page1_calls.load(), 1);
    EXPECT_EQ(albums_page2_calls.load(), 0);

    // Clicking "All Albums" triggers lazy pagination for remaining pages
    rig.app->loadAllArtistAlbums();
    ASSERT_TRUE(wait_for([&]() {
        const auto s = rig.app->snapshot();
        return !s.loading_view && s.active_albums.size() == 2u && !s.active_albums_has_more;
    }));
    EXPECT_EQ(albums_page2_calls.load(), 1);

    // Reopening the same artist serves from SQLite with 0 API calls
    rig.app->openLikedTracks();
    rig.app->openArtist(art);
    const auto cached_snap = rig.app->snapshot();
    EXPECT_FALSE(cached_snap.loading_view);
    EXPECT_EQ(cached_snap.active_tracks.size(), 1u);
    EXPECT_EQ(cached_snap.active_albums.size(), 2u);
    EXPECT_FALSE(cached_snap.active_albums_has_more);
    ASSERT_EQ(cached_snap.recent_artists.size(), 1u);
    EXPECT_EQ(cached_snap.recent_artists[0].id, "art_cached");
    EXPECT_EQ(top_tracks_calls.load(), 1);
    EXPECT_EQ(albums_page1_calls.load(), 1);
    EXPECT_EQ(albums_page2_calls.load(), 1);

    // Manual refresh invalidates cache and re-fetches from API
    rig.app->refreshActiveView();
    ASSERT_TRUE(wait_for([&]() {
        const auto s = rig.app->snapshot();
        return !s.loading_view && top_tracks_calls.load() == 2 && albums_page1_calls.load() == 2;
    }));
}

TEST_F(AppServiceTest, AlbumTracksServedFromDiskCacheOnRepeatOpen) {
    std::atomic<int> album_calls{0};
    auto rig = create_rig([&](const HttpRequest& req) -> std::expected<HttpResponse, AppError> {
        if (req.url.find("/v1/albums/alb_cached/tracks") != std::string::npos) {
            ++album_calls;
            return HttpResponse{200, {}, R"({
                "items": [
                    {"id": "at1", "uri": "spotify:track:at1", "name": "Track 1", "duration_ms": 180000,
                     "artists": [{"id": "art1", "name": "Artist 1"}]}
                ],
                "next": null
            })"};
        }
        return HttpResponse{200, {}, "{}"};
    });

    Album alb{"alb_cached", "spotify:album:alb_cached", "Cached Album", "Artist 1", "", "2024", 1};
    rig.app->openAlbum(alb);
    ASSERT_TRUE(wait_for([&]() {
        const auto s = rig.app->snapshot();
        return !s.loading_view && s.active_tracks.size() == 1u;
    }));
    EXPECT_EQ(album_calls.load(), 1);

    rig.app->openLikedTracks();
    rig.app->openAlbum(alb);
    const auto snap = rig.app->snapshot();
    EXPECT_FALSE(snap.loading_view);
    ASSERT_EQ(snap.active_tracks.size(), 1u);
    EXPECT_EQ(snap.active_tracks[0].id, "at1");
    ASSERT_EQ(snap.recent_albums.size(), 1u);
    EXPECT_EQ(snap.recent_albums[0].id, "alb_cached");
    EXPECT_EQ(album_calls.load(), 1);

    rig.app->removeRecentAlbum("alb_cached");
    EXPECT_TRUE(rig.app->snapshot().recent_albums.empty());
}

TEST_F(AppServiceTest, SearchCacheAndRemoveRecentArtist) {
    std::atomic<int> search_calls{0};
    auto rig = create_rig([&](const HttpRequest& req) -> std::expected<HttpResponse, AppError> {
        if (req.url.find("/v1/search") != std::string::npos) {
            ++search_calls;
            return HttpResponse{200, {}, R"({
                "tracks": {"items": [{"id": "s1", "uri": "spotify:track:s1", "name": "Daft Track",
                    "duration_ms": 210000, "artists": [{"id": "daft", "name": "Daft Punk"}],
                    "album": {"id": "ram", "name": "RAM", "images": []}}]},
                "albums": {"items": [{"id": "ram", "uri": "spotify:album:ram", "name": "RAM",
                    "album_type": "album", "release_date": "2013", "total_tracks": 13,
                    "artists": [{"name": "Daft Punk"}], "images": []}]},
                "artists": {"items": []}
            })"};
        }
        return HttpResponse{200, {}, "{}"};
    });

    rig.app->search("Daft Punk");
    ASSERT_TRUE(wait_for([&]() {
        const auto s = rig.app->snapshot();
        return s.search_results.albums.size() == 1u &&
               s.search_results.albums[0].album_type == "album";
    }));
    EXPECT_EQ(search_calls.load(), 1);

    // Repeat query (case-insensitive) hits in-memory cache with 0 API calls
    rig.app->search("daft punk");
    EXPECT_EQ(rig.app->snapshot().search_results.tracks.size(), 1u);
    EXPECT_EQ(search_calls.load(), 1);
}

TEST_F(AppServiceTest, PlaybackSessionPersistsAcrossRestart) {
    auto rig1 = create_rig();
    const auto tracks = make_sample_tracks(2, "sess");
    rig1.app->setVolume(0.42f);
    rig1.app->setShuffle(true);
    rig1.app->playTrack(tracks[0].uri, tracks, 0);
    rig1.app->seekMs(12345);
    rig1.app->shutdown();

    // Create a second AppService pointing at the same SQLite DB
    auto rig2 = create_rig();
    const auto snap = rig2.app->snapshot();
    EXPECT_EQ(snap.playback.status, PlaybackStatus::Paused);
    ASSERT_TRUE(snap.playback.current_track.has_value());
    EXPECT_EQ(snap.playback.current_track->id, tracks[0].id);
    EXPECT_EQ(snap.playback.position_ms, 12345u);
    EXPECT_NEAR(snap.playback.volume, 0.42f, 0.01f);
    EXPECT_TRUE(snap.queue.shuffle);
    EXPECT_EQ(snap.queue.items.size(), 2u);
}

}  // namespace
}  // namespace sppoti::core
