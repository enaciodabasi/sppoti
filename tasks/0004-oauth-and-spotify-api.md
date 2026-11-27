---
id: 0004
title: Implement OAuth PKCE auth, libsecret store, and Spotify Web API client
status: todo
tester: agy:gemini-3.8-flash-medium
writer: agy:gemini-3.8-flash-medium
reviewer: agy-pro
worktree: .wt/sppoti-0004
branch: task/0004-oauth-and-spotify-api
base: main
design: specs/sppoti-mvp/design.md
requirements: R2, R6, R7, R13
budget: files<=14, lines<=+1050
deps: none
---

## Goal
Implement Spotify OAuth 2.0 PKCE loopback authentication with `libsecret` persistence and a pure C++23 Spotify Web API client (`IHttpClient` + `CurlHttpClient`) supporting profile, paginated Liked Songs/playlists, search, single-flight 401 refresh, and 429 `Retry-After` backoff.

## Scope
- In: `src/core/auth/secret_store.hpp`, `src/core/auth/libsecret_store.cpp`, `src/core/auth/oauth_client.hpp`, `src/core/auth/oauth_client.cpp`, `src/core/api/http_client.hpp`, `src/core/api/curl_http_client.cpp`, `src/core/api/spotify_api.hpp`, `src/core/api/spotify_api.cpp`, `src/core/CMakeLists.txt`, `tests/core/oauth_test.cpp`, `tests/core/spotify_api_test.cpp`, `tests/CMakeLists.txt`
- Out: `crates/sp_bridge/` audio streaming (T5), `AppService` orchestration (T6), QML login screen (T8)
- Reuse: `src/core/types.hpp` (`AuthTokens`, `Track`, `Playlist`, `SearchResults`, `AppError`), system `libcurl`, `libsecret-1`, `nlohmann_json`

## Context
- Design spec: `specs/sppoti-mvp/design.md` (Requirements R2/R6/R7/R13, Interfaces #5, Data model, Error handling).
- Security-sensitive task (auth, keyring, HTTP parsing): never log access tokens or refresh tokens; bind loopback callback strictly to `127.0.0.1` (never `0.0.0.0`), validate `state` parameter to prevent CSRF, enforce a 180s timeout, and close the listening socket immediately after receiving the callback.
- Read `client_id` from `SPPOTI_CLIENT_ID` or `$XDG_CONFIG_HOME/sppoti/config.toml`; return a structured `AppError` if missing.
- Inject `IHttpClient` and `ISecretStore` so `oauth_test.cpp` and `spotify_api_test.cpp` test real loopback socket handling, PKCE S256 vectors, pagination, search parsing, single-flight 401 token refresh, 429 `Retry-After` handling, and network failures without live Spotify credentials.

## Acceptance criteria
- [ ] AC1 (R2): WHEN login is initiated THE SYSTEM SHALL generate a valid RFC 7636 S256 PKCE verifier/challenge and CSRF state, accept the `127.0.0.1` loopback `/callback`, exchange the code for tokens, persist them via `ISecretStore` (`LibsecretStore`), and refresh expired tokens silently.
- [ ] AC2 (R6): WHEN `SpotifyApi` fetches user profile, Liked Songs, or playlists THE SYSTEM SHALL paginate all pages into domain types, refresh tokens once (single-flight) on HTTP 401 and retry, and honor `Retry-After` (capped at 30s) on HTTP 429.
- [ ] AC3 (R7): WHEN `SpotifyApi::search` is called THE SYSTEM SHALL query Spotify Web API for tracks, albums, artists, and playlists and parse ranked results into `SearchResults`.
- [ ] AC4 (R13): IF `client_id` is missing, OAuth times out/fails state validation, or HTTP requests fail/return 401 after refresh THEN THE SYSTEM SHALL return a structured `AppError` with user-safe message, log diagnostics without secrets, and never crash or leak sockets.
- [ ] AC5 (R2): THE SYSTEM SHALL CONTINUE TO build and pass all existing core tests.
- Check command: `cmake --build --preset dev && ctest --preset dev --output-on-failure`

## Log

## Handoff
