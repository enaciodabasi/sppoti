# Sppoti Architecture

Sppoti is a native Linux Spotify desktop client designed for low memory footprint, responsive 60 fps UI, and clean separation between a **Qt-free C++23 core**, a **Qt 6 Widgets presentation & platform layer**, and **swappable playback backends** (Spotify Soloist or an in-process Rust `librespot` FFI bridge).

---

## 1. High-Level System Architecture

```mermaid
flowchart TD
    subgraph UI["Qt 6 Presentation & Platform Layer (src/app/)"]
        WIDGETS["Qt 6 Widgets Views\nMainWindow, HomeView, Sidebar,\nTrackTableView, SearchView, LyricsView,\nNowPlayingBar, QueueDrawer, Overlays"]
        PB["PlayerBridge\n(QObject properties, commands & lyrics)"]
        LB["LibraryBridge\n(Playlists, Models, Saved Albums/Artists)"]
        ART["ArtImageLoader\n(Async QThreadPool + QPixmapCache)"]
        MPRIS["MprisAdapter\n(org.mpris.MediaPlayer2.sppoti)"]
        PLAT["SingleInstanceGuard & SoloistUpdater\n(AF_UNIX socket & 90-day CDN updater)"]
    end

    subgraph Core["Qt-Free C++23 Core (src/core/)"]
        SVC["AppService\n(Facade, StateSnapshot, 2-Thread Worker Pool)"]
        PC["PlaybackController\n(Queue, Shuffle, Repeat, Transitions)"]
        API["SpotifyApi & LrclibClient\n(Web API + LRCLIB Synced Lyrics)"]
        OAUTH["OAuthClient\n(PKCE + Loopback Callback)"]
        DB["LibraryDb\n(SQLite WAL + FTS5 + Lyrics/Recent Cache)"]
        IMG["ImageCache & AccentColor\n(Disk/RAM Cache + Dominant Color)"]
        SEC["LibsecretStore\n(System Keyring)"]
        HTTP["CurlHttpClient\n(libcurl)"]
        BACK["IPlaybackBackend\n(Abstract Playback Interface)"]
    end

    subgraph Backends["Playback Backends"]
        SOL["SoloistPlaybackBackend\n(RFC 6455 Loopback WebSocket)"]
        SOLPROC["soloist Daemon\n(External Process -> PipeWire)"]
        AE["AudioEngine\n(Lock-Free RingBuffer + Volume/Mute)"]
        LS["LibrespotPcmSource\n(C++ Wrapper)"]
        RUST["crates/sp_bridge\n(Rust librespot 0.8 + Tokio)"]
        PW["PipeWireOutput\n(libpipewire-0.3 RT Callback)"]
    end

    WIDGETS <--> PB
    WIDGETS <--> LB
    WIDGETS --> ART
    MPRIS <--> SVC
    PB <--> SVC
    LB <--> SVC
    ART --> IMG

    SVC --> PC
    SVC --> API
    SVC --> OAUTH
    SVC --> DB
    SVC --> IMG
    SVC --> BACK

    API --> HTTP
    API --> OAUTH
    OAUTH --> HTTP
    OAUTH --> SEC

    BACK -.-> SOL
    SOL <-->|"ws://127.0.0.1:9090"| SOLPROC

    BACK -.-> AE
    AE --> LS
    AE --> PW
    LS <-->|"C FFI (sp_bridge.h)"| RUST
```

### Layer Rules
- **`src/core/` is strictly Qt-free**: No `Qt6` headers or types appear anywhere in `src/core/`. All state crosses the boundary as plain C++ value structs (`StateSnapshot`, `Track`, `Playlist`, `AppError`).
- **`src/app/` owns the Qt event loop & platform integration**: Bridges subscribe to `AppService` and marshal snapshots onto the Qt GUI thread via `QMetaObject::invokeMethod(..., Qt::QueuedConnection)`.
- **`crates/sp_bridge/` is an isolated Rust static library (`libsp_bridge.a`)**: Built automatically by CMake via `cargo`, exposing a minimal panic-safe C ABI (`sp_bridge.h`).

---

## 2. Repository Layout

