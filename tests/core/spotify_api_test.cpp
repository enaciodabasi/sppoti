#include "core/api/spotify_api.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "core/api/http_client.hpp"
#include "core/auth/oauth_client.hpp"
#include "core/auth/secret_store.hpp"
#include "core/types.hpp"

namespace sppoti::core {
namespace {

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

std::pair<std::shared_ptr<SpotifyApi>, std::shared_ptr<FakeHttpClient>> create_api_rig(
    std::shared_ptr<FakeHttpClient> http, const AuthTokens& initial_tokens) {
    auto store = std::make_shared<FakeSecretStore>();
    store->set_tokens(initial_tokens);
    auto oauth = std::make_shared<OAuthClient>("test_client", http, store, 43821);
    auto api = std::make_shared<SpotifyApi>(http, oauth);
    return {api, http};
}

// AC2: Fetch current user display name
TEST(SpotifyApiTest, AC2_GetCurrentUserDisplayName) {
    auto http = std::make_shared<FakeHttpClient>([](const HttpRequest& req) {
        EXPECT_EQ(req.method, "GET");
        EXPECT_EQ(req.url, "https://api.spotify.com/v1/me");
        const std::string json = R"({"display_name":"Sppoti User","id":"sppoti_user_1"})";
        return HttpResponse{200, {}, json};
    });

    auto [api, client] = create_api_rig(http, AuthTokens{"valid_at", "rt", "scope", 9999999999});
    auto name = api->get_current_user_display_name();
    ASSERT_TRUE(name.has_value());
    EXPECT_EQ(*name, "Sppoti User");
}

// AC2: Paginate multi-page Liked Songs into domain Track objects
TEST(SpotifyApiTest, AC2_LikedSongsMultiPagePagination) {
    auto http = std::make_shared<FakeHttpClient>([](const HttpRequest& req) {
        if (req.url.find("offset=0") != std::string::npos ||
            req.url.find("offset=") == std::string::npos) {
            const std::string p1 = R"({
                "items": [
                    {
                        "added_at": "2024-01-01T00:00:00Z",
                        "track": {
                            "id": "t1", "uri": "spotify:track:t1", "name": "Song 1",
                            "duration_ms": 180000,
                            "artists": [{"name": "Artist 1"}],
                            "album": {"name": "Album 1", "images": [{"url": "https://img/1.png"}]}
                        }
                    },
                    {
                        "added_at": "2024-01-02T00:00:00Z",
                        "track": {
                            "id": "t2", "uri": "spotify:track:t2", "name": "Song 2",
                            "duration_ms": 200000,
                            "artists": [{"name": "Artist 2"}],
                            "album": {"name": "Album 2", "images": [{"url": "https://img/2.png"}]}
                        }
                    }
                ],
                "next": "https://api.spotify.com/v1/me/tracks?offset=2&limit=2",
                "total": 3
            })";
            return HttpResponse{200, {}, p1};
        } else {
            const std::string p2 = R"({
                "items": [
                    {
                        "added_at": "2024-01-03T00:00:00Z",
                        "track": {
                            "id": "t3", "uri": "spotify:track:t3", "name": "Song 3",
                            "duration_ms": 220000,
                            "artists": [{"name": "Artist 3"}],
                            "album": {"name": "Album 3", "images": []}
                        }
                    }
                ],
                "next": null,
                "total": 3
            })";
            return HttpResponse{200, {}, p2};
        }
    });

    auto [api, client] = create_api_rig(http, AuthTokens{"valid_at", "rt", "scope", 9999999999});
    auto tracks = api->get_liked_tracks(2);
    ASSERT_TRUE(tracks.has_value());
    ASSERT_EQ(tracks->size(), 3u);

    EXPECT_EQ((*tracks)[0].id, "t1");
    EXPECT_EQ((*tracks)[0].title, "Song 1");
    EXPECT_EQ((*tracks)[0].artist, "Artist 1");
    EXPECT_EQ((*tracks)[0].art_url, "https://img/1.png");

    EXPECT_EQ((*tracks)[1].id, "t2");
    EXPECT_EQ((*tracks)[2].id, "t3");
}

