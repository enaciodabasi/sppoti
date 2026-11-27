---
title: Sppoti Linux Desktop Client MVP
status: approved
slug: sppoti-mvp
---

## Problem
The official Spotify Linux desktop client is an Electron/CEF application with slow startup, high memory usage (400-800 MB RAM), sluggish scrolling on large playlists, and uneven Wayland/PipeWire integration. Existing native community clients either lack local Spotify Premium audio playback or sacrifice visual polish for terminal/minimalist UIs. Sppoti solves this by pairing a high-performance C++23 core (PipeWire audio engine, SQLite FTS5 cache, `librespot` C-FFI streaming bridge) with a hardware-accelerated Qt 6 / Qt Quick desktop UI.

## Requirements
- R1: THE SYSTEM SHALL build the C++23 core library (`sppoti_core`), the Rust `sp_bridge` static library, the Qt 6 QML desktop executable (`sppoti`), and the automated test suites on Linux using CMake and Ninja.
- R2: WHEN the user initiates login THE SYSTEM SHALL authenticate with Spotify using OAuth 2.0 PKCE via a loopback `http://127.0.0.1:<port>/callback` listener, persist tokens in the Linux keyring via `libsecret`, and automatically refresh expired access tokens.
- R3: WHILE audio is playing THE SYSTEM SHALL stream 44.1 kHz stereo `float32` PCM through a lock-free SPSC ring buffer to PipeWire (`libpipewire-0.3`) with zero heap allocations and zero mutex locks on the real-time audio callback thread, supporting perceptual volume scaling, mute, pause, resume, and seek flush.
- R4: WHEN the user plays a Spotify track URI with an authenticated Spotify Premium session THE SYSTEM SHALL decrypt and decode the Spotify audio stream via `crates/sp_bridge` (`librespot`) into the C++23 `AudioEngine` and automatically advance when a track ends.
- R5: WHEN the user invokes play, pause, resume, seek, next, previous, enqueue, reorder/clear queue, shuffle, or repeat THE SYSTEM SHALL update playback and queue state deterministically and publish an immutable `StateSnapshot` to registered observers.
- R6: WHEN the user is authenticated THE SYSTEM SHALL fetch and paginate the user's profile, Liked Songs, and playlists (with track items) from the Spotify Web API, handling HTTP 401 by refreshing tokens once and HTTP 429 by honoring `Retry-After`.
- R7: WHEN the user enters a search query THE SYSTEM SHALL query Spotify Web API tracks, albums, artists, and playlists while also providing sub-50 ms local FTS5 filtering over cached library tracks.
- R8: WHEN the application launches with an existing local SQLite cache THE SYSTEM SHALL load cached playlists and Liked Songs within 300 ms and refresh them asynchronously in the background.
- R9: WHEN the UI requests album or playlist artwork THE SYSTEM SHALL serve images asynchronously via an in-memory and bounded on-disk LRU cache in `$XDG_CACHE_HOME/sppoti/art/` (default 256 MB), deduplicating concurrent downloads without blocking the UI thread.
- R10: THE SYSTEM SHALL render a three-pane dark Spotify-style Qt 6 / QML desktop interface (sidebar, main content area, persistent now-playing bar, and toggleable queue drawer) with virtualized `ListView` models that scroll smoothly across 10,000+ tracks and respond to keyboard shortcuts.
- R11: WHEN the active track changes and its artwork is available THE SYSTEM SHALL extract a dominant accent color off the UI thread and smoothly animate header and now-playing tint transitions in QML.
- R12: WHILE the application is running THE SYSTEM SHALL expose `org.mpris.MediaPlayer2.sppoti` on the Linux session D-Bus implementing `org.mpris.MediaPlayer2` and `org.mpris.MediaPlayer2.Player` for media keys, desktop panels, and `playerctl`.
- R13: IF network connectivity is lost, Spotify returns an API/auth/non-Premium error, or the PipeWire stream disconnects THEN THE SYSTEM SHALL display a non-blocking error banner in the UI, emit structured logs to stderr/journal, and support automatic recovery or one-click retry without crashing.

