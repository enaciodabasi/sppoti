#pragma once

#include <expected>
#include <filesystem>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/types.hpp"

struct sqlite3;

namespace sppoti::core {

struct CachedArtistData {
    std::vector<Track> top_tracks{};
    std::vector<Album> albums{};
    std::string albums_next_url{};
    bool albums_complete{false};
    int64_t top_tracks_fetched_at{0};
    int64_t albums_fetched_at{0};
};

struct CachedAlbumTracks {
    std::vector<Track> tracks{};
    int64_t fetched_at{0};
};

class LibraryDb {
public:
    static std::expected<LibraryDb, AppError> open(const std::filesystem::path& db_path);
    ~LibraryDb();
    LibraryDb(LibraryDb&& o) noexcept;
    LibraryDb& operator=(LibraryDb&& o) noexcept;
    LibraryDb(const LibraryDb&) = delete;
    LibraryDb& operator=(const LibraryDb&) = delete;

    std::expected<void, AppError> set_meta(std::string_view key, std::string_view value);
    std::expected<std::optional<std::string>, AppError> get_meta(std::string_view key) const;
    std::expected<void, AppError> upsert_tracks(std::span<const Track> tracks);
    std::expected<void, AppError> upsert_playlists(std::span<const Playlist> playlists);
    std::expected<void, AppError> sync_playlists(std::span<const Playlist> playlists);
    std::expected<void, AppError> clear_playlists();
    std::expected<void, AppError> replace_playlist_tracks(std::string_view pid,
                                                          std::span<const Track> tracks);
    std::expected<std::vector<Playlist>, AppError> load_playlists() const;
    std::expected<std::vector<Track>, AppError> load_liked_tracks() const;
    std::expected<std::vector<Track>, AppError> load_playlist_tracks(std::string_view pid) const;
    std::expected<std::vector<Track>, AppError> search_tracks_fts(std::string_view query,
                                                                  size_t limit = 100) const;
    std::expected<void, AppError> save_lyrics(const Lyrics& lyrics);
    std::expected<std::optional<Lyrics>, AppError> load_lyrics(std::string_view track_id) const;
    std::expected<void, AppError> record_recent_play(const Track& track);
    std::expected<std::vector<Track>, AppError> load_recent_tracks(size_t limit = 30) const;
    std::expected<void, AppError> replace_saved_albums(std::span<const Album> albums);
    std::expected<std::vector<Album>, AppError> load_saved_albums() const;
    std::expected<void, AppError> replace_followed_artists(std::span<const Artist> artists);
    std::expected<std::vector<Artist>, AppError> load_followed_artists() const;

    std::expected<void, AppError> save_artist_top_tracks(std::string_view artist_id,
                                                         std::span<const Track> tracks,
                                                         size_t max_cached_artists = 200);
    std::expected<void, AppError> save_artist_albums(std::string_view artist_id,
                                                     std::span<const Album> albums,
                                                     std::string_view next_url, bool complete,
                                                     size_t max_cached_artists = 200);
    std::expected<std::optional<CachedArtistData>, AppError> load_artist_cache(
        std::string_view artist_id) const;
    std::expected<void, AppError> invalidate_artist_cache(std::string_view artist_id);
    std::expected<void, AppError> touch_artist_cache(const Artist& artist,
                                                     size_t max_cached_artists = 200);
    std::expected<std::vector<Artist>, AppError> load_recent_cached_artists(
        size_t limit = 15) const;

    std::expected<void, AppError> save_album_tracks(std::string_view album_id,
                                                    std::span<const Track> tracks,
                                                    size_t max_cached_albums = 500);
    std::expected<std::optional<CachedAlbumTracks>, AppError> load_album_tracks(
        std::string_view album_id) const;
    std::expected<void, AppError> invalidate_album_cache(std::string_view album_id);
    std::expected<void, AppError> touch_album_cache(const Album& album,
                                                    size_t max_cached_albums = 500);
    std::expected<std::vector<Album>, AppError> load_recent_cached_albums(size_t limit = 15) const;

private:
    explicit LibraryDb(sqlite3* db) noexcept : db_(db) {}
    sqlite3* db_{nullptr};
    mutable std::mutex mutex_{};
};

}  // namespace sppoti::core
