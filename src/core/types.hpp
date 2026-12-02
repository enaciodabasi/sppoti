#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace sppoti::core {

enum class RepeatMode : uint8_t { Off, Context, Track };
enum class PlaybackStatus : uint8_t { Stopped, Buffering, Playing, Paused, Error };

struct Track {
    std::string id{}, uri{}, title{}, artist{}, album{}, art_url{};
    uint32_t duration_ms{0};
    std::string album_id{}, artist_id{};
    bool operator==(const Track&) const = default;
};

struct Artist {
    std::string id{}, uri{}, name{}, image_url{};
    bool operator==(const Artist&) const = default;
};

struct Album {
    std::string id{}, uri{}, name{}, artist{}, art_url{}, release_date{};
    uint32_t total_tracks{0};
    std::string album_type{};
    bool operator==(const Album&) const = default;
};

struct Playlist {
    std::string id{}, name{}, owner{}, art_url{}, snapshot_id{};
    uint32_t track_count{0};
    bool operator==(const Playlist&) const = default;
};

struct QueueState {
    std::vector<Track> items{};
    std::optional<size_t> current_index{};
    bool shuffle{false};
    RepeatMode repeat{RepeatMode::Off};
    bool operator==(const QueueState&) const = default;
};

struct PlaybackState {
    PlaybackStatus status{PlaybackStatus::Stopped};
    uint32_t position_ms{0};
    float volume{1.0f};
    bool muted{false};
    std::optional<Track> current_track{};
    bool operator==(const PlaybackState&) const = default;
};

struct AuthTokens {
    std::string access_token{}, refresh_token{}, scope{};
    int64_t expires_at_epoch{0};
    bool operator==(const AuthTokens&) const = default;
};

struct AppError {
    int32_t code{0};
    std::string message{};
    bool recoverable{true};
    bool operator==(const AppError&) const = default;
};

struct SearchResults {
    std::vector<Track> tracks{};
    std::vector<Album> albums{};
    std::vector<Artist> artists{};
    std::vector<Playlist> playlists{};
    bool operator==(const SearchResults&) const = default;
};

struct LyricLine {
    uint32_t time_ms{0};
    std::string text{};
    bool operator==(const LyricLine&) const = default;
};

struct Lyrics {
    std::string track_id{};
    std::string synced_lrc{};
    std::vector<LyricLine> synced{};
    std::string plain{};
    bool instrumental{false};
    bool not_found{false};
    bool operator==(const Lyrics&) const = default;
};

struct StateSnapshot {
    bool authenticated{false};
    bool syncing{false};
    bool loading_view{false};
    bool loading_lyrics{false};
    std::string user_display_name{};
    std::vector<Playlist> playlists{};
    std::vector<std::string> liked_track_ids{};
    std::vector<Track> recent_tracks{};
    std::vector<Artist> recent_artists{};
    std::vector<Album> recent_albums{};
    std::vector<Album> saved_albums{};
    std::vector<Artist> followed_artists{};
    std::vector<Track> active_tracks{};
    std::vector<Album> active_albums{};
    bool active_albums_has_more{false};
    std::string active_title{};
    std::string active_subtitle{};
    std::string active_art_url{};
    std::string active_kind{};
    PlaybackState playback{};
    QueueState queue{};
    SearchResults search_results{};
    std::optional<Lyrics> current_lyrics{};
    std::optional<AppError> error{};
    bool operator==(const StateSnapshot&) const = default;
};

}  // namespace sppoti::core