## Architecture
Sppoti enforces a strict three-layer architecture so all business logic, audio transport, caching, and API code live in pure C++23 (`sppoti_core`, zero Qt dependency) and can be unit/integration tested headlessly.

- **Rust FFI bridge (`crates/sp_bridge/`)**: Thin static library (`libsp_bridge.a` + `crates/sp_bridge/include/sp_bridge.h`) wrapping `librespot` session/authentication and Spotify audio decryption/Vorbis decoding. A custom `librespot` sink pushes decoded 44.1 kHz stereo `f32` PCM frames into a registered C callback, keeping playback control and audio output in C++.
- **C++23 Core (`src/core/`)**:
  - `src/core/types.hpp`: Domain value types (`Track`, `Playlist`, `Album`, `Artist`, `QueueState`, `PlaybackState`, `AuthTokens`, `AppError`, `StateSnapshot`).
  - `src/core/audio/ring_buffer.hpp`: Lock-free SPSC ring buffer (`std::atomic` acquire/release).
  - `src/core/audio/audio_output.hpp`, `src/core/audio/pipewire_output.cpp`: `IAudioOutput` seam + native `libpipewire-0.3` real-time output (`pw_thread_loop` / `pw_stream`) and `NullAudioOutput` for tests.
  - `src/core/audio/pcm_source.hpp`, `src/core/audio/librespot_source.cpp`: `IPcmSource` seam implemented by `LibrespotPcmSource` (calls `sp_bridge.h`) and `SyntheticPcmSource` in tests.
  - `src/core/audio/audio_engine.hpp`, `src/core/audio/audio_engine.cpp`: Bridges `IPcmSource` -> `RingBuffer` -> `IAudioOutput`, applies cubic volume gain, mute, seek ring-buffer flush, and track-end transitions.
  - `src/core/playback/playback_controller.hpp`, `src/core/playback/playback_controller.cpp`: Queue, history, shuffle (Fisher-Yates), repeat (`Off`/`Context`/`Track`), and transport state machine.
  - `src/core/auth/oauth_client.hpp`, `src/core/auth/secret_store.hpp`, `src/core/auth/libsecret_store.cpp`: OAuth 2.0 PKCE with ephemeral loopback socket + `libsecret-1` token persistence.
  - `src/core/api/http_client.hpp`, `src/core/api/curl_http_client.cpp`, `src/core/api/spotify_api.hpp`, `src/core/api/spotify_api.cpp`: `IHttpClient` seam + `libcurl` + `nlohmann/json` Web API client with 401 refresh and 429 `Retry-After`.
  - `src/core/cache/library_db.hpp`, `src/core/cache/library_db.cpp`: SQLite3 (WAL mode + FTS5) metadata store.
  - `src/core/cache/image_cache.hpp`, `src/core/cache/image_cache.cpp`: Async deduplicated artwork fetcher + memory/disk LRU cache + dominant accent color extraction.
  - `src/core/app_service.hpp`, `src/core/app_service.cpp`: Single high-leverage facade owning all core subsystems and emitting immutable `StateSnapshot` updates over an observer callback.
- **Qt 6 / QML Application (`src/app/`)**:
  - `src/app/main.cpp`: Bootstraps `QGuiApplication`, `AppService`, `ArtImageProvider`, QML engine, and `MprisAdapter`.
  - `src/app/models/`: `PlayerBridge`, `LibraryBridge`, `TrackListModel`, `QueueListModel`, `ArtImageProvider` (`QQuickAsyncImageProvider`). Marshals `AppService` observer callbacks onto the Qt main thread via `QMetaObject::invokeMethod(..., Qt::QueuedConnection)`.
  - `src/app/platform/mpris_adapter.hpp`, `src/app/platform/mpris_adapter.cpp`: `Qt6::DBus` MPRIS2 adaptor backed by `AppService`.
  - `src/app/qml/`: `Main.qml`, `Theme.qml`, `Sidebar.qml`, `TrackTableView.qml`, `SearchView.qml`, `NowPlayingBar.qml`, `QueueDrawer.qml`, `LoginOverlay.qml`.