// AC2: Paginate user playlists into domain Playlist objects
TEST(SpotifyApiTest, AC2_PlaylistsMultiPagePagination) {
    auto http = std::make_shared<FakeHttpClient>([](const HttpRequest& req) {
        if (req.url.find("offset=0") != std::string::npos ||
            req.url.find("offset=") == std::string::npos) {
            const std::string p1 = R"({
                "items": [
                    {
                        "id": "pl1", "name": "Favorites", "owner": {"display_name": "User"},
                        "snapshot_id": "snap1", "tracks": {"total": 42},
                        "images": [{"url": "https://img/fav.jpg"}]
                    }
                ],
                "next": "https://api.spotify.com/v1/me/playlists?offset=1&limit=1",
                "total": 2
            })";
            return HttpResponse{200, {}, p1};
        } else {
            const std::string p2 = R"({
                "items": [
                    {
                        "id": "pl2", "name": "Chill", "owner": {"display_name": "User"},
                        "snapshot_id": "snap2", "tracks": {"total": 15},
                        "images": []
                    }
                ],
                "next": null,
                "total": 2
            })";
            return HttpResponse{200, {}, p2};
        }
    });

    auto [api, client] = create_api_rig(http, AuthTokens{"valid_at", "rt", "scope", 9999999999});
    auto playlists = api->get_user_playlists(1);
    ASSERT_TRUE(playlists.has_value());
    ASSERT_EQ(playlists->size(), 2u);

    EXPECT_EQ((*playlists)[0].id, "pl1");
    EXPECT_EQ((*playlists)[0].name, "Favorites");
    EXPECT_EQ((*playlists)[0].track_count, 42u);
    EXPECT_EQ((*playlists)[0].art_url, "https://img/fav.jpg");

    EXPECT_EQ((*playlists)[1].id, "pl2");
    EXPECT_EQ((*playlists)[1].name, "Chill");
    EXPECT_EQ((*playlists)[1].track_count, 15u);
}

// AC2: Paginate playlist tracks
TEST(SpotifyApiTest, AC2_PlaylistTracksPagination) {
    auto http = std::make_shared<FakeHttpClient>([](const HttpRequest& req) {
        EXPECT_NE(req.url.find("/v1/playlists/pl1/tracks"), std::string::npos);
        const std::string json = R"({
            "items": [
                {
                    "track": {
                        "id": "pt1", "uri": "spotify:track:pt1", "name": "PL Track 1",
                        "duration_ms": 210000,
                        "artists": [{"name": "PL Artist"}],
                        "album": {"name": "PL Album", "images": []}
                    }
                }
            ],
            "next": null,
            "total": 1
        })";
        return HttpResponse{200, {}, json};
    });

    auto [api, client] = create_api_rig(http, AuthTokens{"valid_at", "rt", "scope", 9999999999});
    auto tracks = api->get_playlist_tracks("pl1");
    ASSERT_TRUE(tracks.has_value());
    ASSERT_EQ(tracks->size(), 1u);
    EXPECT_EQ((*tracks)[0].id, "pt1");
    EXPECT_EQ((*tracks)[0].title, "PL Track 1");
}

// AC2: 401 triggers single-flight token refresh and retries request
TEST(SpotifyApiTest, AC2_SingleFlight401RefreshAndRetry) {
    std::atomic<int> api_attempts{0};
    auto http = std::make_shared<FakeHttpClient>([&](const HttpRequest& req) {
        if (req.url == "https://accounts.spotify.com/api/token") {
            const std::string json =
                R"({"access_token":"refreshed_at_123","token_type":"Bearer","expires_in":3600})";
            return HttpResponse{200, {}, json};
        }

        int attempt = api_attempts.fetch_add(1);
        if (attempt == 0) {
            return HttpResponse{
                401, {}, R"({"error":{"status":401,"message":"The access token expired"}})"};
        }
        return HttpResponse{200, {}, R"({"display_name":"Refreshed User","id":"u1"})"};
    });

    auto [api, client] = create_api_rig(http, AuthTokens{"stale_at", "rt", "scope", 1000});
    auto res = api->get_current_user_display_name();
    ASSERT_TRUE(res.has_value());
    EXPECT_EQ(*res, "Refreshed User");
    EXPECT_EQ(api_attempts.load(), 2);
}

