#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <expected>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "core/api/http_client.hpp"
#include "core/auth/oauth_client.hpp"
#include "core/types.hpp"

namespace sppoti::core {

struct ArtistAlbumsPage {
    std::vector<Album> albums{};
    std::string next_url{};
};

class SpotifyApi {
public:
    explicit SpotifyApi(std::shared_ptr<IHttpClient> http, std::shared_ptr<OAuthClient> oauth);
    ~SpotifyApi() = default;

    std::expected<std::string, AppError> get_current_user_display_name();
    std::expected<std::vector<Track>, AppError> get_liked_tracks(uint32_t page_limit = 50);
    std::expected<std::vector<Playlist>, AppError> get_user_playlists(uint32_t page_limit = 50);
    std::expected<std::vector<Track>, AppError> get_playlist_tracks(std::string_view playlist_id,
                                                                    uint32_t page_limit = 50);
    std::expected<std::vector<Track>, AppError> get_album_tracks(
        std::string_view album_id, std::string_view album_name = "",
        std::string_view album_art_url = "", uint32_t page_limit = 50);
    std::expected<std::vector<Track>, AppError> get_artist_top_tracks(
        std::string_view artist_id, std::string_view artist_name = "");
    std::expected<std::vector<Album>, AppError> get_artist_albums(std::string_view artist_id,
                                                                  std::string_view artist_name = "",
                                                                  uint32_t limit = 10);
    std::expected<ArtistAlbumsPage, AppError> get_artist_albums_page(
        std::string_view artist_id, std::string_view artist_name = "",
        std::string_view next_url = "", uint32_t limit = 10);
    std::expected<SearchResults, AppError> search(std::string_view query, uint32_t limit = 10);
    std::expected<void, AppError> save_track(std::string_view track_id);
    std::expected<void, AppError> remove_saved_track(std::string_view track_id);
    std::expected<std::vector<Album>, AppError> get_saved_albums(uint32_t limit = 50);
    std::expected<std::vector<Artist>, AppError> get_followed_artists(uint32_t limit = 50);
    std::expected<Playlist, AppError> create_playlist(std::string_view name);
    std::expected<void, AppError> add_track_to_playlist(std::string_view playlist_id,
                                                        std::string_view track_uri);
    std::expected<void, AppError> remove_track_from_playlist(std::string_view playlist_id,
                                                             std::string_view track_uri);

    void set_sleep_fn(std::function<void(std::chrono::milliseconds)> sleep_fn);
    void cancel();

private:
    std::expected<HttpResponse, AppError> send_with_retry(HttpRequest req);

    template <typename T, typename Fn>
    std::expected<std::vector<T>, AppError> paginate(std::string url, Fn&& extract_fn);

    std::shared_ptr<IHttpClient> http_;
    std::shared_ptr<OAuthClient> oauth_;
    std::function<void(std::chrono::milliseconds)> sleep_fn_;
    std::atomic<bool> cancelled_{false};
    std::atomic<bool> artist_albums_limit_10_{false};
    std::mutex cancel_mutex_;
    std::condition_variable cancel_cv_;
};

}  // namespace sppoti::core