```mermaid
sequenceDiagram
    participant QML as Qt6 QML UI
    participant App as AppService (C++23)
    participant SP as sp_bridge (Rust/librespot)
    participant RB as SPSC RingBuffer
    participant PW as PipeWire RT Thread

    QML->>App: playTrack(trackUri, context)
    App->>SP: sp_bridge_load_track(uri, 0, true)
    loop Streaming
        SP-->>App: SpPcmCallback(f32* frames, count)
        App->>RB: tryPush(frames, count)
        PW->>RB: tryPop(out, nframes)
        PW->>PW: apply atomic gain & write PipeWire buffer
    end
    SP-->>App: SpEventCallback(TrackEnded)
    App->>App: PlaybackController::advanceNext()
    App-->>QML: StateSnapshot (QueuedConnection)
```

## Interfaces

### 1. Rust C-FFI (`crates/sp_bridge/include/sp_bridge.h`)
```c
typedef struct SpBridgeHandle SpBridgeHandle;
typedef enum {
    SP_EVENT_SESSION_READY = 1,
    SP_EVENT_TRACK_READY = 2,
    SP_EVENT_TRACK_ENDED = 3,
    SP_EVENT_POSITION_UPDATE = 4,
    SP_EVENT_ERROR = 5,
    SP_EVENT_DISCONNECTED = 6
} SpEventType;

typedef void (*SpPcmCallback)(const float* interleaved_lr, size_t frame_count, void* userdata);
typedef void (*SpEventCallback)(SpEventType type, int32_t code, uint32_t pos_ms, const char* msg, void* userdata);

SpBridgeHandle* sp_bridge_create(const char* cache_dir, SpPcmCallback pcm_cb, SpEventCallback evt_cb, void* userdata);
int32_t sp_bridge_connect_oauth(SpBridgeHandle* h, const char* access_token);
int32_t sp_bridge_load_track(SpBridgeHandle* h, const char* track_uri, uint32_t start_pos_ms, bool auto_play);
int32_t sp_bridge_pause(SpBridgeHandle* h);
int32_t sp_bridge_resume(SpBridgeHandle* h);
int32_t sp_bridge_seek(SpBridgeHandle* h, uint32_t pos_ms);
int32_t sp_bridge_stop(SpBridgeHandle* h);
void    sp_bridge_destroy(SpBridgeHandle* h);
```

### 2. C++23 Core Facade (`src/core/app_service.hpp`)
```cpp
namespace sppoti::core {
class AppService {
public:
    using Observer = std::function<void(const StateSnapshot&)>;

    explicit AppService(AppServiceDeps deps);
    ~AppService();

    uint64_t subscribe(Observer cb);
    void unsubscribe(uint64_t id);
    StateSnapshot snapshot() const;

    void startLogin();
    void logout();
    void refreshLibrary();
    void openPlaylist(std::string playlist_id);
    void search(std::string query);
    std::vector<Track> filterLocalTracks(std::string_view query, size_t limit = 100) const;

    void playTrack(std::string track_uri, std::vector<Track> context_tracks, size_t start_index);
    void togglePlayPause();
    void seekMs(uint32_t pos_ms);
    void nextTrack();
    void previousTrack();
    void enqueueTrack(Track track);
    void setVolume(float linear_0_to_1);
    void setMuted(bool muted);
    void setShuffle(bool enabled);
    void cycleRepeat();
    void retryLastError();
};
}
```

