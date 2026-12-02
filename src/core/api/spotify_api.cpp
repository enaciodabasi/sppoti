#include "core/api/spotify_api.hpp"

#include <strings.h>

#include <algorithm>
#include <iostream>
#include <nlohmann/json.hpp>
#include <thread>

namespace sppoti::core {
namespace {

std::string get_string(const nlohmann::json& j, std::string_view key,
                       std::string default_val = "") {
    if (j.contains(key) && j[key].is_string()) {
        return j[key].get<std::string>();
    }
    return default_val;
}

uint32_t get_uint32(const nlohmann::json& j, std::string_view key, uint32_t default_val = 0) {
    if (j.contains(key)) {
        if (j[key].is_number_unsigned()) return j[key].get<uint32_t>();
        if (j[key].is_number()) return static_cast<uint32_t>(j[key].get<int64_t>());
    }
    return default_val;
}

std::string extract_image_url(const nlohmann::json& j) {
    if (j.contains("images") && j["images"].is_array() && !j["images"].empty()) {
        const auto& imgs = j["images"];
        // Prefer ~300px image over 640px to reduce bandwidth and texture memory.
        for (const auto& img : imgs) {
            if (img.is_object() && img.contains("width") && img["width"].is_number() &&
                img.contains("url") && img["url"].is_string()) {
                const int w = img["width"].get<int>();
                if (w >= 200 && w <= 360) return img["url"].get<std::string>();
            }
        }
        const auto& chosen = (imgs.size() >= 2) ? imgs[imgs.size() / 2] : imgs[0];
        if (chosen.is_object() && chosen.contains("url") && chosen["url"].is_string()) {
            return chosen["url"].get<std::string>();
        }
    }
    return "";
}

std::string extract_artist_name(const nlohmann::json& j) {
    if (j.contains("artists") && j["artists"].is_array() && !j["artists"].empty()) {
        const auto& a0 = j["artists"][0];
        if (a0.is_object() && a0.contains("name") && a0["name"].is_string()) {
            return a0["name"].get<std::string>();
        }
    }
    return "";
}

Track parse_track(const nlohmann::json& track_json) {
    Track t;
    t.id = get_string(track_json, "id");
    t.uri = get_string(track_json, "uri");
    t.title = get_string(track_json, "name");
    t.duration_ms = get_uint32(track_json, "duration_ms");
    t.artist = extract_artist_name(track_json);
    if (track_json.contains("artists") && track_json["artists"].is_array() &&
        !track_json["artists"].empty() && track_json["artists"][0].is_object()) {
        t.artist_id = get_string(track_json["artists"][0], "id");
    }
    if (track_json.contains("album") && track_json["album"].is_object()) {
        t.album = get_string(track_json["album"], "name");
        t.album_id = get_string(track_json["album"], "id");
        t.art_url = extract_image_url(track_json["album"]);
    }
    return t;
}

Playlist parse_playlist(const nlohmann::json& pl_json) {
    Playlist p;
    p.id = get_string(pl_json, "id");
    p.name = get_string(pl_json, "name");
    p.snapshot_id = get_string(pl_json, "snapshot_id");
    if (pl_json.contains("owner") && pl_json["owner"].is_object()) {
        const auto& owner = pl_json["owner"];
        std::string display_name = get_string(owner, "display_name");
        p.owner = !display_name.empty() ? display_name : get_string(owner, "id");
    }
    if (pl_json.contains("items") && pl_json["items"].is_object()) {
        p.track_count = get_uint32(pl_json["items"], "total");
    } else if (pl_json.contains("tracks") && pl_json["tracks"].is_object()) {
        p.track_count = get_uint32(pl_json["tracks"], "total");
    }
    p.art_url = extract_image_url(pl_json);
    return p;
}

Album parse_album(const nlohmann::json& alb_json) {
    Album a;
    a.id = get_string(alb_json, "id");
    a.uri = get_string(alb_json, "uri");
    a.name = get_string(alb_json, "name");
    a.release_date = get_string(alb_json, "release_date");
    a.total_tracks = get_uint32(alb_json, "total_tracks");
    a.artist = extract_artist_name(alb_json);
    a.art_url = extract_image_url(alb_json);
    a.album_type = get_string(alb_json, "album_group");
    if (a.album_type.empty()) a.album_type = get_string(alb_json, "album_type");
    return a;
}

Artist parse_artist(const nlohmann::json& art_json) {
    Artist a;
    a.id = get_string(art_json, "id");
    a.uri = get_string(art_json, "uri");
    a.name = get_string(art_json, "name");
    a.image_url = extract_image_url(art_json);
    return a;
}

template <typename T, typename Fn>
void extract_items(const nlohmann::json& root, std::string_view key, std::vector<T>& out, Fn&& fn) {
    if (root.contains(key) && root[key].contains("items") && root[key]["items"].is_array()) {
        for (const auto& item : root[key]["items"]) {
            if (item.is_object()) out.push_back(fn(item));
        }
    }
}

}  // namespace

SpotifyApi::SpotifyApi(std::shared_ptr<IHttpClient> http, std::shared_ptr<OAuthClient> oauth)
    : http_(std::move(http)), oauth_(std::move(oauth)) {}

void SpotifyApi::set_sleep_fn(std::function<void(std::chrono::milliseconds)> sleep_fn) {
    sleep_fn_ = std::move(sleep_fn);
}

void SpotifyApi::cancel() {
    {
        std::lock_guard lock(cancel_mutex_);
        cancelled_.store(true, std::memory_order_release);
    }
    cancel_cv_.notify_all();
}

std::expected<HttpResponse, AppError> SpotifyApi::send_with_retry(HttpRequest req) {
    if (cancelled_.load(std::memory_order_acquire)) {
        return std::unexpected(AppError{-1, "Request cancelled", false});
    }
    auto token = oauth_->get_access_token();
    if (!token) return std::unexpected(token.error());

    auto set_auth_header = [](HttpRequest& r, const std::string& tok) {
        for (auto& [k, v] : r.headers) {
            if (k == "Authorization") {
                v = "Bearer " + tok;
                return;
            }
        }
        r.headers.emplace_back("Authorization", "Bearer " + tok);
    };

    set_auth_header(req, *token);

    bool refreshed = false;
    int retry_429_count = 0;
    static constexpr int kMax429Retries = 5;

    while (true) {
        if (cancelled_.load(std::memory_order_acquire)) {
            return std::unexpected(AppError{-1, "Request cancelled", false});
        }
        auto res = http_->send(req);
        if (!res) {
            std::cerr << "[spotify_api] HTTP send failed\n";
            return res;
        }

        if (res->status_code == 401) {
            if (refreshed) {
                std::cerr << "[spotify_api] 401 persistent after refresh\n";
                return std::unexpected(
                    AppError{401, "Spotify API returned 401 after token refresh", false});
            }
            refreshed = true;
            auto refreshed_tokens = oauth_->refresh_tokens(*token);
            if (!refreshed_tokens) {
                std::cerr << "[spotify_api] Token refresh failed on 401\n";
                return std::unexpected(refreshed_tokens.error());
            }
            *token = refreshed_tokens->access_token;
            set_auth_header(req, *token);
            continue;
        }

        if (res->status_code == 429) {
            if (++retry_429_count > kMax429Retries) {
                std::cerr << "[spotify_api] HTTP 429 retry limit exhausted\n";
                return std::unexpected(
                    AppError{429, "Spotify API rate limit retries exhausted", true});
            }
            long retry_after_sec = 1;
            for (const auto& [k, v] : res->headers) {
                if (k.size() == 11 && strcasecmp(k.c_str(), "Retry-After") == 0) {
                    try {
                        retry_after_sec = std::stol(v);
                    } catch (...) {
                        retry_after_sec = 1;
                    }
                    break;
                }
            }
            const long raw_retry_after = retry_after_sec;
            if (raw_retry_after > 120) {
                std::cerr << "[spotify_api] HTTP 429 long quota window (" << raw_retry_after
                          << "s) for " << req.url << "; failing fast\n";
                return std::unexpected(AppError{429,
                                                "Spotify API rate limited (retry after " +
                                                    std::to_string(raw_retry_after / 60) + "m)",
                                                true});
            }
            if (retry_after_sec <= 0) retry_after_sec = 1;
            if (retry_after_sec > 30) retry_after_sec = 30;
            std::cerr << "[spotify_api] HTTP 429 rate limited (" << req.url
                      << "), Retry-After: " << raw_retry_after << "s, sleeping " << retry_after_sec
                      << "s (attempt " << retry_429_count << "/" << kMax429Retries << ")\n";

            auto delay = std::chrono::milliseconds(retry_after_sec * 1000);
            if (sleep_fn_) {
                sleep_fn_(delay);
            } else {
                std::unique_lock lock(cancel_mutex_);
                if (cancel_cv_.wait_for(lock, delay, [this]() {
                        return cancelled_.load(std::memory_order_acquire);
                    })) {
                    return std::unexpected(AppError{-1, "Request cancelled", false});
                }
            }
            if (cancelled_.load(std::memory_order_acquire)) {
                return std::unexpected(AppError{-1, "Request cancelled", false});
            }
            continue;
        }

        if (res->status_code >= 200 && res->status_code < 300) {
            return *res;
        }

        std::string err_msg =
            "Spotify API request failed with HTTP " + std::to_string(res->status_code);
        try {
            auto j = nlohmann::json::parse(res->body);
            if (j.contains("error")) {
                if (j["error"].is_object() && j["error"].contains("message") &&
                    j["error"]["message"].is_string()) {
                    err_msg = j["error"]["message"].get<std::string>();
                } else if (j["error"].is_string()) {
                    err_msg = j["error"].get<std::string>();
                }
            }
        } catch (...) {
        }

        std::cerr << "[spotify_api] Request failed with HTTP " << res->status_code << " ("
                  << req.url << "): " << err_msg << '\n';
        return std::unexpected(AppError{res->status_code, std::move(err_msg), false});
    }
}

template <typename T, typename Fn>
std::expected<std::vector<T>, AppError> SpotifyApi::paginate(std::string url, Fn&& extract_fn) {
    std::vector<T> all_items;
    size_t page_count = 0;
    static constexpr size_t kMaxPages = 500;

    while (!url.empty()) {
        if (++page_count > kMaxPages) {
            std::cerr << "[spotify_api] Pagination exceeded maximum page limit (500)\n";
            return std::unexpected(AppError{1019, "Pagination exceeded maximum page limit", false});
        }
        if (!url.starts_with("https://api.spotify.com/")) {
            std::cerr << "[spotify_api] Insecure pagination URL rejected\n";
            return std::unexpected(AppError{
                1020, "Invalid pagination URL: must start with https://api.spotify.com/", false});
        }

        HttpRequest req{"GET", url};
        auto res = send_with_retry(req);
        if (!res) return std::unexpected(res.error());

        try {
            auto j = nlohmann::json::parse(res->body);
            if (j.contains("items") && j["items"].is_array()) {
                for (const auto& item : j["items"]) {
                    extract_fn(item, all_items);
                }
            }

            if (j.contains("next") && !j["next"].is_null() && j["next"].is_string()) {
                url = j["next"].get<std::string>();
            } else {
                url.clear();
            }
        } catch (const std::exception& e) {
            std::cerr << "[spotify_api] Failed to parse paginated response\n";
            return std::unexpected(AppError{
                1018, "Failed to parse paginated response: " + std::string(e.what()), false});
        }
    }

    return all_items;
}

std::expected<std::string, AppError> SpotifyApi::get_current_user_display_name() {
    HttpRequest req{"GET", "https://api.spotify.com/v1/me"};
    auto res = send_with_retry(req);
    if (!res) return std::unexpected(res.error());

    try {
        auto j = nlohmann::json::parse(res->body);
        std::string display_name = get_string(j, "display_name");
        if (!display_name.empty()) return display_name;
        std::string id = get_string(j, "id");
        if (!id.empty()) return id;
        return std::string("User");
    } catch (const std::exception& e) {
        std::cerr << "[spotify_api] Failed to parse user profile\n";
        return std::unexpected(AppError{
            1017, "Failed to parse Spotify user profile: " + std::string(e.what()), false});
    }
}

std::expected<std::vector<Track>, AppError> SpotifyApi::get_liked_tracks(uint32_t page_limit) {
    return paginate<Track>(
        "https://api.spotify.com/v1/me/tracks?limit=" + std::to_string(page_limit) + "&offset=0",
        [](const nlohmann::json& item, std::vector<Track>& out) {
            if (item.contains("track") && item["track"].is_object()) {
                out.push_back(parse_track(item["track"]));
            }
        });
}

std::expected<std::vector<Playlist>, AppError> SpotifyApi::get_user_playlists(uint32_t page_limit) {
    return paginate<Playlist>(
        "https://api.spotify.com/v1/me/playlists?limit=" + std::to_string(page_limit) + "&offset=0",
        [](const nlohmann::json& item, std::vector<Playlist>& out) {
            if (item.is_object()) {
                out.push_back(parse_playlist(item));
            }
        });
}

std::expected<std::vector<Track>, AppError> SpotifyApi::get_playlist_tracks(
    std::string_view playlist_id, uint32_t page_limit) {
    auto extract_item = [](const nlohmann::json& item, std::vector<Track>& out) {
        if (item.contains("track") && item["track"].is_object()) {
            out.push_back(parse_track(item["track"]));
        } else if (item.contains("item") && item["item"].is_object()) {
            out.push_back(parse_track(item["item"]));
        }
    };
    const std::string encoded_id = url_encode(playlist_id);
    const std::string query = "?limit=" + std::to_string(page_limit) + "&offset=0";
    auto res = paginate<Track>(
        "https://api.spotify.com/v1/playlists/" + encoded_id + "/items" + query, extract_item);
    if (!res && res.error().code == 404) {
        res = paginate<Track>(
            "https://api.spotify.com/v1/playlists/" + encoded_id + "/tracks" + query, extract_item);
    }
    if (!res && res.error().code == 403) {
        return std::unexpected(
            AppError{403,
                     "Spotify restricts reading tracks from third-party playlists in Development "
                     "Mode (HTTP 403)",
                     false});
    }
    return res;
}

std::expected<std::vector<Track>, AppError> SpotifyApi::get_album_tracks(
    std::string_view album_id, std::string_view album_name, std::string_view album_art_url,
    uint32_t page_limit) {
    const std::string fallback_album(album_name);
    const std::string fallback_art(album_art_url);
    return paginate<Track>("https://api.spotify.com/v1/albums/" + url_encode(album_id) +
                               "/tracks?limit=" + std::to_string(page_limit) + "&offset=0",
                           [&](const nlohmann::json& item, std::vector<Track>& out) {
                               if (!item.is_object()) return;
                               Track t = parse_track(item);
                               if (t.album.empty()) t.album = fallback_album;
                               if (t.art_url.empty()) t.art_url = fallback_art;
                               out.push_back(std::move(t));
                           });
}

std::expected<std::vector<Track>, AppError> SpotifyApi::get_artist_top_tracks(
    std::string_view artist_id, std::string_view artist_name) {
    if (!artist_name.empty()) {
        const std::string encoded_q = url_encode("artist:\"" + std::string(artist_name) + "\"");
        HttpRequest sreq{"GET", "https://api.spotify.com/v1/search?q=" + encoded_q +
                                    "&type=track&limit=10&offset=0"};
        auto sres = send_with_retry(sreq);
        if (!sres) return std::unexpected(sres.error());
        try {
            auto sj = nlohmann::json::parse(sres->body);
            std::vector<Track> tracks;
            extract_items(sj, "tracks", tracks, parse_track);
            return tracks;
        } catch (const std::exception& e) {
            return std::unexpected(AppError{
                1022, "Failed to parse artist top tracks: " + std::string(e.what()), false});
        }
    }

    HttpRequest req{"GET",
                    "https://api.spotify.com/v1/artists/" + url_encode(artist_id) + "/top-tracks"};
    auto res = send_with_retry(req);
    if (!res) return std::unexpected(res.error());

    try {
        auto j = nlohmann::json::parse(res->body);
        std::vector<Track> tracks;
        if (j.contains("tracks") && j["tracks"].is_array()) {
            for (const auto& item : j["tracks"]) {
                if (item.is_object()) tracks.push_back(parse_track(item));
            }
        }
        return tracks;
    } catch (const std::exception& e) {
        std::cerr << "[spotify_api] Failed to parse artist top tracks\n";
        return std::unexpected(
            AppError{1022, "Failed to parse artist top tracks: " + std::string(e.what()), false});
    }
}

std::expected<ArtistAlbumsPage, AppError> SpotifyApi::get_artist_albums_page(
    std::string_view artist_id, std::string_view artist_name, std::string_view next_url,
    uint32_t limit) {
    auto parse_page_body =
        [](const std::string& body) -> std::expected<ArtistAlbumsPage, AppError> {
        try {
            auto j = nlohmann::json::parse(body);
            const nlohmann::json* container = &j;
            if (j.contains("albums") && j["albums"].is_object()) {
                container = &j["albums"];
            }
            ArtistAlbumsPage page;
            if (container->contains("items") && (*container)["items"].is_array()) {
                for (const auto& item : (*container)["items"]) {
                    if (!item.is_object()) continue;
                    Album a = parse_album(item);
                    const bool dup = std::any_of(page.albums.begin(), page.albums.end(),
                                                 [&](const Album& x) { return x.id == a.id; });
                    if (!dup) page.albums.push_back(std::move(a));
                }
            }
            if (container->contains("next") && (*container)["next"].is_string()) {
                page.next_url = (*container)["next"].get<std::string>();
            }
            return page;
        } catch (const std::exception& e) {
            return std::unexpected(
                AppError{1023, "Failed to parse artist albums: " + std::string(e.what()), false});
        }
    };

    if (!next_url.empty()) {
        if (!next_url.starts_with("https://api.spotify.com/")) {
            return std::unexpected(AppError{
                1020, "Invalid pagination URL: must start with https://api.spotify.com/", false});
        }
        HttpRequest req{"GET", std::string(next_url)};
        auto res = send_with_retry(req);
        if (!res) return std::unexpected(res.error());
        return parse_page_body(res->body);
    }

    const uint32_t max_allowed = artist_albums_limit_10_.load() ? 10u : 50u;
    const uint32_t req_limit = std::clamp(limit, 1u, max_allowed);
    auto fetch_initial = [&](uint32_t page_limit) -> std::expected<ArtistAlbumsPage, AppError> {
        HttpRequest req{"GET", "https://api.spotify.com/v1/artists/" + url_encode(artist_id) +
                                   "/albums?include_groups=album,single&limit=" +
                                   std::to_string(page_limit) + "&offset=0"};
        auto res = send_with_retry(req);
        if (!res) return std::unexpected(res.error());
        return parse_page_body(res->body);
    };

    auto res = fetch_initial(req_limit);
    if (!res && res.error().code == 400 && req_limit > 10) {
        artist_albums_limit_10_.store(true);
        res = fetch_initial(10);
    }
    if (res) return res;

    if ((res.error().code == 403 || res.error().code == 404) && !artist_name.empty()) {
        const std::string encoded_q = url_encode("artist:\"" + std::string(artist_name) + "\"");
        HttpRequest sreq{
            "GET", "https://api.spotify.com/v1/search?q=" + encoded_q + "&type=album&limit=10"};
        auto sres = send_with_retry(sreq);
        if (sres) {
            auto parsed = parse_page_body(sres->body);
            if (parsed) return parsed;
        }
    }
    return std::unexpected(res.error());
}

std::expected<std::vector<Album>, AppError> SpotifyApi::get_artist_albums(
    std::string_view artist_id, std::string_view artist_name, uint32_t limit) {
    auto page = get_artist_albums_page(artist_id, artist_name, "", limit);
    if (!page) return std::unexpected(page.error());
    return std::move(page->albums);
}

std::expected<SearchResults, AppError> SpotifyApi::search(std::string_view query, uint32_t limit) {
    if (query.find_first_not_of(" \t\r\n") == std::string_view::npos) {
        return SearchResults{};
    }
    const uint32_t clamped_limit = std::clamp(limit, 1u, 10u);
    std::string url = "https://api.spotify.com/v1/search?q=" + url_encode(query) +
                      "&type=track,album,artist,playlist&limit=" + std::to_string(clamped_limit);

    HttpRequest req{"GET", url};
    auto res = send_with_retry(req);
    if (!res) return std::unexpected(res.error());

    try {
        auto j = nlohmann::json::parse(res->body);
        SearchResults results;
        extract_items(j, "tracks", results.tracks, parse_track);
        extract_items(j, "albums", results.albums, parse_album);
        extract_items(j, "artists", results.artists, parse_artist);
        extract_items(j, "playlists", results.playlists, parse_playlist);
        return results;
    } catch (const std::exception& e) {
        std::cerr << "[spotify_api] Failed to parse search results\n";
        return std::unexpected(
            AppError{1021, "Failed to parse search results: " + std::string(e.what()), false});
    }
}

std::expected<void, AppError> SpotifyApi::save_track(std::string_view track_id) {
    if (track_id.empty()) return std::unexpected(AppError{400, "Empty track id", false});
    HttpRequest req{"PUT", "https://api.spotify.com/v1/me/tracks?ids=" + url_encode(track_id)};
    req.headers.emplace_back("Content-Type", "application/json");
    auto res = send_with_retry(req);
    if (!res) return std::unexpected(res.error());
    return {};
}

std::expected<void, AppError> SpotifyApi::remove_saved_track(std::string_view track_id) {
    if (track_id.empty()) return std::unexpected(AppError{400, "Empty track id", false});
    HttpRequest req{"DELETE", "https://api.spotify.com/v1/me/tracks?ids=" + url_encode(track_id)};
    auto res = send_with_retry(req);
    if (!res) return std::unexpected(res.error());
    return {};
}

std::expected<std::vector<Album>, AppError> SpotifyApi::get_saved_albums(uint32_t limit) {
    const uint32_t clamped = std::clamp(limit, 1u, 50u);
    HttpRequest req{"GET", "https://api.spotify.com/v1/me/albums?limit=" + std::to_string(clamped)};
    auto res = send_with_retry(req);
    if (!res) return std::unexpected(res.error());
    try {
        auto j = nlohmann::json::parse(res->body);
        std::vector<Album> out;
        if (j.contains("items") && j["items"].is_array()) {
            for (const auto& item : j["items"]) {
                if (item.is_object() && item.contains("album") && item["album"].is_object()) {
                    out.push_back(parse_album(item["album"]));
                }
            }
        }
        return out;
    } catch (const std::exception& e) {
        return std::unexpected(
            AppError{1022, std::string("Parse saved albums: ") + e.what(), false});
    }
}

std::expected<std::vector<Artist>, AppError> SpotifyApi::get_followed_artists(uint32_t limit) {
    const uint32_t clamped = std::clamp(limit, 1u, 50u);
    HttpRequest req{"GET", "https://api.spotify.com/v1/me/following?type=artist&limit=" +
                               std::to_string(clamped)};
    auto res = send_with_retry(req);
    if (!res) return std::unexpected(res.error());
    try {
        auto j = nlohmann::json::parse(res->body);
        std::vector<Artist> out;
        if (j.contains("artists") && j["artists"].is_object() && j["artists"].contains("items") &&
            j["artists"]["items"].is_array()) {
            for (const auto& item : j["artists"]["items"]) {
                if (item.is_object()) out.push_back(parse_artist(item));
            }
        }
        return out;
    } catch (const std::exception& e) {
        return std::unexpected(
            AppError{1023, std::string("Parse followed artists: ") + e.what(), false});
    }
}

std::expected<Playlist, AppError> SpotifyApi::create_playlist(std::string_view name) {
    if (name.empty()) return std::unexpected(AppError{400, "Playlist name cannot be empty", false});
    HttpRequest me_req{"GET", "https://api.spotify.com/v1/me"};
    auto me_res = send_with_retry(me_req);
    if (!me_res) return std::unexpected(me_res.error());
    std::string user_id;
    try {
        auto j = nlohmann::json::parse(me_res->body);
        user_id = get_string(j, "id");
    } catch (...) {
    }
    if (user_id.empty())
        return std::unexpected(AppError{500, "Could not resolve Spotify user id", false});

    HttpRequest req{"POST",
                    "https://api.spotify.com/v1/users/" + url_encode(user_id) + "/playlists"};
    req.headers.emplace_back("Content-Type", "application/json");
    req.body = nlohmann::json{{"name", std::string(name)}, {"public", false}}.dump();
    auto res = send_with_retry(req);
    if (!res) return std::unexpected(res.error());
    try {
        return parse_playlist(nlohmann::json::parse(res->body));
    } catch (const std::exception& e) {
        return std::unexpected(
            AppError{1024, std::string("Parse created playlist: ") + e.what(), false});
    }
}

std::expected<void, AppError> SpotifyApi::add_track_to_playlist(std::string_view playlist_id,
                                                                std::string_view track_uri) {
    if (playlist_id.empty() || track_uri.empty())
        return std::unexpected(AppError{400, "Missing playlist id or track uri", false});
    HttpRequest req{"POST",
                    "https://api.spotify.com/v1/playlists/" + url_encode(playlist_id) + "/tracks"};
    req.headers.emplace_back("Content-Type", "application/json");
    req.body = nlohmann::json{{"uris", nlohmann::json::array({std::string(track_uri)})}}.dump();
    auto res = send_with_retry(req);
    if (!res) return std::unexpected(res.error());
    return {};
}

std::expected<void, AppError> SpotifyApi::remove_track_from_playlist(std::string_view playlist_id,
                                                                     std::string_view track_uri) {
    if (playlist_id.empty() || track_uri.empty())
        return std::unexpected(AppError{400, "Missing playlist id or track uri", false});
    HttpRequest req{"DELETE",
                    "https://api.spotify.com/v1/playlists/" + url_encode(playlist_id) + "/tracks"};
    req.headers.emplace_back("Content-Type", "application/json");
    req.body =
        nlohmann::json{
            {"tracks", nlohmann::json::array({nlohmann::json{{"uri", std::string(track_uri)}}})}}
            .dump();
    auto res = send_with_retry(req);
    if (!res) return std::unexpected(res.error());
    return {};
}

}  // namespace sppoti::core