// AC2: 429 Retry-After honors backoff delay
TEST(SpotifyApiTest, AC2_RateLimit429RetryAfterBackoff) {
    std::atomic<int> attempts{0};
    std::chrono::milliseconds recorded_sleep{0};

    auto http = std::make_shared<FakeHttpClient>([&](const HttpRequest&) {
        int a = attempts.fetch_add(1);
        if (a == 0) {
            std::vector<std::pair<std::string, std::string>> headers{{"Retry-After", "2"}};
            return HttpResponse{429, headers, "Rate limited"};
        }
        return HttpResponse{200, {}, R"({"display_name":"Patient User","id":"u1"})"};
    });

    auto [api, client] = create_api_rig(http, AuthTokens{"valid_at", "rt", "scope", 9999999999});
    api->set_sleep_fn([&](std::chrono::milliseconds ms) { recorded_sleep = ms; });

    auto res = api->get_current_user_display_name();
    ASSERT_TRUE(res.has_value());
    EXPECT_EQ(*res, "Patient User");
    EXPECT_EQ(recorded_sleep, 2000ms);
    EXPECT_EQ(attempts.load(), 2);
}

// AC2: 429 Retry-After is capped at 30 seconds
TEST(SpotifyApiTest, AC2_RateLimit429CappedAt30Seconds) {
    std::atomic<int> attempts{0};
    std::chrono::milliseconds recorded_sleep{0};

    auto http = std::make_shared<FakeHttpClient>([&](const HttpRequest&) {
        int a = attempts.fetch_add(1);
        if (a == 0) {
            std::vector<std::pair<std::string, std::string>> headers{{"Retry-After", "60"}};
            return HttpResponse{429, headers, "Rate limited"};
        }
        return HttpResponse{200, {}, R"({"display_name":"Patient User","id":"u1"})"};
    });

    auto [api, client] = create_api_rig(http, AuthTokens{"valid_at", "rt", "scope", 9999999999});
    api->set_sleep_fn([&](std::chrono::milliseconds ms) { recorded_sleep = ms; });

    auto res = api->get_current_user_display_name();
    ASSERT_TRUE(res.has_value());
    EXPECT_EQ(recorded_sleep, 30000ms);
}

// AC3: SpotifyApi::search queries and parses tracks, albums, artists, playlists
TEST(SpotifyApiTest, AC3_SearchParsesTracksAlbumsArtistsPlaylists) {
    auto http = std::make_shared<FakeHttpClient>([](const HttpRequest& req) {
        EXPECT_EQ(req.method, "GET");
        EXPECT_NE(req.url.find("/v1/search"), std::string::npos);

        const std::string json = R"({
            "tracks": {
                "items": [
                    {
                        "id": "st1", "uri": "spotify:track:st1", "name": "Search Track",
                        "duration_ms": 240000,
                        "artists": [{"name": "Search Artist"}],
                        "album": {"name": "Search Album", "images": [{"url": "https://img/st.jpg"}]}
                    }
                ]
            },
            "albums": {
                "items": [
                    {
                        "id": "salb1", "uri": "spotify:album:salb1", "name": "Search Album",
                        "artists": [{"name": "Search Artist"}], "release_date": "2024-01-01",
                        "total_tracks": 10, "images": [{"url": "https://img/salb.jpg"}]
                    }
                ]
            },
            "artists": {
                "items": [
                    {
                        "id": "sart1", "uri": "spotify:artist:sart1", "name": "Search Artist",
                        "images": [{"url": "https://img/sart.jpg"}]
                    }
                ]
            },
            "playlists": {
                "items": [
                    {
                        "id": "spl1", "name": "Search Playlist", "owner": {"display_name": "Curator"},
                        "snapshot_id": "snaps1", "tracks": {"total": 50},
                        "images": [{"url": "https://img/spl.jpg"}]
                    }
                ]
            }
        })";
        return HttpResponse{200, {}, json};
    });

    auto [api, client] = create_api_rig(http, AuthTokens{"valid_at", "rt", "scope", 9999999999});
    auto search_res = api->search("Search Query");
    ASSERT_TRUE(search_res.has_value());

    ASSERT_EQ(search_res->tracks.size(), 1u);
    EXPECT_EQ(search_res->tracks[0].id, "st1");
    EXPECT_EQ(search_res->tracks[0].title, "Search Track");

    ASSERT_EQ(search_res->albums.size(), 1u);
    EXPECT_EQ(search_res->albums[0].id, "salb1");
    EXPECT_EQ(search_res->albums[0].name, "Search Album");

    ASSERT_EQ(search_res->artists.size(), 1u);
    EXPECT_EQ(search_res->artists[0].id, "sart1");
    EXPECT_EQ(search_res->artists[0].name, "Search Artist");

    ASSERT_EQ(search_res->playlists.size(), 1u);
    EXPECT_EQ(search_res->playlists[0].id, "spl1");
    EXPECT_EQ(search_res->playlists[0].name, "Search Playlist");
}