### 3. Qt 6 QML Bridge & Image Provider (`src/app/models/`)
- `PlayerBridge` QML singleton/context properties: `playing`, `buffering`, `currentTrack` (title, artist, album, artUrl, durationMs), `positionMs`, `volume`, `muted`, `shuffle`, `repeatMode`, `accentColor`, `errorBanner`; `Q_INVOKABLE` methods mirroring `AppService` transport calls.
- `LibraryBridge`: `authenticated`, `userDisplayName`, `syncing`, `playlistsModel`, `activeTracksModel` (`TrackListModel`), `searchResultsModel`, `queueModel` (`QueueListModel`), plus `login()`, `logout()`, `selectPlaylist(id)`, `search(query)`.
- `ArtImageProvider`: registered as `image://art/<sha256_or_url_id>`, returns `QQuickImageResponse*` fulfilled asynchronously from `ImageCache`.

### 4. MPRIS2 D-Bus Interface (`src/app/platform/mpris_adapter.hpp`)
- Service name: `org.mpris.MediaPlayer2.sppoti`
- Object path: `/org/mpris/MediaPlayer2`
- Interfaces: `org.mpris.MediaPlayer2` (`Raise`, `Quit`, `Identity="Sppoti"`) and `org.mpris.MediaPlayer2.Player` (`Play`, `Pause`, `PlayPause`, `Stop`, `Next`, `Previous`, `Seek`, `SetPosition`, properties `PlaybackStatus`, `Metadata`, `Volume`, `Position`, `CanControl`, `CanPlay`, `CanPause`, `CanSeek`, `CanGoNext`, `CanGoPrevious`).

### 5. Configuration & Environment
- `SPPOTI_CLIENT_ID` (or `$XDG_CONFIG_HOME/sppoti/config.toml` key `client_id`): Spotify Developer App Client ID for PKCE OAuth.
- Redirect URI: `http://127.0.0.1:43821/callback` (configurable via `callback_port` in `config.toml`).
- Data/Cache paths: `$XDG_DATA_HOME/sppoti/library.db`, `$XDG_CACHE_HOME/sppoti/art/`, `$XDG_CACHE_HOME/sppoti/sp_audio/`.

## Data model

### SQLite Schema (`$XDG_DATA_HOME/sppoti/library.db`, WAL mode)
- `meta(key TEXT PRIMARY KEY, value TEXT NOT NULL)` — schema version, last sync timestamp, cached user profile JSON.
- `tracks(id TEXT PRIMARY KEY, uri TEXT NOT NULL UNIQUE, title TEXT NOT NULL, artist TEXT NOT NULL, album TEXT NOT NULL, duration_ms INTEGER NOT NULL, art_url TEXT, added_at TEXT, raw_json TEXT)`
- `playlists(id TEXT PRIMARY KEY, name TEXT NOT NULL, owner TEXT NOT NULL, art_url TEXT, snapshot_id TEXT, track_count INTEGER NOT NULL, updated_at INTEGER NOT NULL)`
- `playlist_tracks(playlist_id TEXT NOT NULL, position INTEGER NOT NULL, track_id TEXT NOT NULL, PRIMARY KEY (playlist_id, position), FOREIGN KEY (playlist_id) REFERENCES playlists(id) ON DELETE CASCADE, FOREIGN KEY (track_id) REFERENCES tracks(id))`
- `tracks_fts` (`VIRTUAL TABLE tracks_fts USING fts5(title, artist, album, content='tracks', content_rowid='rowid')` + insert/update/delete triggers).

### Keyring & Artwork Cache
- **Keyring (`libsecret`)**: schema `dev.sppoti.oauth`, attributes `account=default`, secret JSON `{access_token, refresh_token, expires_at_epoch, scope}`.
- **Artwork LRU (`$XDG_CACHE_HOME/sppoti/art/`)**: files named `<sha256(url)>.img` tracked in SQLite or sidecar index `art_index.db` (`key TEXT PRIMARY KEY, bytes INTEGER, last_access INTEGER, accent_rgb INTEGER`) evicted oldest-first when total exceeds 256 MB.

