#pragma once

#include <chrono>
#include <expected>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "core/api/http_client.hpp"
#include "core/auth/oauth_client.hpp"
#include "core/types.hpp"

namespace sppoti::core {

class SpotifyApi {
public:
    explicit SpotifyApi(std::shared_ptr<IHttpClient> http, std::shared_ptr<OAuthClient> oauth);
    ~SpotifyApi() = default;

    std::expected<std::string, AppError> get_current_user_display_name();
    std::expected<std::vector<Track>, AppError> get_liked_tracks(uint32_t page_limit = 50);
    std::expected<std::vector<Playlist>, AppError> get_user_playlists(uint32_t page_limit = 50);
    std::expected<std::vector<Track>, AppError> get_playlist_tracks(std::string_view playlist_id,
                                                                    uint32_t page_limit = 50);
    std::expected<SearchResults, AppError> search(std::string_view query, uint32_t limit = 20);

    void set_sleep_fn(std::function<void(std::chrono::milliseconds)> sleep_fn);

private:
    std::expected<HttpResponse, AppError> send_with_retry(HttpRequest req);

    template <typename T, typename Fn>
    std::expected<std::vector<T>, AppError> paginate(std::string url, Fn&& extract_fn);

    std::shared_ptr<IHttpClient> http_;
    std::shared_ptr<OAuthClient> oauth_;
    std::function<void(std::chrono::milliseconds)> sleep_fn_;
};

}  // namespace sppoti::core