| Directory | Responsibility | Key Files |
| --- | --- | --- |
| `src/core/` | Application facade & shared domain types | `app_service.{hpp,cpp}`, `types.hpp` |
| `src/core/api/` | Spotify Web API client, LRCLIB synced lyrics client, HTTP transport | `spotify_api.{hpp,cpp}`, `lrclib_client.{hpp,cpp}`, `curl_http_client.cpp` |
| `src/core/auth/` | OAuth 2.0 PKCE + `libsecret` keyring storage | `oauth_client.{hpp,cpp}`, `libsecret_store.cpp` |
| `src/core/cache/` | SQLite WAL + FTS5 library/lyrics/recent DB, album art cache, accent extraction | `library_db.{hpp,cpp}`, `image_cache.{hpp,cpp}`, `accent_color.{hpp,cpp}` |
| `src/core/playback/` | Queue, shuffle, repeat, and track transition state machine | `playback_controller.{hpp,cpp}` |
| `src/core/audio/` | Swappable playback backends, PipeWire output, lock-free ring buffer | `playback_backend.hpp`, `soloist_backend.{hpp,cpp}`, `audio_engine.{hpp,cpp}`, `librespot_source.{hpp,cpp}`, `pipewire_output.cpp`, `ring_buffer.hpp` |
| `src/app/models/` | Qt bridges, list models, and async `ArtImageLoader` | `player_bridge.{hpp,cpp}`, `library_bridge.{hpp,cpp}`, `track_list_model.{hpp,cpp}`, `queue_list_model.{hpp,cpp}`, `art_image_loader.{hpp,cpp}` |
| `src/app/platform/` | Linux session D-Bus MPRIS2, POSIX single-instance guard, Soloist auto-updater | `mpris_adapter.{hpp,cpp}`, `single_instance.{hpp,cpp}`, `soloist_updater.{hpp,cpp}` |
| `src/app/ui/` | Dark three-pane Qt 6 Widgets desktop UI | `main_window.{hpp,cpp}`, `home_view.{hpp,cpp}`, `sidebar.{hpp,cpp}`, `track_table_view.{hpp,cpp}`, `search_view.{hpp,cpp}`, `lyrics_view.{hpp,cpp}`, `now_playing_bar.{hpp,cpp}`, `queue_drawer.{hpp,cpp}`, `login_overlay.{hpp,cpp}`, `error_banner.{hpp,cpp}`, `track_item_delegate.{hpp,cpp}`, `scrub_slider.{hpp,cpp}`, `icons.{hpp,cpp}`, `theme.{hpp,cpp}` |
| `assets/` | Desktop launcher entry and scalable SVG icon | `sppoti.desktop`, `sppoti.svg` |
| `crates/sp_bridge/` | Rust `librespot` 0.8 FFI bridge & PCM callback sink | `src/lib.rs`, `src/sink.rs`, `include/sp_bridge.h` |

---

## 3. Swappable Playback Backend Architecture

`AppService` depends only on `IPlaybackBackend`. At startup, `src/app/main.cpp` selects the backend (auto-launching `soloist` via `QProcess` when `soloist_api_key` / `SOLOIST_API_KEY` is configured, or falling back to `AudioEngine` + `LibrespotPcmSource`).

```mermaid
classDiagram
    class IPlaybackBackend {
        <<interface>>
        +play(uri, start_pos_ms) bool
        +pause() void
        +resume() void
        +stop() void
        +seek_ms(pos_ms) void
        +set_volume(linear_0_to_1) void
        +set_muted(muted) void
        +set_on_track_ended(cb) void
        +set_on_error(cb) void
    }

    class SoloistPlaybackBackend {
        -SoloistConfig config_
        -int sock_fd_
        -thread reader_thread_
        +play(uri, start_pos_ms) bool
        +pause() void
        +resume() void
        +seek_ms(pos_ms) void
        +set_volume(v) void
        +set_muted(m) void
    }

    class AudioEngine {
        -unique_ptr~IPcmSource~ source_
        -unique_ptr~IAudioOutput~ output_
        -RingBuffer~float~ ring_
        -atomic~float~ volume_
        -atomic~bool~ muted_
        +play(uri, start_pos_ms) bool
        +pause() void
        +resume() void
        +seek_ms(pos_ms) void
    }

    class IPcmSource {
        <<interface>>
        +open(uri, start_pos_ms) bool
        +pause() void
        +resume() void
        +seek_ms(pos_ms) void
        +stop() void
    }

    class IAudioOutput {
        <<interface>>
        +start(render_cb, userdata) bool
        +stop() void
    }

    class LibrespotPcmSource {
        -SpBridgeHandle* handle_
        +connect_streaming() bool
        +connect_oauth(token) bool
    }

    class PipeWireOutput {
        -pw_thread_loop* loop_
        -pw_stream* stream_
    }

    IPlaybackBackend <|.. SoloistPlaybackBackend
    IPlaybackBackend <|.. AudioEngine
    AudioEngine *-- IPcmSource
    AudioEngine *-- IAudioOutput
    IPcmSource <|.. LibrespotPcmSource
    IAudioOutput <|.. PipeWireOutput
```

