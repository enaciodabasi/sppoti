# Sppoti

Lightweight native Linux Spotify client built with C++23, Qt 6 Widgets, PipeWire, MPRIS2 D-Bus, SQLite FTS5 caching, and swappable **Spotify Soloist** / **`librespot`** playback backends.

> **Disclaimer**: Sppoti is an independent, unofficial open-source project and is not affiliated with, endorsed by, or sponsored by Spotify AB.

For a full technical breakdown with diagrams, see [docs/architecture.md](docs/architecture.md).

## Prerequisites

- **Build tools**: C++23 compiler (GCC/Clang), CMake ≥ 3.24, Ninja, `pkg-config`, Rust (`cargo`)
- **Libraries**: Qt 6 (`Core`, `Gui`, `Widgets`, `DBus`), `libpipewire-0.3`, `sqlite3`, `libpng`, `libjpeg`, `openssl`, `libsecret-1`, `libcurl`, `nlohmann_json`
- **Runtime**: Spotify Premium account, PipeWire, a Secret Service keyring (e.g. GNOME Keyring / KWallet), optionally [Spotify Soloist](https://developer.spotify.com/) (`soloist` binary) for official lossless playback, and optionally a session D-Bus for MPRIS2

## Build & Run

```bash
cmake --preset dev
cmake --build --preset dev
./build/dev/src/app/sppoti
```

Release build (optionally pass `-DSPPOTI_ENABLE_LIBRESPOT=OFF` for a leaner Soloist-only binary without Rust `librespot`):

```bash
cmake -B build/release -G Ninja -DCMAKE_BUILD_TYPE=Release -DSPPOTI_ENABLE_LIBRESPOT=OFF
cmake --build build/release
./build/release/src/app/sppoti
```

## Spotify Setup

1. Create an app in the [Spotify Developer Dashboard](https://developer.spotify.com/dashboard) and add Redirect URI:
   ```text
   http://127.0.0.1:43821/callback
   ```
2. Configure your credentials in `$XDG_CONFIG_HOME/sppoti/config.toml` (default `~/.config/sppoti/config.toml`) or via environment variables:
   ```toml
   client_id = "your_spotify_client_id"
   soloist_api_key = "your_soloist_api_key"   # optional, enables Soloist auto-launch
   ```
3. Launch `./build/dev/src/app/sppoti` and complete the browser OAuth flow. Tokens are stored in your system keyring via `libsecret`.

## Playback Backends (`soloist` / `librespot`)

- **Spotify Soloist (recommended)**: Official headless Linux playback daemon with PipeWire & lossless support. Download the `soloist` binary and generate a Soloist API key directly from the [Spotify Developer Dashboard](https://developer.spotify.com/dashboard) (Sppoti does not bundle or redistribute `soloist`). When `soloist_api_key` (or `SOLOIST_API_KEY`) is configured, Sppoti auto-launches `soloist --ws 127.0.0.1:9090` on startup and shuts it down cleanly on exit. To handle Soloist's 90-day build TTL automatically, Sppoti checks the build timestamp via `soloist --version`, refreshes into `~/.local/share/sppoti/bin/soloist` from Spotify's official CDN (`soloist-builds.spotifycdn.com`) when the active build is ≥ 75 days old or exits with code `10`, and automatically prefers the newer binary over `/usr/local/bin/soloist` (unless `SPPOTI_SOLOIST_BIN` is explicitly set). If `soloist` is already running, Sppoti attaches to it automatically (via `SPPOTI_SOLOIST_WS` or `~/.local/share/soloist/ws.{addr,port}`).
- **`librespot` (built-in fallback)**: Used automatically when no Soloist config is set, or forced via `SPPOTI_BACKEND=librespot`.

### Environment Variables

| Variable | Purpose |
| --- | --- |
| `SPPOTI_CLIENT_ID` | Spotify Web API Client ID (overrides `config.toml`) |
| `SOLOIST_API_KEY` | Spotify Soloist API key (overrides `config.toml`) |
| `SPPOTI_BACKEND` | Force `soloist` or `librespot` |
| `SPPOTI_SOLOIST_WS` | Explicit Soloist WebSocket endpoint (e.g. `127.0.0.1:9090`) |
| `SPPOTI_SOLOIST_BIN` | Custom path to `soloist` binary |
| `RUST_LOG` | Optional `librespot` log filter (default `librespot=warn`) |

## Usage & Shortcuts

- **Playlist caching**: Playlists and tracks are cached in SQLite (`library.db`) and skipped on subsequent clicks when Spotify's `snapshot_id` is unchanged.
- **Controls**: Click-and-drag seek and volume sliders, debounced search (350 ms), dynamic album-art accent tinting, and MPRIS2 D-Bus (`org.mpris.MediaPlayer2.sppoti`) for desktop media keys and `playerctl`.

| Shortcut | Action |
| --- | --- |
| `Space` | Play / Pause |
| `Left` / `Right` | Seek −5s / +5s |
| `Ctrl+Left` / `Ctrl+Right` | Previous / Next track |
| `M` | Mute / Unmute |
| `Ctrl+K` | Open & focus Search |
| `Ctrl+Q` | Quit |

## Data & Cache Locations

- **Config**: `$XDG_CONFIG_HOME/sppoti/config.toml` (`~/.config/sppoti/config.toml`)
- **Library DB**: `$XDG_DATA_HOME/sppoti/library.db` (`~/.local/share/sppoti/library.db`)
- **Cache (album art & librespot)**: `$XDG_CACHE_HOME/sppoti/` (`~/.cache/sppoti/`)

## Tests

```bash
QT_QPA_PLATFORM=offscreen dbus-run-session -- ctest --preset dev --output-on-failure
```

## Benchmarks

Release microbenchmarks live in `benchmarks/` and are off unless you configure the `bench` preset. Google Benchmark links only into `sppoti_bench` and `sppoti_bench_qt`. `ctest --preset dev` excludes the `benchmark` label.

```bash
cmake --preset bench
cmake --build --preset bench
./build/bench/benchmarks/sppoti_bench --benchmark_min_time=0.05s
QT_QPA_PLATFORM=offscreen ./build/bench/benchmarks/sppoti_bench_qt --benchmark_min_time=0.05s --benchmark_filter=-resources
QT_QPA_PLATFORM=xcb ./build/bench/benchmarks/sppoti_bench_qt --benchmark_filter=resources
```

`ctest --preset bench` runs both binaries with a 0.05 s minimum time. The Qt test forces the offscreen platform.

Benches use local fixtures: SQLite on a temp directory, in-memory playlist JSON, a mock Soloist socket on localhost, and `AudioEngine::render_frames` off the PipeWire thread. A failing secret store keeps `AppService` from starting a library sync.

Sampled on 29 Nov 2026. Release, 16 threads at about 4.55 GHz, 16 MB L3, CPU frequency scaling on, `--benchmark_min_time=0.05s`. Smoke sample. The 1024-frame ring and render rows moved by about 10× between passes under scaling (a quieter pass was ~0.3 µs for 1024 pushes).

### Core

| Bench | Size | CPU time |
| --- | --- | --- |
| Ring push/pop | 64 / 256 / 1024 frames | 25 ns / 66 ns / 3.0 µs |
| `render_frames` (volume 0.5, push then pull) | 64 / 256 / 1024 frames | 48 ns / 134 ns / 3.4 µs |
| Open DB and read home rows | 50 / 500 | 0.90 ms / 2.3 ms |
| Load one playlist | 50 / 500 / 5000 tracks | 0.082 ms / 0.63 ms / 6.9 ms |
| FTS word `silver` | 1k / 10k / 50k tracks | 0.85 ms / 4.7 ms / 27 ms |
| `LIKE` prefix `si` | 1k / 10k / 50k tracks | 0.15–0.16 ms |
| Upsert tracks | 500 / 5000 | 20 ms / 209 ms |
| Replace playlist tracks | 500 / 5000 | 19 ms / 208 ms |
| Parse LRC | 8 / 500 lines | 0.86 µs / 59 µs |
| Load lyrics | hit / missing | 13 µs / 7.8 µs |
| Accent color, solid 256² | PNG / JPEG | 0.54 ms / 0.16 ms |
| Image cache hit | memory / disk | 24 µs (34 µs wall) / 10 µs (96 µs wall) |
| `play` | 500 / 5000 queue | 0.20 ms / 1.76 ms |
| Shuffle toggle | 500 / 5000 queue | 0.13 ms / 1.36 ms |
| Advance | 500 / 5000 queue | 66 µs / 0.71 ms |
| `AppService` construct | 50 / 500 home rows | 1.3 ms (1.6 ms wall) / 3.0 ms (3.6 ms wall) |
| `snapshot_shared` | 500 playlists + 5000 liked | 0.85 ms |
| Parse playlist-page JSON | 50 / 100 tracks | 0.40 ms / 0.68 ms |
| Soloist command round trip | localhost mock socket | 31 µs (106 µs wall) |

At 50k tracks the trigram word query is 27 ms and the 2-character `LIKE` path stays at 0.16 ms. Opening a library of 500 home rows is 2.3 ms. Copying a snapshot of 5000 liked tracks is 0.85 ms. One masked WebSocket command on localhost is 106 µs wall.

### Qt widgets

Same machine and minimum time, `QT_QPA_PLATFORM=offscreen`.

| Bench | CPU time |
| --- | --- |
| Track filter, 5000 rows (`silver` / no match) | 1.43 ms |
| Lyrics relayout + hit test, 200 lines | 0.96 ms |
| Lyrics relayout + hit test, 2000 lines | 10.5 ms |
| Rounded-pixmap cache hit | 1.80 µs |
| `TrackListModel::setTracks`, 5000 rows (copy + reset) | 0.87 ms |

### Process resources

`resources/main_window` on `xcb`. Window 1200×800. Library seeded with 200 playlists and 200 liked tracks. Playback backend is a silent stub, so the process has no Soloist child, no `librespot`, and no PipeWire stream.

| | |
| --- | --- |
| RSS | 66 MB |
| Peak RSS (`VmHWM`) | 76 MB |
| CPU | 140% of one core across 0.41 s of filter edits and repaints |
| GPU client | no `/dev/dri` fd, DRM engine time 0 |
| GPU device busy | 20% for the whole card, shared with the desktop |

Widgets paint with `QPainter`. A full session with playback daemons and decoded album art sits nearer 90–100 MB RSS.