// AC4: HTTP network failure returns structured AppError
TEST(SpotifyApiTest, AC4_HttpNetworkFailureReturnsAppError) {
    auto http = std::make_shared<FakeHttpClient>([](const HttpRequest&) {
        return std::unexpected(AppError{-2, "Connection refused", true});
    });

    auto [api, client] = create_api_rig(http, AuthTokens{"valid_at", "rt", "scope", 9999999999});
    auto res = api->get_current_user_display_name();
    ASSERT_FALSE(res.has_value());
    EXPECT_NE(res.error().code, 0);
    EXPECT_TRUE(res.error().recoverable);
}

// AC4: Persistent 401 after refresh returns structured AppError
TEST(SpotifyApiTest, AC4_Persistent401AfterRefreshReturnsAppError) {
    auto http = std::make_shared<FakeHttpClient>([](const HttpRequest& req) {
        if (req.url == "https://accounts.spotify.com/api/token") {
            const std::string json =
                R"({"access_token":"refreshed_at","token_type":"Bearer","expires_in":3600})";
            return HttpResponse{200, {}, json};
        }
        return HttpResponse{401, {}, R"({"error":{"status":401,"message":"Revoked token"}})"};
    });

    auto [api, client] = create_api_rig(http, AuthTokens{"stale_at", "rt", "scope", 1000});
    auto res = api->get_current_user_display_name();
    ASSERT_FALSE(res.has_value());
    EXPECT_NE(res.error().code, 0);
}

// AC4: Malformed JSON response returns structured AppError
TEST(SpotifyApiTest, AC4_MalformedJsonReturnsAppError) {
    auto http = std::make_shared<FakeHttpClient>(
        [](const HttpRequest&) { return HttpResponse{200, {}, "{ broken json invalid"}; });

    auto [api, client] = create_api_rig(http, AuthTokens{"valid_at", "rt", "scope", 9999999999});
    auto res = api->get_current_user_display_name();
    ASSERT_FALSE(res.has_value());
    EXPECT_NE(res.error().code, 0);
}

// AC2: Persistent 429 returns recoverable AppError after bounded retries
TEST(SpotifyApiTest, AC2_Persistent429ReturnsRecoverableAppErrorAfterBoundedRetries) {
    std::atomic<int> attempts{0};
    int sleep_invocations = 0;

    auto http = std::make_shared<FakeHttpClient>([&](const HttpRequest&) {
        attempts.fetch_add(1);
        std::vector<std::pair<std::string, std::string>> headers{{"Retry-After", "1"}};
        return HttpResponse{429, headers, "Rate limited"};
    });

    auto [api, client] = create_api_rig(http, AuthTokens{"valid_at", "rt", "scope", 9999999999});
    api->set_sleep_fn([&](std::chrono::milliseconds) { ++sleep_invocations; });

    auto res = api->get_current_user_display_name();
    ASSERT_FALSE(res.has_value());
    EXPECT_EQ(res.error().code, 429);
    EXPECT_TRUE(res.error().recoverable);
    // 1 initial attempt + 5 retries = 6 attempts total
    EXPECT_EQ(attempts.load(), 6);
    EXPECT_EQ(sleep_invocations, 5);
}