### Comparing the Two Backends
1. **Spotify Soloist (`SoloistPlaybackBackend`)**:
   - Connects over a local loopback RFC 6455 WebSocket (`ws://127.0.0.1:9090` or auto-discovered from `~/.local/share/soloist/ws.{addr,port}`).
   - Sends JSON control frames (`play`, `pause`, `seek`, `volume`) and listens on a background reader thread for `playback_state` and `error` events.
   - `soloist` renders audio directly to PipeWire using Spotify's official DRM/lossless engine.
2. **In-Process `librespot` (`AudioEngine` + `LibrespotPcmSource` + `PipeWireOutput`)**:
   - Rust `sp_bridge` decodes Ogg Vorbis streams on a Tokio runtime and pushes interleaved stereo `f32` PCM frames across C FFI into a lock-free SPSC `RingBuffer<float>`.
   - `PipeWireOutput` pulls frames from the ring buffer on its real-time audio thread with zero locks and applies linear volume/mute scaling.

---

## 4. Core Data Flows

### 4.1 Startup, Library Sync & `snapshot_id` Playlist Cache

```mermaid
sequenceDiagram
    participant Main as main.cpp
    participant App as AppService
    participant DB as LibraryDb (SQLite)
    participant API as SpotifyApi
    participant UI as Widgets / Bridges

    Main->>App: construct AppService(deps)
    App->>DB: load_playlists() & load_liked_tracks()
    DB-->>App: cached playlists & liked tracks
    App-->>UI: immediate StateSnapshot (<1 ms)

    App->>API: [worker] get_user_playlists()
    API-->>App: remote playlists (with snapshot_id)
    App->>DB: sync_playlists() (upsert + prune deleted only)
    App-->>UI: updated playlists snapshot

    App->>API: [worker] get_liked_tracks()
    API-->>App: liked tracks
    App->>DB: upsert_tracks()
    App-->>UI: updated active_tracks snapshot

    Note over UI,API: User clicks a playlist
    UI->>App: openPlaylist(playlist_id)
    App->>DB: load_playlist_tracks(id) + get_meta("pl_snap:" + id)
    alt Cached tracks exist AND snapshot_id matches
        App-->>UI: instant StateSnapshot (0 network calls)
    else Cache miss or snapshot_id changed
        App-->>UI: show stale cache immediately (if any)
        App->>API: [worker] GET /v1/playlists/{id}/items
        API-->>App: tracks
        App->>DB: replace_playlist_tracks() + set_meta("pl_snap:" + id)
        App-->>UI: StateSnapshot (only if still active_playlist_id_)
    end
```

### 4.2 OAuth 2.0 PKCE Login Flow

```mermaid
sequenceDiagram
    participant UI as LoginOverlay
    participant App as AppService
    participant OAuth as OAuthClient
    participant Browser as System Browser
    participant Spotify as accounts.spotify.com
    participant Sec as LibsecretStore

    UI->>App: startLogin()
    Note over App: login_in_progress_ CAS guard prevents duplicate binds
    App->>OAuth: login(180s, on_auth_url)
    OAuth->>OAuth: bind 127.0.0.1:43821 + PKCE S256 verifier/challenge
    OAuth-->>App: on_auth_url(authorize_url)
    App->>Browser: QDesktopServices::openUrl (Qt main thread)
    Browser->>Spotify: user approves scopes
    Spotify->>OAuth: GET http://127.0.0.1:43821/callback?code=...&state=...
    OAuth->>OAuth: verify CSRF state
    OAuth->>Spotify: POST /api/token (code + code_verifier)
    Spotify-->>OAuth: access_token + refresh_token
    OAuth->>Sec: store_tokens()
    App-->>UI: authenticated = true -> triggers do_sync_library()
```

### 4.3 Track Playback & State Propagation (UI + MPRIS2)

```mermaid
sequenceDiagram
    participant User as QML / MPRIS2 Client
    participant App as AppService
    participant PC as PlaybackController
    participant Back as IPlaybackBackend
    participant PB as PlayerBridge
    participant DBus as MprisAdapter

    User->>App: playTrack(uri)
    App->>App: resolve full Track & context from active_tracks / search_results
    App->>PC: play(context_tracks, start_index)
    App->>Back: play(uri, 0)
    App-->>PB: observer callback -> QueuedConnection -> applySnapshot()
    App-->>DBus: observer callback -> QueuedConnection -> PropertiesChanged
    PB->>PB: fetch album art & extract accentColor on QThreadPool
```

---

## 5. SQLite Cache Schema (`library.db`)

Stored at `$XDG_DATA_HOME/sppoti/library.db` in WAL mode with foreign keys enabled and trigram FTS5 for instant local track filtering.

