#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <queue>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "core/api/http_client.hpp"
#include "core/api/lrclib_client.hpp"
#include "core/api/spotify_api.hpp"
#include "core/audio/audio_engine.hpp"
#include "core/audio/audio_output.hpp"
#include "core/audio/pcm_source.hpp"
#include "core/audio/playback_backend.hpp"
#include "core/auth/oauth_client.hpp"
#include "core/auth/secret_store.hpp"
#include "core/cache/image_cache.hpp"
#include "core/cache/library_db.hpp"
#include "core/playback/playback_controller.hpp"
#include "core/types.hpp"

namespace sppoti::core {

class LibrespotPcmSource;

struct AppServiceDeps {
    std::filesystem::path db_path{};
    std::filesystem::path cache_dir{};
    std::shared_ptr<IHttpClient> http_client{};
    std::shared_ptr<ISecretStore> secret_store{};
    std::unique_ptr<IAudioOutput> audio_output{};
    std::unique_ptr<IPcmSource> pcm_source{};
    std::unique_ptr<IPlaybackBackend> playback_backend{};
    std::function<void(const std::string&)> on_auth_url{};
};

class AppService {
public:
    using Observer = std::function<void(const StateSnapshot&)>;
    using SharedObserver = std::function<void(std::shared_ptr<const StateSnapshot>)>;

    explicit AppService(AppServiceDeps deps);
    ~AppService();
    void shutdown();

    AppService(const AppService&) = delete;
    AppService& operator=(const AppService&) = delete;
    AppService(AppService&&) = delete;
    AppService& operator=(AppService&&) = delete;

    uint64_t subscribe(Observer cb);
    uint64_t subscribe_shared(SharedObserver cb);
    void unsubscribe(uint64_t id);
    StateSnapshot snapshot() const;
    std::shared_ptr<const StateSnapshot> snapshot_shared() const;

    void startLogin();
    void logout();
    void refreshLibrary();
    void openLikedTracks();
    void openPlaylist(std::string playlist_id);
    void openAlbum(Album album, bool force_refresh = false);
    void openArtist(Artist artist, bool force_refresh = false);
    void loadAllArtistAlbums();
    void refreshActiveView();
    void removeRecentArtist(std::string artist_id);
    void removeRecentAlbum(std::string album_id);
    void search(std::string query);
    std::vector<Track> filterLocalTracks(std::string_view query, size_t limit = 100) const;

    void playTrack(std::string track_uri, std::vector<Track> context_tracks, size_t start_index);
    void playActiveView();
    void togglePlayPause();
    void seekMs(uint32_t pos_ms);
    void nextTrack();
    void previousTrack();
    void enqueueTrack(Track track);
    void enqueueTrackByUri(std::string_view track_uri);
    void playQueueIndex(size_t index);
    void removeQueueItem(size_t index);
    void moveQueueItem(size_t from, size_t to);
    void clearQueue();
    void toggleLikeTrack(std::string track_id);
    void createPlaylist(std::string name);
    void addTrackToPlaylist(std::string playlist_id, std::string track_uri);
    void removeTrackFromPlaylist(std::string playlist_id, std::string track_uri);
    void loadSavedAlbums();
    void loadFollowedArtists();
    void fetchLyricsForCurrentTrack();
    void setVolume(float linear_0_to_1);
    void setMuted(bool muted);
    void setShuffle(bool enabled);
    void cycleRepeat();
    void retryLastError();

    std::shared_ptr<ImageCache> image_cache() const { return image_cache_; }

private:
    void enqueue_task(std::function<void()> task);
    void worker_loop();
    void notify_observers();
    void update_playback_locked();
    void set_error(AppError err, std::function<void()> retry_fn);
    template <typename Action>
    void handle_playback_transition(Action&& act);
    std::expected<void, AppError> do_sync_library();
    void save_playback_session();
    void restore_playback_session();

    struct SearchCacheEntry {
        SearchResults results{};
        int64_t fetched_at{0};
    };

    std::filesystem::path db_path_, cache_dir_;
    std::shared_ptr<IHttpClient> http_client_;
    std::shared_ptr<ISecretStore> secret_store_;
    std::shared_ptr<OAuthClient> oauth_;
    std::unique_ptr<SpotifyApi> spotify_api_;
    std::unique_ptr<LrclibClient> lrclib_client_;
    std::unique_ptr<IPlaybackBackend> playback_backend_;
    PlaybackController playback_controller_;
    std::optional<LibraryDb> db_;
    std::shared_ptr<ImageCache> image_cache_;
    LibrespotPcmSource* librespot_source_{nullptr};
    std::function<void(const std::string&)> on_auth_url_{};
    std::atomic<bool> login_in_progress_{false};
    std::string pending_auth_url_{};
    std::string active_playlist_id_{};
    std::optional<Artist> active_artist_{};
    std::optional<Album> active_album_{};
    std::string active_artist_albums_next_url_{};
    bool active_artist_albums_loading_{false};
    std::string latest_search_query_{};
    std::vector<std::pair<std::string, SearchCacheEntry>> search_cache_{};
    bool session_track_needs_start_{false};
    bool session_saved_{false};

    mutable std::mutex mutex_;
    StateSnapshot snapshot_;
    float volume_{1.0f};
    bool muted_{false};
    uint64_t next_sub_id_{1};
    std::vector<std::pair<uint64_t, Observer>> observers_;
    std::vector<std::pair<uint64_t, SharedObserver>> shared_observers_;
    std::function<void()> last_retry_action_;

    std::mutex queue_mutex_;
    std::condition_variable queue_cv_;
    std::queue<std::function<void()>> task_queue_;
    std::atomic<bool> stop_worker_{false};
    std::vector<std::thread> worker_threads_;
};

}  // namespace sppoti::core