// AC2: Paginate rejects non-https://api.spotify.com/ next URL without sending Bearer token
TEST(SpotifyApiTest, AC2_PaginateRejectsNonSpotifyNextUrlWithoutSendingBearerToken) {
    auto http = std::make_shared<FakeHttpClient>([](const HttpRequest& req) {
        if (req.url.find("offset=0") != std::string::npos) {
            const std::string p1 = R"({
                "items": [
                    {
                        "added_at": "2024-01-01T00:00:00Z",
                        "track": {
                            "id": "t1", "uri": "spotify:track:t1", "name": "Song 1",
                            "duration_ms": 180000,
                            "artists": [{"name": "Artist 1"}],
                            "album": {"name": "Album 1", "images": []}
                        }
                    }
                ],
                "next": "https://attacker.example.com/steal-token",
                "total": 2
            })";
            return HttpResponse{200, {}, p1};
        }
        return HttpResponse{200, {}, "{}"};
    });

    auto [api, client] =
        create_api_rig(http, AuthTokens{"secret_bearer_token", "rt", "scope", 9999999999});
    auto res = api->get_liked_tracks(2);
    ASSERT_FALSE(res.has_value());
    EXPECT_EQ(res.error().code, 1020);

    for (const auto& sent_req : client->requests()) {
        EXPECT_TRUE(sent_req.url.starts_with("https://api.spotify.com/"));
        EXPECT_EQ(sent_req.url.find("attacker.example.com"), std::string::npos);
    }
}

// AC2: JSON null values for optional fields do not throw and parse safely
TEST(SpotifyApiTest, AC2_JsonNullOptionalFieldsHandledSafely) {
    auto http = std::make_shared<FakeHttpClient>([](const HttpRequest& req) {
        if (req.url == "https://api.spotify.com/v1/me") {
            const std::string profile_json = R"({
                "display_name": null,
                "id": "user_id_null_dn"
            })";
            return HttpResponse{200, {}, profile_json};
        }
        if (req.url.find("/v1/me/playlists") != std::string::npos) {
            const std::string pl_json = R"({
                "items": [
                    {
                        "id": "pl_null",
                        "name": "Null Fields Playlist",
                        "owner": {"display_name": null, "id": "fallback_owner"},
                        "snapshot_id": null,
                        "tracks": {"total": 5},
                        "images": [{"url": null}]
                    }
                ],
                "next": null,
                "total": 1
            })";
            return HttpResponse{200, {}, pl_json};
        }
        if (req.url.find("/v1/me/tracks") != std::string::npos) {
            const std::string tracks_json = R"({
                "items": [
                    {
                        "added_at": "2024-01-01T00:00:00Z",
                        "track": {
                            "id": "t_null", "uri": null, "name": "Null Track",
                            "duration_ms": null,
                            "artists": [{"name": null}],
                            "album": {"name": null, "images": [{"url": null}]}
                        }
                    }
                ],
                "next": null,
                "total": 1
            })";
            return HttpResponse{200, {}, tracks_json};
        }
        return HttpResponse{404, {}, "{}"};
    });

    auto [api, client] = create_api_rig(http, AuthTokens{"valid_at", "rt", "scope", 9999999999});

    // 1. Profile display_name null falls back to ID
    auto name = api->get_current_user_display_name();
    ASSERT_TRUE(name.has_value());
    EXPECT_EQ(*name, "user_id_null_dn");

    // 2. Playlist owner.display_name null falls back to owner.id; images[0].url null gives empty
    // art_url
    auto playlists = api->get_user_playlists(1);
    ASSERT_TRUE(playlists.has_value());
    ASSERT_EQ(playlists->size(), 1u);
    EXPECT_EQ((*playlists)[0].owner, "fallback_owner");
    EXPECT_EQ((*playlists)[0].art_url, "");

    // 3. Track album images[0].url null and artist name null give empty strings
    auto tracks = api->get_liked_tracks(1);
    ASSERT_TRUE(tracks.has_value());
    ASSERT_EQ(tracks->size(), 1u);
    EXPECT_EQ((*tracks)[0].artist, "");
    EXPECT_EQ((*tracks)[0].art_url, "");
}

}  // namespace
}  // namespace sppoti::core