```mermaid
erDiagram
    playlists {
        TEXT id PK
        TEXT name
        TEXT owner
        TEXT art_url
        TEXT snapshot_id
        INTEGER track_count
        INTEGER updated_at
    }
    tracks {
        TEXT id PK
        TEXT uri UK
        TEXT title
        TEXT artist
        TEXT album
        INTEGER duration_ms
        TEXT art_url
        TEXT album_id
        TEXT artist_id
        TEXT added_at
        TEXT raw_json
    }
    playlist_tracks {
        TEXT playlist_id PK,FK
        INTEGER position PK
        TEXT track_id FK
    }
    recent_plays {
        TEXT track_id PK,FK
        INTEGER played_at
    }
    lyrics_cache {
        TEXT track_id PK
        TEXT synced_lrc
        TEXT plain_lyrics
        INTEGER instrumental
        INTEGER not_found
        INTEGER fetched_at
    }
    saved_albums {
        TEXT id PK
        TEXT uri
        TEXT name
        TEXT artist
        TEXT art_url
        TEXT release_date
        INTEGER total_tracks
        INTEGER position
    }
    followed_artists {
        TEXT id PK
        TEXT uri
        TEXT name
        TEXT image_url
        INTEGER position
    }
    tracks_fts {
        TEXT title
        TEXT artist
        TEXT album
    }
    meta {
        TEXT key PK
        TEXT value
    }

    playlists ||--o{ playlist_tracks : "ON DELETE CASCADE"
    tracks ||--o{ playlist_tracks : "references"
    tracks ||--o| recent_plays : "ON DELETE CASCADE"
    tracks ||--|| tracks_fts : "FTS5 triggers (ai/ad/au)"
```

- `sync_playlists()` deletes only rows removed from Spotify, preserving `playlist_tracks` across launches.
- `meta` stores `pl_snap:<playlist_id>` and `last_library_sync` so `openPlaylist()` and startup sync skip redundant network calls.
- `lyrics_cache` stores both synced/plain LRCLIB results and negative `not_found` hits so repeated plays require zero network calls.
- `recent_plays`, `saved_albums`, and `followed_artists` power the zero-API-call local `HomeView` on startup.

---

## 6. Threading & Concurrency Model

| Thread / Pool | Owner | Responsibilities |
| --- | --- | --- |
| **Qt Main (GUI) Thread** | `QApplication` | Qt 6 Widgets rendering, user input, `PlayerBridge`, `LibraryBridge`, `MprisAdapter` D-Bus slots, `SingleInstanceGuard` socket notifier, `QDesktopServices::openUrl` |
| **Core Worker Pool (2 threads)** | `AppService` | Network I/O (`SpotifyApi`, `LrclibClient`, `OAuthClient`), SQLite writes, `do_sync_library()`, `openPlaylist()`, `search()`, `fetchLyricsForCurrentTrack()` |
| **Soloist Reader Thread** | `SoloistPlaybackBackend` | `poll()` + RFC 6455 frame decoding for `playback_state` and `error` events |
| **PipeWire RT Thread** | `PipeWireOutput` | Lock-free `RingBuffer` reads and audio rendering (only in `librespot` mode) |
| **Tokio Runtime (2 threads)** | `crates/sp_bridge` | `librespot` session, OAuth, and audio decoding (only in `librespot` mode) |
| **Qt Global Thread Pool (2 threads)** | `PlayerBridge` / `ArtImageLoader` / `SoloistUpdater` | Async album art decoding & `QImage::scaled`, dominant accent-color extraction, and background Soloist binary refresh |

**Locking discipline**: `AppService` publishes immutable `std::shared_ptr<const StateSnapshot>` outside `mutex_`, preventing re-entrant deadlocks. Qt bridges re-dispatch observer callbacks to the GUI thread with `Qt::QueuedConnection` and `QPointer` lifetime guards. `SpotifyApi::cancel()` interrupts any active 429 backoff sleep immediately on shutdown.

---

## 7. Testing Strategy

The CTest suite (`ctest --test-dir build/release --output-on-failure`) runs **107 automated tests** across every layer without requiring live Spotify credentials:

- **Core unit & integration tests** (`tests/core/`): `types_test`, `ring_buffer_test`, `audio_engine_test`, `playback_controller_test`, `library_db_test`, `image_cache_test`, `oauth_test`, `lrclib_client_test`, `spotify_api_test`, `librespot_source_test` (when enabled), `soloist_backend_test` (with a real loopback WebSocket mock server), and `app_service_test`.
- **Qt & platform tests** (`tests/app/`): `models_test`, `widgets_smoke_test` (offscreen Qt Widgets layout, `HomeView`/`LyricsView`, shortcuts, accent animation, error/login overlays, `SingleInstanceGuard`, rounded pixmap cache), `soloist_updater_test`, and `mpris_adapter_test` (real D-Bus calls inside `dbus-run-session`).
