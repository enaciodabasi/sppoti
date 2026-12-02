#include "core/app_service.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <iostream>
#include <nlohmann/json.hpp>
#include <span>
#include <utility>

#ifdef SPPOTI_ENABLE_LIBRESPOT
#include "core/audio/librespot_source.hpp"
#endif
#include "core/audio/soloist_backend.hpp"

namespace sppoti::core {

AppService::AppService(AppServiceDeps deps)
    : db_path_(std::move(deps.db_path)),
      cache_dir_(std::move(deps.cache_dir)),
      on_auth_url_(std::move(deps.on_auth_url)) {
    if (!db_path_.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(db_path_.parent_path(), ec);
        auto db_res = LibraryDb::open(db_path_);
        if (db_res) db_ = std::move(*db_res);
    }
    if (!cache_dir_.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(cache_dir_, ec);
    }

    http_client_ =
        deps.http_client ? std::move(deps.http_client) : std::make_shared<CurlHttpClient>();
    secret_store_ =
        deps.secret_store ? std::move(deps.secret_store) : std::make_shared<LibsecretStore>();
    oauth_ = std::make_shared<OAuthClient>(http_client_, secret_store_);
    spotify_api_ = std::make_unique<SpotifyApi>(http_client_, oauth_);
    lrclib_client_ = std::make_unique<LrclibClient>(http_client_);

    auto fetch_img = [http = http_client_](
                         std::string_view url) -> std::expected<std::vector<uint8_t>, AppError> {
        if (!http) return std::unexpected(AppError{-1, "No HTTP client", false});
        auto res = http->send(HttpRequest{"GET", std::string(url)});
        if (!res) return std::unexpected(res.error());
        if (res->status_code != 200)
            return std::unexpected(AppError{res->status_code, "HTTP", false});
        return std::vector<uint8_t>(res->body.begin(), res->body.end());
    };
    image_cache_ = std::make_shared<ImageCache>(
        cache_dir_.empty() ? "/tmp/sppoti_cache" : (cache_dir_ / "art"), std::move(fetch_img));

    if (deps.playback_backend) {
        playback_backend_ = std::move(deps.playback_backend);
    } else if (deps.pcm_source) {
#ifdef SPPOTI_ENABLE_LIBRESPOT
        librespot_source_ = dynamic_cast<LibrespotPcmSource*>(deps.pcm_source.get());
#endif
        auto audio_output =
            deps.audio_output ? std::move(deps.audio_output) : make_pipewire_output();
        playback_backend_ =
            std::make_unique<AudioEngine>(std::move(deps.pcm_source), std::move(audio_output));
    } else {
#ifdef SPPOTI_ENABLE_LIBRESPOT
        const std::string sp_cache =
            cache_dir_.empty() ? "/tmp/sppoti_cache/sp_audio" : (cache_dir_ / "sp_audio").string();
        auto pcm_source = std::make_unique<LibrespotPcmSource>(sp_cache.c_str());
        librespot_source_ = pcm_source.get();
        auto audio_output =
            deps.audio_output ? std::move(deps.audio_output) : make_pipewire_output();
        playback_backend_ =
            std::make_unique<AudioEngine>(std::move(pcm_source), std::move(audio_output));
#else
        playback_backend_ = std::make_unique<SoloistPlaybackBackend>();
#endif
    }

    playback_backend_->set_on_track_ended(
        [this]() { handle_playback_transition([&] { playback_controller_.on_track_ended(); }); });
    playback_backend_->set_on_error([this](const AppError& err) {
        {
            std::lock_guard lock(mutex_);
            snapshot_.playback.status = PlaybackStatus::Error;
        }
        set_error(err, [this]() {
            std::string uri;
            uint32_t pos = 0;
            {
                std::lock_guard lock(mutex_);
                if (snapshot_.playback.current_track) {
                    uri = snapshot_.playback.current_track->uri;
                    pos = snapshot_.playback.position_ms;
                }
            }
            if (playback_backend_ && !uri.empty()) playback_backend_->play(uri, pos);
        });
    });

    auto tok_res = secret_store_->load_tokens();
    if (tok_res.has_value()) {
        snapshot_.authenticated = true;
#ifdef SPPOTI_ENABLE_LIBRESPOT
        if (librespot_source_) librespot_source_->connect_streaming();
#endif
    }

    if (db_) {
        auto pls = db_->load_playlists();
        if (pls) snapshot_.playlists = std::move(*pls);
        auto liked = db_->load_liked_tracks();
        if (liked) {
            snapshot_.liked_track_ids.clear();
            snapshot_.liked_track_ids.reserve(liked->size());
            for (const auto& t : *liked) snapshot_.liked_track_ids.push_back(t.id);
            snapshot_.active_tracks = std::move(*liked);
        }
        if (auto rec = db_->load_recent_tracks(30); rec) {
            snapshot_.recent_tracks = std::move(*rec);
        }
        if (auto alb = db_->load_saved_albums(); alb) {
            snapshot_.saved_albums = std::move(*alb);
        }
        if (auto art = db_->load_followed_artists(); art) {
            snapshot_.followed_artists = std::move(*art);
        }
        if (auto rart = db_->load_recent_cached_artists(15); rart) {
            snapshot_.recent_artists = std::move(*rart);
        }
        if (auto ralb = db_->load_recent_cached_albums(15); ralb) {
            snapshot_.recent_albums = std::move(*ralb);
        }
        restore_playback_session();
    }
    snapshot_.active_title = "Liked Songs";
    snapshot_.active_kind = "liked";

    stop_worker_.store(false);
    for (size_t i = 0; i < 2; ++i) {
        worker_threads_.emplace_back(&AppService::worker_loop, this);
    }

    if (snapshot_.authenticated) {
        bool recently_synced = false;
        if (db_ && !snapshot_.playlists.empty()) {
            if (auto ts = db_->get_meta("last_library_sync"); ts && *ts && !(*ts)->empty()) {
                try {
                    const int64_t last = std::stoll(**ts);
                    const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(
                                            std::chrono::system_clock::now().time_since_epoch())
                                            .count();
                    recently_synced = (now >= last && (now - last) < 600);
                } catch (...) {
                }
            }
        }
        if (!recently_synced) {
            enqueue_task([this]() {
                auto res = do_sync_library();
                if (!res) set_error(res.error(), [this]() { refreshLibrary(); });
            });
        }
    }
}

AppService::~AppService() { shutdown(); }

void AppService::shutdown() {
    save_playback_session();
    if (http_client_) http_client_->cancel();
    if (spotify_api_) spotify_api_->cancel();
    if (oauth_) oauth_->cancel();
    if (image_cache_) image_cache_->cancel();
    if (playback_backend_) {
        playback_backend_->set_on_track_ended(nullptr);
        playback_backend_->set_on_error(nullptr);
        playback_backend_->stop();
    }
    {
        std::lock_guard lock(queue_mutex_);
        stop_worker_.store(true);
        std::queue<std::function<void()>> empty;
        task_queue_.swap(empty);
    }
    queue_cv_.notify_all();
    for (auto& t : worker_threads_) {
        if (t.joinable()) t.join();
    }
}

uint64_t AppService::subscribe(Observer cb) {
    std::lock_guard lock(mutex_);
    const uint64_t id = next_sub_id_++;
    observers_.emplace_back(id, std::move(cb));
    return id;
}

uint64_t AppService::subscribe_shared(SharedObserver cb) {
    std::lock_guard lock(mutex_);
    const uint64_t id = next_sub_id_++;
    shared_observers_.emplace_back(id, std::move(cb));
    return id;
}

void AppService::unsubscribe(uint64_t id) {
    std::lock_guard lock(mutex_);
    std::erase_if(observers_, [id](const auto& e) { return e.first == id; });
    std::erase_if(shared_observers_, [id](const auto& e) { return e.first == id; });
}

StateSnapshot AppService::snapshot() const {
    std::lock_guard lock(mutex_);
    return snapshot_;
}

std::shared_ptr<const StateSnapshot> AppService::snapshot_shared() const {
    std::lock_guard lock(mutex_);
    return std::make_shared<const StateSnapshot>(snapshot_);
}

void AppService::notify_observers() {
    std::shared_ptr<const StateSnapshot> snap;
    std::vector<Observer> callbacks;
    std::vector<SharedObserver> shared_callbacks;
    {
        std::lock_guard lock(mutex_);
        snap = std::make_shared<const StateSnapshot>(snapshot_);
        callbacks.reserve(observers_.size());
        for (const auto& [_, cb] : observers_) {
            if (cb) callbacks.push_back(cb);
        }
        shared_callbacks.reserve(shared_observers_.size());
        for (const auto& [_, cb] : shared_observers_) {
            if (cb) shared_callbacks.push_back(cb);
        }
    }
    for (const auto& cb : shared_callbacks) cb(snap);
    for (const auto& cb : callbacks) cb(*snap);
}

void AppService::update_playback_locked() {
    snapshot_.playback = playback_controller_.playback_state();
    snapshot_.playback.volume = volume_;
    snapshot_.playback.muted = muted_;
    snapshot_.queue = playback_controller_.queue_state();
}

void AppService::set_error(AppError err, std::function<void()> retry_fn) {
    std::cerr << "[app_service] Error (" << err.code << "): " << err.message << "\n";
    {
        std::lock_guard lock(mutex_);
        snapshot_.error = std::move(err);
        last_retry_action_ = std::move(retry_fn);
    }
    notify_observers();
}

template <typename Action>
void AppService::handle_playback_transition(Action&& act) {
    std::string to_play;
    std::optional<Track> started_track;
    PlaybackStatus status = PlaybackStatus::Stopped;
    {
        std::lock_guard lock(mutex_);
        session_track_needs_start_ = false;
        act();
        update_playback_locked();
        status = snapshot_.playback.status;
        if (status == PlaybackStatus::Playing && snapshot_.playback.current_track) {
            to_play = snapshot_.playback.current_track->uri;
            started_track = snapshot_.playback.current_track;
        }
    }
    if (started_track && !started_track->id.empty() && db_) {
        db_->record_recent_play(*started_track);
        if (auto rec = db_->load_recent_tracks(30); rec) {
            std::lock_guard lock(mutex_);
            snapshot_.recent_tracks = std::move(*rec);
        }
    }
    if (playback_backend_) {
        if (status == PlaybackStatus::Stopped) {
            playback_backend_->stop();
        } else if (!to_play.empty()) {
            if (!playback_backend_->play(to_play, 0)) {
                set_error(AppError{-1, "Failed to start audio playback", true}, [this, to_play]() {
                    if (playback_backend_) playback_backend_->play(to_play, 0);
                });
            }
        }
    }
    notify_observers();
}

void AppService::worker_loop() {
    while (true) {
        std::function<void()> task;
        {
            std::unique_lock lock(queue_mutex_);
            queue_cv_.wait(lock, [this]() { return stop_worker_.load() || !task_queue_.empty(); });
            if (stop_worker_.load()) return;
            task = std::move(task_queue_.front());
            task_queue_.pop();
        }
        if (task) task();
    }
}

void AppService::enqueue_task(std::function<void()> task) {
    {
        std::lock_guard lock(queue_mutex_);
        if (stop_worker_.load()) return;
        task_queue_.push(std::move(task));
    }
    queue_cv_.notify_one();
}

void AppService::playTrack(std::string track_uri, std::vector<Track> context_tracks,
                           size_t start_index) {
    if (context_tracks.empty() && !track_uri.empty()) {
        std::lock_guard lock(mutex_);
        auto find_in = [&](const std::vector<Track>& list) -> bool {
            for (size_t i = 0; i < list.size(); ++i) {
                if (list[i].uri == track_uri) {
                    context_tracks = list;
                    start_index = i;
                    return true;
                }
            }
            return false;
        };
        if (!find_in(snapshot_.active_tracks) && !find_in(snapshot_.search_results.tracks) &&
            !find_in(snapshot_.recent_tracks)) {
            context_tracks.push_back(Track{.id = track_uri, .uri = track_uri, .title = track_uri});
            start_index = 0;
        }
    }
    handle_playback_transition(
        [&] { playback_controller_.play(std::move(context_tracks), start_index); });
}

void AppService::playActiveView() {
    std::vector<Track> tracks;
    {
        std::lock_guard lock(mutex_);
        tracks = snapshot_.active_tracks;
    }
    if (tracks.empty()) return;
    handle_playback_transition([&] { playback_controller_.play(std::move(tracks), 0); });
}

void AppService::togglePlayPause() {
    PlaybackStatus status = PlaybackStatus::Stopped;
    std::string start_uri;
    uint32_t start_pos_ms = 0;
    {
        std::lock_guard lock(mutex_);
        playback_controller_.toggle_play_pause();
        update_playback_locked();
        status = snapshot_.playback.status;
        if (status == PlaybackStatus::Playing && session_track_needs_start_ &&
            snapshot_.playback.current_track) {
            start_uri = snapshot_.playback.current_track->uri;
            start_pos_ms = snapshot_.playback.position_ms;
            session_track_needs_start_ = false;
        }
    }
    if (playback_backend_) {
        if (!start_uri.empty()) {
            playback_backend_->play(start_uri);
            if (start_pos_ms > 0) playback_backend_->seek_ms(start_pos_ms);
        } else if (status == PlaybackStatus::Playing) {
            playback_backend_->resume();
        } else if (status == PlaybackStatus::Paused) {
            playback_backend_->pause();
        }
    }
    notify_observers();
}

void AppService::seekMs(uint32_t pos_ms) {
    {
        std::lock_guard lock(mutex_);
        playback_controller_.seek_ms(pos_ms);
        update_playback_locked();
    }
    if (playback_backend_) playback_backend_->seek_ms(pos_ms);
    notify_observers();
}

void AppService::nextTrack() {
    handle_playback_transition([&] { playback_controller_.next(); });
}

void AppService::previousTrack() {
    handle_playback_transition([&] { playback_controller_.previous(); });
}

void AppService::enqueueTrack(Track track) {
    {
        std::lock_guard lock(mutex_);
        playback_controller_.enqueue(std::move(track));
        update_playback_locked();
    }
    notify_observers();
}

void AppService::enqueueTrackByUri(std::string_view track_uri) {
    if (track_uri.empty()) return;
    std::optional<Track> found;
    {
        std::lock_guard lock(mutex_);
        for (const auto& t : snapshot_.active_tracks) {
            if (t.uri == track_uri) {
                found = t;
                break;
            }
        }
        if (!found) {
            for (const auto& t : snapshot_.search_results.tracks) {
                if (t.uri == track_uri) {
                    found = t;
                    break;
                }
            }
        }
    }
    if (found) {
        enqueueTrack(std::move(*found));
    } else {
        enqueueTrack(Track{.id = std::string(track_uri),
                           .uri = std::string(track_uri),
                           .title = std::string(track_uri)});
    }
}

void AppService::setVolume(float linear_0_to_1) {
    {
        std::lock_guard lock(mutex_);
        volume_ = std::clamp(linear_0_to_1, 0.0f, 1.0f);
        snapshot_.playback.volume = volume_;
    }
    if (playback_backend_) playback_backend_->set_volume(linear_0_to_1);
    notify_observers();
}

void AppService::setMuted(bool muted) {
    {
        std::lock_guard lock(mutex_);
        muted_ = muted;
        snapshot_.playback.muted = muted_;
    }
    if (playback_backend_) playback_backend_->set_muted(muted);
    notify_observers();
}

void AppService::setShuffle(bool enabled) {
    {
        std::lock_guard lock(mutex_);
        playback_controller_.set_shuffle(enabled);
        update_playback_locked();
    }
    notify_observers();
}

void AppService::cycleRepeat() {
    {
        std::lock_guard lock(mutex_);
        const auto cur = snapshot_.queue.repeat;
        const auto next = (cur == RepeatMode::Off)       ? RepeatMode::Context
                          : (cur == RepeatMode::Context) ? RepeatMode::Track
                                                         : RepeatMode::Off;
        playback_controller_.set_repeat(next);
        update_playback_locked();
    }
    notify_observers();
}

void AppService::retryLastError() {
    std::function<void()> act;
    {
        std::lock_guard lock(mutex_);
        snapshot_.error.reset();
        act = std::move(last_retry_action_);
        last_retry_action_ = nullptr;
    }
    notify_observers();
    if (act) act();
}

std::vector<Track> AppService::filterLocalTracks(std::string_view query, size_t limit) const {
    if (!db_) return {};
    auto res = db_->search_tracks_fts(query, limit);
    return res ? std::move(*res) : std::vector<Track>{};
}

void AppService::playQueueIndex(size_t index) {
    handle_playback_transition([&] { playback_controller_.jump_to_index(index); });
}

void AppService::removeQueueItem(size_t index) {
    handle_playback_transition([&] { playback_controller_.remove_queue_item(index); });
}

void AppService::moveQueueItem(size_t from, size_t to) {
    {
        std::lock_guard lock(mutex_);
        playback_controller_.move_queue_item(from, to);
        update_playback_locked();
    }
    notify_observers();
}

void AppService::clearQueue() {
    handle_playback_transition([&] { playback_controller_.clear_queue(); });
}

void AppService::createPlaylist(std::string name) {
    if (name.empty()) return;
    enqueue_task([this, name = std::move(name)]() {
        auto res = spotify_api_->create_playlist(name);
        if (!res) {
            set_error(res.error(), [this, name]() { createPlaylist(name); });
            return;
        }
        {
            std::lock_guard lock(mutex_);
            snapshot_.playlists.insert(snapshot_.playlists.begin(), *res);
            if (db_) db_->sync_playlists(snapshot_.playlists);
        }
        notify_observers();
    });
}

void AppService::addTrackToPlaylist(std::string playlist_id, std::string track_uri) {
    if (playlist_id.empty() || track_uri.empty()) return;
    enqueue_task([this, playlist_id = std::move(playlist_id), track_uri = std::move(track_uri)]() {
        auto res = spotify_api_->add_track_to_playlist(playlist_id, track_uri);
        if (!res) {
            set_error(res.error(), [this, playlist_id, track_uri]() {
                addTrackToPlaylist(playlist_id, track_uri);
            });
            return;
        }
        if (db_) db_->set_meta("pl_snap:" + playlist_id, "");
    });
}

void AppService::removeTrackFromPlaylist(std::string playlist_id, std::string track_uri) {
    if (playlist_id.empty() || track_uri.empty()) return;
    {
        std::lock_guard lock(mutex_);
        if (active_playlist_id_ == playlist_id) {
            std::erase_if(snapshot_.active_tracks,
                          [&](const Track& t) { return t.uri == track_uri; });
        }
    }
    notify_observers();

    enqueue_task([this, playlist_id = std::move(playlist_id), track_uri = std::move(track_uri)]() {
        auto res = spotify_api_->remove_track_from_playlist(playlist_id, track_uri);
        if (!res) {
            set_error(res.error(), [this, playlist_id, track_uri]() {
                removeTrackFromPlaylist(playlist_id, track_uri);
            });
            return;
        }
        if (db_) db_->set_meta("pl_snap:" + playlist_id, "");
    });
}

void AppService::loadSavedAlbums() {
    enqueue_task([this]() {
        auto res = spotify_api_->get_saved_albums(50);
        if (!res) {
            set_error(res.error(), [this]() { loadSavedAlbums(); });
            return;
        }
        if (db_) db_->replace_saved_albums(*res);
        {
            std::lock_guard lock(mutex_);
            snapshot_.saved_albums = std::move(*res);
        }
        notify_observers();
    });
}

void AppService::loadFollowedArtists() {
    enqueue_task([this]() {
        auto res = spotify_api_->get_followed_artists(50);
        if (!res) {
            set_error(res.error(), [this]() { loadFollowedArtists(); });
            return;
        }
        if (db_) db_->replace_followed_artists(*res);
        {
            std::lock_guard lock(mutex_);
            snapshot_.followed_artists = std::move(*res);
        }
        notify_observers();
    });
}

void AppService::toggleLikeTrack(std::string track_id) {
    if (track_id.empty()) return;

    bool will_like = true;
    {
        std::lock_guard lock(mutex_);
        auto it =
            std::find(snapshot_.liked_track_ids.begin(), snapshot_.liked_track_ids.end(), track_id);
        if (it != snapshot_.liked_track_ids.end()) {
            snapshot_.liked_track_ids.erase(it);
            will_like = false;
        } else {
            snapshot_.liked_track_ids.push_back(track_id);
            will_like = true;
        }
    }
    notify_observers();

    enqueue_task([this, track_id = std::move(track_id), will_like]() {
        auto res = will_like ? spotify_api_->save_track(track_id)
                             : spotify_api_->remove_saved_track(track_id);
        if (!res) {
            {
                std::lock_guard lock(mutex_);
                auto it = std::find(snapshot_.liked_track_ids.begin(),
                                    snapshot_.liked_track_ids.end(), track_id);
                if (will_like && it != snapshot_.liked_track_ids.end()) {
                    snapshot_.liked_track_ids.erase(it);
                } else if (!will_like && it == snapshot_.liked_track_ids.end()) {
                    snapshot_.liked_track_ids.push_back(track_id);
                }
            }
            set_error(res.error(), [this, track_id]() { toggleLikeTrack(track_id); });
        }
    });
}

void AppService::fetchLyricsForCurrentTrack() {
    Track track;
    {
        std::lock_guard lock(mutex_);
        if (!snapshot_.playback.current_track) {
            if (snapshot_.current_lyrics || snapshot_.loading_lyrics) {
                snapshot_.current_lyrics.reset();
                snapshot_.loading_lyrics = false;
                // notify below
            } else {
                return;
            }
        } else {
            track = *snapshot_.playback.current_track;
            if (snapshot_.current_lyrics && snapshot_.current_lyrics->track_id == track.id &&
                !snapshot_.loading_lyrics) {
                return;
            }
        }
    }

    if (track.id.empty() && track.title.empty()) {
        notify_observers();
        return;
    }

    if (db_ && !track.id.empty()) {
        auto cached = db_->load_lyrics(track.id);
        if (cached && cached->has_value()) {
            {
                std::lock_guard lock(mutex_);
                if (snapshot_.playback.current_track &&
                    snapshot_.playback.current_track->id == track.id) {
                    snapshot_.current_lyrics = std::move(**cached);
                    snapshot_.loading_lyrics = false;
                }
            }
            notify_observers();
            return;
        }
    }

    {
        std::lock_guard lock(mutex_);
        snapshot_.loading_lyrics = true;
        snapshot_.current_lyrics.reset();
    }
    notify_observers();

    enqueue_task([this, track = std::move(track)]() {
        auto res = lrclib_client_->fetch_lyrics(track);
        Lyrics out;
        if (res) {
            out = std::move(*res);
            if (db_ && !out.track_id.empty()) {
                db_->save_lyrics(out);
            }
        } else {
            out.track_id = track.id;
            out.not_found = true;
        }
        {
            std::lock_guard lock(mutex_);
            if (snapshot_.playback.current_track &&
                snapshot_.playback.current_track->id == track.id) {
                snapshot_.current_lyrics = std::move(out);
                snapshot_.loading_lyrics = false;
            }
        }
        notify_observers();
    });
}

void AppService::openLikedTracks() {
    {
        std::lock_guard lock(mutex_);
        active_playlist_id_.clear();
        active_artist_.reset();
        active_album_.reset();
        active_artist_albums_next_url_.clear();
        active_artist_albums_loading_ = false;
        snapshot_.active_title = "Liked Songs";
        snapshot_.active_subtitle.clear();
        snapshot_.active_art_url.clear();
        snapshot_.active_kind = "liked";
        snapshot_.active_albums.clear();
        snapshot_.active_albums_has_more = false;
        snapshot_.loading_view = false;
        snapshot_.error.reset();
        if (db_) {
            auto liked = db_->load_liked_tracks();
            if (liked) {
                snapshot_.liked_track_ids.clear();
                snapshot_.liked_track_ids.reserve(liked->size());
                for (const auto& t : *liked) snapshot_.liked_track_ids.push_back(t.id);
                snapshot_.active_tracks = std::move(*liked);
            }
        }
    }
    notify_observers();
}

void AppService::openPlaylist(std::string playlist_id) {
    std::string known_snapshot_id;
    {
        std::lock_guard lock(mutex_);
        active_playlist_id_ = playlist_id;
        active_artist_.reset();
        active_album_.reset();
        active_artist_albums_next_url_.clear();
        active_artist_albums_loading_ = false;
        snapshot_.active_kind = "playlist";
        snapshot_.active_title = playlist_id;
        snapshot_.active_subtitle.clear();
        snapshot_.active_art_url.clear();
        snapshot_.active_albums.clear();
        snapshot_.active_albums_has_more = false;
        for (const auto& p : snapshot_.playlists) {
            if (p.id == playlist_id) {
                known_snapshot_id = p.snapshot_id;
                snapshot_.active_title = p.name;
                snapshot_.active_subtitle = p.owner;
                snapshot_.active_art_url = p.art_url;
                break;
            }
        }
    }

    bool cache_fresh = false;
    if (db_) {
        auto cached = db_->load_playlist_tracks(playlist_id);
        if (cached && !cached->empty()) {
            {
                std::lock_guard lock(mutex_);
                snapshot_.active_tracks = *cached;
                snapshot_.error.reset();
            }
            notify_observers();
            if (!known_snapshot_id.empty()) {
                auto cached_snap = db_->get_meta("pl_snap:" + playlist_id);
                if (cached_snap && *cached_snap && **cached_snap == known_snapshot_id) {
                    cache_fresh = true;
                }
            }
        }
    }
    if (cache_fresh) return;

    {
        std::lock_guard lock(mutex_);
        if (active_playlist_id_ == playlist_id) snapshot_.loading_view = true;
    }
    notify_observers();

    enqueue_task([this, pid = std::move(playlist_id)]() {
        if (!spotify_api_) return;
        auto res = spotify_api_->get_playlist_tracks(pid);
        if (!res) {
            {
                std::lock_guard lock(mutex_);
                if (active_playlist_id_ == pid) snapshot_.loading_view = false;
            }
            return set_error(res.error(), [this, pid]() { openPlaylist(pid); });
        }

        if (db_) {
            Playlist pl{.id = pid, .name = pid, .track_count = static_cast<uint32_t>(res->size())};
            {
                std::lock_guard lock(mutex_);
                for (const auto& p : snapshot_.playlists) {
                    if (p.id == pid) {
                        pl = p;
                        break;
                    }
                }
            }
            db_->upsert_playlists(std::span(&pl, 1));
            db_->replace_playlist_tracks(pid, *res);
            if (!pl.snapshot_id.empty()) {
                db_->set_meta("pl_snap:" + pid, pl.snapshot_id);
            }
        }

        bool still_active = false;
        {
            std::lock_guard lock(mutex_);
            if (active_playlist_id_ == pid) {
                snapshot_.active_tracks = std::move(*res);
                snapshot_.loading_view = false;
                snapshot_.error.reset();
                still_active = true;
            }
        }
        if (still_active) notify_observers();
    });
}

void AppService::openAlbum(Album album, bool force_refresh) {
    if (album.id.empty()) return;
    constexpr int64_t kAlbumCacheTtlSec = 30 * 24 * 60 * 60;
    const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(
                            std::chrono::system_clock::now().time_since_epoch())
                            .count();

    if (force_refresh && db_) {
        (void)db_->invalidate_album_cache(album.id);
    }

    std::optional<CachedAlbumTracks> cached_opt;
    std::vector<Album> recent_albums;
    bool has_recent_albums = false;
    if (db_) {
        if (!force_refresh) {
            if (auto c = db_->load_album_tracks(album.id); c && *c) {
                cached_opt = std::move(*c);
            }
        }
        (void)db_->touch_album_cache(album);
        if (auto ra = db_->load_recent_cached_albums(15); ra) {
            recent_albums = std::move(*ra);
            has_recent_albums = true;
        }
    }
    const bool cache_fresh = cached_opt && cached_opt->fetched_at > 0 &&
                             (now - cached_opt->fetched_at) < kAlbumCacheTtlSec;

    const std::string key = "album:" + album.id;
    {
        std::lock_guard lock(mutex_);
        active_playlist_id_ = key;
        active_artist_.reset();
        active_album_ = album;
        active_artist_albums_next_url_.clear();
        active_artist_albums_loading_ = false;
        snapshot_.active_kind = "album";
        snapshot_.active_title = album.name;
        snapshot_.active_subtitle =
            album.release_date.empty() ? album.artist : (album.artist + " • " + album.release_date);
        snapshot_.active_art_url = album.art_url;
        snapshot_.active_tracks =
            cache_fresh ? std::move(cached_opt->tracks) : std::vector<Track>{};
        snapshot_.active_albums.clear();
        snapshot_.active_albums_has_more = false;
        if (has_recent_albums) snapshot_.recent_albums = std::move(recent_albums);
        snapshot_.loading_view = !cache_fresh;
        snapshot_.error.reset();
    }
    notify_observers();
    if (cache_fresh) return;

    enqueue_task([this, key, alb = std::move(album)]() {
        if (!spotify_api_) return;
        auto res = spotify_api_->get_album_tracks(alb.id, alb.name, alb.art_url);
        if (!res) {
            {
                std::lock_guard lock(mutex_);
                if (active_playlist_id_ == key) snapshot_.loading_view = false;
            }
            return set_error(res.error(), [this, alb]() { openAlbum(alb, true); });
        }

        if (db_) {
            (void)db_->save_album_tracks(alb.id, *res);
        }

        bool still_active = false;
        {
            std::lock_guard lock(mutex_);
            if (active_playlist_id_ == key) {
                snapshot_.active_tracks = std::move(*res);
                snapshot_.loading_view = false;
                snapshot_.error.reset();
                still_active = true;
            }
        }
        if (still_active) notify_observers();
    });
}

void AppService::openArtist(Artist artist, bool force_refresh) {
    if (artist.id.empty()) return;
    constexpr int64_t kArtistCacheTtlSec = 7 * 24 * 60 * 60;
    const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(
                            std::chrono::system_clock::now().time_since_epoch())
                            .count();

    if (force_refresh && db_) {
        (void)db_->invalidate_artist_cache(artist.id);
    }

    std::optional<CachedArtistData> cached_opt;
    std::vector<Artist> recent_artists;
    bool has_recent_artists = false;
    if (db_) {
        if (!force_refresh) {
            if (auto c = db_->load_artist_cache(artist.id); c && *c) {
                cached_opt = std::move(*c);
            }
        }
        (void)db_->touch_artist_cache(artist);
        if (auto ra = db_->load_recent_cached_artists(15); ra) {
            recent_artists = std::move(*ra);
            has_recent_artists = true;
        }
    }
    const bool tracks_fresh = cached_opt && cached_opt->top_tracks_fetched_at > 0 &&
                              (now - cached_opt->top_tracks_fetched_at) < kArtistCacheTtlSec;
    const bool albums_fresh = cached_opt && cached_opt->albums_fetched_at > 0 &&
                              (now - cached_opt->albums_fetched_at) < kArtistCacheTtlSec;
    const bool all_fresh = tracks_fresh && albums_fresh;

    const std::string key = "artist:" + artist.id;
    {
        std::lock_guard lock(mutex_);
        active_playlist_id_ = key;
        active_artist_ = artist;
        active_album_.reset();
        active_artist_albums_loading_ = false;
        snapshot_.active_kind = "artist";
        snapshot_.active_title = artist.name;
        snapshot_.active_subtitle = "Popular Tracks & Albums";
        snapshot_.active_art_url = artist.image_url;
        snapshot_.active_tracks =
            tracks_fresh ? std::move(cached_opt->top_tracks) : std::vector<Track>{};
        if (albums_fresh) {
            snapshot_.active_albums = std::move(cached_opt->albums);
            active_artist_albums_next_url_ = cached_opt->albums_next_url;
            snapshot_.active_albums_has_more =
                !cached_opt->albums_complete && !cached_opt->albums_next_url.empty();
        } else {
            snapshot_.active_albums.clear();
            active_artist_albums_next_url_.clear();
            snapshot_.active_albums_has_more = false;
        }
        if (has_recent_artists) snapshot_.recent_artists = std::move(recent_artists);
        snapshot_.loading_view = !all_fresh;
        snapshot_.error.reset();
    }
    notify_observers();
    if (all_fresh) return;

    enqueue_task([this, key, art = std::move(artist), tracks_fresh, albums_fresh]() {
        if (!spotify_api_) return;
        std::expected<std::vector<Track>, AppError> tracks_res = std::vector<Track>{};
        if (!tracks_fresh) {
            tracks_res = spotify_api_->get_artist_top_tracks(art.id, art.name);
            if (tracks_res) {
                if (db_) (void)db_->save_artist_top_tracks(art.id, *tracks_res);
                bool publish_tracks = false;
                {
                    std::lock_guard lock(mutex_);
                    if (active_playlist_id_ == key) {
                        snapshot_.active_tracks = std::move(*tracks_res);
                        snapshot_.error.reset();
                        publish_tracks = true;
                    }
                }
                if (publish_tracks) notify_observers();
            }
        }

        std::expected<ArtistAlbumsPage, AppError> albums_res = ArtistAlbumsPage{};
        if (!albums_fresh) {
            albums_res = spotify_api_->get_artist_albums_page(art.id, art.name, "", 10);
            if (albums_res && db_) {
                (void)db_->save_artist_albums(art.id, albums_res->albums, albums_res->next_url,
                                              albums_res->next_url.empty());
            }
        }

        if (!tracks_fresh && !albums_fresh && !tracks_res && !albums_res) {
            {
                std::lock_guard lock(mutex_);
                if (active_playlist_id_ == key) snapshot_.loading_view = false;
            }
            return set_error(tracks_res.error(), [this, art]() { openArtist(art, true); });
        }

        bool still_active = false;
        {
            std::lock_guard lock(mutex_);
            if (active_playlist_id_ == key) {
                if (!albums_fresh && albums_res) {
                    snapshot_.active_albums = std::move(albums_res->albums);
                    active_artist_albums_next_url_ = albums_res->next_url;
                    snapshot_.active_albums_has_more = !albums_res->next_url.empty();
                }
                snapshot_.loading_view = false;
                snapshot_.error.reset();
                still_active = true;
            }
        }
        if (still_active) notify_observers();
    });
}

void AppService::loadAllArtistAlbums() {
    std::string key;
    Artist art;
    std::string next_url;
    std::vector<Album> albums;
    {
        std::lock_guard lock(mutex_);
        if (snapshot_.active_kind != "artist" || !active_artist_ ||
            active_artist_albums_next_url_.empty() || active_artist_albums_loading_) {
            return;
        }
        active_artist_albums_loading_ = true;
        snapshot_.loading_view = true;
        key = active_playlist_id_;
        art = *active_artist_;
        next_url = active_artist_albums_next_url_;
        albums = snapshot_.active_albums;
    }
    notify_observers();

    enqueue_task([this, key, art = std::move(art), next_url = std::move(next_url),
                  albums = std::move(albums)]() mutable {
        if (!spotify_api_) return;
        constexpr size_t kMaxExtraPages = 20;
        size_t fetched_pages = 0;

        while (!next_url.empty() && fetched_pages < kMaxExtraPages) {
            {
                std::lock_guard lock(mutex_);
                if (active_playlist_id_ != key) {
                    active_artist_albums_loading_ = false;
                    return;
                }
            }
            auto page = spotify_api_->get_artist_albums_page(art.id, art.name, next_url, 10);
            if (!page) break;
            ++fetched_pages;
            for (auto& a : page->albums) {
                const bool dup = std::any_of(albums.begin(), albums.end(),
                                             [&](const Album& x) { return x.id == a.id; });
                if (!dup) albums.push_back(std::move(a));
            }
            next_url = std::move(page->next_url);
        }

        if (db_) {
            (void)db_->save_artist_albums(art.id, albums, next_url, next_url.empty());
        }

        bool still_active = false;
        {
            std::lock_guard lock(mutex_);
            active_artist_albums_loading_ = false;
            if (active_playlist_id_ == key) {
                snapshot_.active_albums = std::move(albums);
                active_artist_albums_next_url_ = next_url;
                snapshot_.active_albums_has_more = !next_url.empty();
                snapshot_.loading_view = false;
                still_active = true;
            }
        }
        if (still_active) notify_observers();
    });
}

void AppService::refreshActiveView() {
    std::optional<Artist> art;
    std::optional<Album> alb;
    {
        std::lock_guard lock(mutex_);
        art = active_artist_;
        alb = active_album_;
    }
    if (art) {
        openArtist(std::move(*art), true);
    } else if (alb) {
        openAlbum(std::move(*alb), true);
    }
}

void AppService::removeRecentArtist(std::string artist_id) {
    if (artist_id.empty() || !db_) return;
    (void)db_->invalidate_artist_cache(artist_id);
    if (auto ra = db_->load_recent_cached_artists(15); ra) {
        {
            std::lock_guard lock(mutex_);
            snapshot_.recent_artists = std::move(*ra);
        }
        notify_observers();
    }
}

void AppService::removeRecentAlbum(std::string album_id) {
    if (album_id.empty() || !db_) return;
    (void)db_->invalidate_album_cache(album_id);
    if (auto ra = db_->load_recent_cached_albums(15); ra) {
        {
            std::lock_guard lock(mutex_);
            snapshot_.recent_albums = std::move(*ra);
        }
        notify_observers();
    }
}

void AppService::save_playback_session() {
    if (!db_) return;
    nlohmann::json j;
    {
        std::lock_guard lock(mutex_);
        if (session_saved_) return;
        session_saved_ = true;
        j["volume"] = volume_;
        j["muted"] = muted_;
        j["shuffle"] = snapshot_.queue.shuffle;
        j["repeat"] = static_cast<int>(snapshot_.queue.repeat);
        j["position_ms"] = snapshot_.playback.position_ms;
        if (snapshot_.queue.current_index) {
            j["current_index"] = *snapshot_.queue.current_index;
        }
        nlohmann::json items = nlohmann::json::array();
        const size_t cap = std::min<size_t>(snapshot_.queue.items.size(), 100);
        for (size_t i = 0; i < cap; ++i) {
            const auto& t = snapshot_.queue.items[i];
            items.push_back({{"id", t.id},
                             {"uri", t.uri},
                             {"title", t.title},
                             {"artist", t.artist},
                             {"album", t.album},
                             {"art_url", t.art_url},
                             {"duration_ms", t.duration_ms},
                             {"album_id", t.album_id},
                             {"artist_id", t.artist_id}});
        }
        j["items"] = std::move(items);
    }
    (void)db_->set_meta("playback_session", j.dump());
}

void AppService::restore_playback_session() {
    if (!db_) return;
    auto raw = db_->get_meta("playback_session");
    if (!raw || !*raw || (*raw)->empty()) return;
    try {
        auto j = nlohmann::json::parse(**raw);
        if (j.contains("volume") && j["volume"].is_number()) {
            volume_ = std::clamp(j["volume"].get<float>(), 0.0f, 1.0f);
        }
        if (j.contains("muted") && j["muted"].is_boolean()) {
            muted_ = j["muted"].get<bool>();
        }
        if (playback_backend_) {
            playback_backend_->set_volume(volume_);
            playback_backend_->set_muted(muted_);
        }
        const bool shuffle = j.value("shuffle", false);
        const int rep_raw = j.value("repeat", 0);
        const RepeatMode repeat =
            (rep_raw >= 0 && rep_raw <= 2) ? static_cast<RepeatMode>(rep_raw) : RepeatMode::Off;
        const uint32_t pos_ms = j.value("position_ms", 0u);
        std::vector<Track> items;
        if (j.contains("items") && j["items"].is_array()) {
            for (const auto& it : j["items"]) {
                if (!it.is_object()) continue;
                Track t;
                t.id = it.value("id", "");
                t.uri = it.value("uri", "");
                t.title = it.value("title", "");
                t.artist = it.value("artist", "");
                t.album = it.value("album", "");
                t.art_url = it.value("art_url", "");
                t.duration_ms = it.value("duration_ms", 0u);
                t.album_id = it.value("album_id", "");
                t.artist_id = it.value("artist_id", "");
                if (!t.uri.empty()) items.push_back(std::move(t));
            }
        }
        if (!items.empty()) {
            const size_t idx = j.value("current_index", size_t{0});
            playback_controller_.restore_paused(std::move(items), idx, pos_ms, shuffle, repeat);
            session_track_needs_start_ = true;
        } else {
            playback_controller_.set_shuffle(shuffle);
            playback_controller_.set_repeat(repeat);
        }
        update_playback_locked();
    } catch (...) {
    }
}

void AppService::search(std::string query) {
    const auto first = query.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        {
            std::lock_guard lock(mutex_);
            latest_search_query_.clear();
            snapshot_.search_results = {};
        }
        notify_observers();
        return;
    }
    const auto last = query.find_last_not_of(" \t\r\n");
    std::string trimmed = query.substr(first, last - first + 1);
    std::string norm_q = trimmed;
    std::transform(norm_q.begin(), norm_q.end(), norm_q.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    constexpr int64_t kSearchCacheTtlSec = 15 * 60;
    constexpr size_t kMaxSearchCacheEntries = 25;
    const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(
                            std::chrono::system_clock::now().time_since_epoch())
                            .count();

    // 1. Check short-TTL in-memory search cache
    bool cache_hit = false;
    {
        std::lock_guard lock(mutex_);
        latest_search_query_ = norm_q;
        auto it = std::find_if(search_cache_.begin(), search_cache_.end(),
                               [&](const auto& e) { return e.first == norm_q; });
        if (it != search_cache_.end() && (now - it->second.fetched_at) < kSearchCacheTtlSec) {
            snapshot_.search_results = it->second.results;
            snapshot_.error.reset();
            auto entry = std::move(*it);
            search_cache_.erase(it);
            search_cache_.push_back(std::move(entry));
            cache_hit = true;
        }
    }
    if (cache_hit) {
        notify_observers();
        return;
    }

    // 2. Instant local SQLite FTS results while remote search is in flight
    bool has_local = false;
    if (db_) {
        if (auto local = db_->search_tracks_fts(trimmed, 20); local && !local->empty()) {
            has_local = true;
            {
                std::lock_guard lock(mutex_);
                if (latest_search_query_ == norm_q) {
                    snapshot_.search_results = {};
                    snapshot_.search_results.tracks = std::move(*local);
                }
            }
            notify_observers();
        }
    }

    enqueue_task([this, q = std::move(trimmed), norm_q = std::move(norm_q), has_local]() {
        if (!spotify_api_) return;
        auto res = spotify_api_->search(q);
        if (!res) {
            if (!has_local) return set_error(res.error(), [this, q]() { search(q); });
            return;
        }

        const int64_t fetched_now = std::chrono::duration_cast<std::chrono::seconds>(
                                        std::chrono::system_clock::now().time_since_epoch())
                                        .count();
        bool still_latest = false;
        {
            std::lock_guard lock(mutex_);
            std::erase_if(search_cache_, [&](const auto& e) { return e.first == norm_q; });
            if (search_cache_.size() >= kMaxSearchCacheEntries) {
                search_cache_.erase(search_cache_.begin());
            }
            search_cache_.push_back({norm_q, SearchCacheEntry{*res, fetched_now}});
            if (latest_search_query_ == norm_q) {
                snapshot_.search_results = std::move(*res);
                snapshot_.error.reset();
                still_latest = true;
            }
        }
        if (still_latest) notify_observers();
    });
}

void AppService::refreshLibrary() {
    enqueue_task([this]() {
        {
            std::lock_guard lock(mutex_);
            snapshot_.syncing = true;
            snapshot_.error.reset();
        }
        notify_observers();

        auto res = do_sync_library();
        {
            std::lock_guard lock(mutex_);
            snapshot_.syncing = false;
        }
        if (!res) {
            set_error(res.error(), [this]() { refreshLibrary(); });
        } else {
            notify_observers();
        }
    });
}

void AppService::startLogin() {
    bool expected = false;
    if (!login_in_progress_.compare_exchange_strong(expected, true)) {
        std::string pending_url;
        {
            std::lock_guard lock(mutex_);
            pending_url = pending_auth_url_;
        }
        if (!pending_url.empty() && on_auth_url_) {
            on_auth_url_(pending_url);
        }
        return;
    }

    enqueue_task([this]() {
        struct LoginGuard {
            AppService* self;
            ~LoginGuard() {
                {
                    std::lock_guard lock(self->mutex_);
                    self->pending_auth_url_.clear();
                }
                self->login_in_progress_.store(false);
            }
        } guard{this};

        if (!oauth_) return;
        auto on_url = [this](const std::string& url) {
            {
                std::lock_guard lock(mutex_);
                pending_auth_url_ = url;
            }
            std::cerr << "[oauth] Open in browser to sign in: " << url << '\n';
            if (on_auth_url_) {
                on_auth_url_(url);
            }
        };
        auto res = oauth_->login(std::chrono::milliseconds(180000), on_url);
        if (!res) return set_error(res.error(), [this]() { startLogin(); });
#ifdef SPPOTI_ENABLE_LIBRESPOT
        if (librespot_source_) librespot_source_->connect_streaming();
#endif
        {
            std::lock_guard lock(mutex_);
            snapshot_.authenticated = true;
            snapshot_.error.reset();
        }
        notify_observers();
        auto sync_res = do_sync_library();
        if (!sync_res) set_error(sync_res.error(), [this]() { refreshLibrary(); });
    });
}

void AppService::logout() {
    if (oauth_) oauth_->clear_tokens();
    {
        std::lock_guard lock(mutex_);
        snapshot_.authenticated = false;
        snapshot_.user_display_name.clear();
        snapshot_.playlists.clear();
        snapshot_.active_tracks.clear();
        active_playlist_id_.clear();
        snapshot_.search_results = {};
        snapshot_.error.reset();
        playback_controller_.clear_queue();
        update_playback_locked();
    }
    if (playback_backend_) playback_backend_->stop();
    notify_observers();
}

std::expected<void, AppError> AppService::do_sync_library() {
    if (!spotify_api_) return {};

    auto name_res = spotify_api_->get_current_user_display_name();
    if (name_res) {
        std::lock_guard lock(mutex_);
        snapshot_.user_display_name = *name_res;
    }

    std::optional<AppError> first_error;

    auto pls_res = spotify_api_->get_user_playlists();
    if (pls_res) {
        if (db_) {
            db_->sync_playlists(*pls_res);
        }
        {
            std::lock_guard lock(mutex_);
            snapshot_.playlists = std::move(*pls_res);
        }
        notify_observers();
    } else {
        first_error = pls_res.error();
    }

    auto tracks_res = spotify_api_->get_liked_tracks();
    if (tracks_res) {
        if (db_) {
            db_->upsert_tracks(*tracks_res);
        }
        {
            std::lock_guard lock(mutex_);
            snapshot_.liked_track_ids.clear();
            snapshot_.liked_track_ids.reserve(tracks_res->size());
            for (const auto& t : *tracks_res) snapshot_.liked_track_ids.push_back(t.id);
            if (active_playlist_id_.empty()) {
                snapshot_.active_tracks = *tracks_res;
            }
        }
        notify_observers();
    } else if (!first_error) {
        first_error = tracks_res.error();
    }

    if (first_error) return std::unexpected(*first_error);
    if (db_) {
        const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(
                                std::chrono::system_clock::now().time_since_epoch())
                                .count();
        db_->set_meta("last_library_sync", std::to_string(now));
    }
    return {};
}

}  // namespace sppoti::core