## Error handling
- **Missing `client_id`**: Startup shows setup guidance inside `LoginOverlay.qml` explaining how to set `SPPOTI_CLIENT_ID` or `config.toml`; logged at `ERROR`.
- **OAuth timeout / user cancel / port bind failure**: Loopback listener times out after 180s or reports bind error; returns `AuthError` to UI banner with "Try Again"; never leaves hanging sockets.
- **Expired token (`401`)**: `SpotifyApi` acquires a single refresh lock, refreshes tokens once via `OAuthClient`, updates `libsecret` + reconnects `sp_bridge`, and retries the original request. If refresh fails (revoked), transitions to logged-out state with banner.
- **Rate limit (`429`)**: Honors `Retry-After` header (capped at 30s), backs off, and surfaces subtle "Sync delayed" status without interrupting playback.
- **Non-Premium account or DRM/stream failure from `sp_bridge`**: `SpEventCallback(SP_EVENT_ERROR)` stops buffering, transitions `PlaybackState::Error`, logs numeric code + message, and displays actionable banner (e.g., "Spotify Premium is required for local playback").
- **PipeWire daemon restart / device unplug**: `PipeWireOutput` catches stream error/disconnect callbacks, logs a warning, pauses playback cleanly, and retries stream reconnect with exponential backoff (0.5s -> 5s) so audio resumes cleanly when PipeWire returns.
- **Network offline**: Cached SQLite library and disk artwork remain browsable; remote search and uncached playback show an offline banner with retry button.

## Test strategy
Every requirement is covered by automated tests run headless via CTest (`ctest --preset dev --output-on-failure`) and Cargo (`cargo test --manifest-path crates/sp_bridge/Cargo.toml`):
- **R1**: CI/build verification command (`cmake --preset dev && cmake --build --preset dev && ctest --preset dev --output-on-failure`).
- **R2**: Unit + local loopback integration tests in `tests/core/oauth_test.cpp` (PKCE S256 verifier/challenge vectors, loopback callback HTTP handling, `FakeSecretStore`, token refresh race safety).
- **R3**: Unit tests in `tests/core/ring_buffer_test.cpp` (concurrent SPSC producer/consumer stress test, wraparound, underrun) and `tests/core/audio_engine_test.cpp` (volume curve, mute, pause/resume/seek flush using `NullAudioOutput` + `SyntheticPcmSource`).
- **R4**: Rust unit tests in `crates/sp_bridge/src/lib.rs` (handle lifecycle, invalid URI/unauthenticated error codes, callback routing) + C++ integration test in `tests/core/librespot_source_test.cpp` verifying FFI bridge initialization/teardown and error propagation.
- **R5**: Unit tests in `tests/core/playback_controller_test.cpp` (queue transitions, shuffle determinism/coverage, repeat modes, history, snapshot immutability).
- **R6, R7**: Unit + contract tests in `tests/core/spotify_api_test.cpp` using `FakeHttpClient` with recorded Spotify Web API JSON fixtures covering pagination, search parsing, 401 single-flight refresh, and 429 `Retry-After`.
- **R8**: Integration tests in `tests/core/library_db_test.cpp` (schema migration, 10,000-track bulk insert, cold-load benchmark <300 ms, FTS5 query benchmark <50 ms).
- **R9**: Unit + integration tests in `tests/core/image_cache_test.cpp` (in-flight request deduplication, disk LRU eviction over byte cap, corrupt file recovery, accent color extraction).
- **R10, R11**: Headless Qt tests (`QT_QPA_PLATFORM=offscreen`) in `tests/app/models_test.cpp` (10k-row `TrackListModel` incremental updates, `PlayerBridge` property signals, accent color change notification) + QML scene load smoke test (`Main.qml` instantiates with zero QML warnings/errors).
- **R12**: Headless Qt D-Bus test in `tests/app/mpris_adapter_test.cpp` (private `dbus-run-session` verifying `org.mpris.MediaPlayer2.sppoti` properties and Play/Pause/Next/Seek commands mutate `AppService`).
- **R13**: Fault-injection tests across `spotify_api_test.cpp`, `audio_engine_test.cpp`, and `app_service_test.cpp` verifying offline/401/429/disconnect transitions emit error banners and recover on retry without crashing.

