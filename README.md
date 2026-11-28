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