## Alternatives considered
- **Slint / GTK 4 / WebKitGTK instead of Qt 6**: Slint has a smaller desktop widget/ecosystem footprint and dual licensing; GTK 4 requires more CSS overrides for non-GNOME Spotify aesthetics; WebKitGTK adds ~120-180 MB RAM and Wayland compositor quirks. Qt 6 / Qt Quick was selected by the user for native C++23 integration, GPU scene graph animations, and Linux D-Bus/MPRIS support.
- **Separate `librespot` daemon over IPC/PipeWire vs. embedded Rust `sp_bridge` C-FFI**: Running `librespot` as an external subprocess communicating over stdout/IPC adds process supervision, duplicate audio routing, and higher seek latency. Embedding `librespot` as a static library via a narrow 8-function C FFI into `sppoti_core` keeps single-binary deployment and puts volume, gapless buffering, and PipeWire output under direct C++23 control.
- **Direct Qt types inside `src/core/` vs. pure C++23 `AppService` seam**: Using `QObject`/`QNetworkAccessManager` inside `core/` would couple tests, audio, and API logic to Qt's event loop. Keeping `sppoti_core` pure C++23 behind a single `AppService` facade lets core tests run fast without Qt and isolates all UI threading at `src/app/models/`.

## Risks and open questions
- **Spotify Developer App Client ID**: Spotify Web API OAuth PKCE requires the user to create a free Spotify Developer App (with redirect URI `http://127.0.0.1:43821/callback`) and supply `SPPOTI_CLIENT_ID`. We must not hardcode a shared secret or personal client ID in git.
- **Unofficial `librespot` audio protocol**: Spotify periodically updates its internal access-point/OAuth audio auth flow; isolating `librespot` behind the 8-function `sp_bridge.h` C ABI contains future `librespot` crate upgrades to `crates/sp_bridge/` alone.
- **System dev dependencies on Ubuntu 24.04**: `qt6-base-dev`, `qt6-declarative-dev`, `qml6-module-qtquick*`, `libsecret-1-dev`, and `nlohmann-json3-dev` are not yet installed and must be installed once during T1 (confirmed approved by user).
- **Spotify playback session token scope**: Verify during T5 that the chosen `librespot` version supports authenticating directly with the OAuth PKCE access token (`streaming` scope) rather than requiring a separate Zeroconf/OAuth dance; if `librespot` requires its own OAuth token exchange, encapsulate it inside `sp_bridge_connect_oauth`.

## Task breakdown
- T1: Project scaffold, CMake/Ninja presets, Qt6/libsecret dependency setup, and core domain types (R1) [depends on: none]
- T2: Lock-free SPSC ring buffer, PipeWire audio output, AudioEngine, and PlaybackController queue/state machine (R3, R5) [depends on: T1]
- T3: SQLite WAL+FTS5 library cache and async bounded LRU artwork cache with accent color extraction (R8, R9, R11) [depends on: T1]
- T4: OAuth 2.0 PKCE loopback auth, libsecret token store, and Spotify Web API client with 401/429 handling (R2, R6, R7, R13) [depends on: T1]
- T5: Rust sp_bridge C-FFI crate wrapping librespot and C++ LibrespotPcmSource integration (R4, R13) [depends on: T2, T4]
- T6: AppService C++23 facade integrating auth, API, caches, playback, and snapshot observers (R5, R6, R7, R8, R13) [depends on: T2, T3, T4, T5]
- T7: Qt 6 C++ QML bridges, virtualized TrackListModel/QueueListModel, and async ArtImageProvider (R9, R10, R11) [depends on: T6]
- T8: Qt Quick QML three-pane dark UI, login overlay, search view, queue drawer, animations, and keyboard shortcuts (R10, R11, R13) [depends on: T7]
- T9: MPRIS2 D-Bus adapter and headless integration verification (R12) [depends on: T7]
