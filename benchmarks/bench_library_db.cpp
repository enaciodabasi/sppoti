#include "fixtures.hpp"

namespace sppoti::bench {
namespace {

void BM_StartupRead(benchmark::State& state) {
    const size_t n = static_cast<size_t>(state.range(0));
    TempDir dir("startup-" + std::to_string(n));
    const auto path = dir.path / "library.db";
    {
        auto opened = core::LibraryDb::open(path);
        if (failed(state, opened, "startup seed open")) return;
        if (failed(state, seed_home(*opened, n), "startup seed")) return;
    }
    for (auto _ : state) {
        auto opened = core::LibraryDb::open(path);
        if (failed(state, opened, "startup open")) return;
        auto playlists = opened->load_playlists();
        auto liked = opened->load_liked_tracks();
        auto recent = opened->load_recent_tracks(30);
        auto albums = opened->load_saved_albums();
        auto artists = opened->load_followed_artists();
        if (failed(state, playlists, "load_playlists")) return;
        if (failed(state, liked, "load_liked_tracks")) return;
        if (failed(state, recent, "load_recent_tracks")) return;
        if (failed(state, albums, "load_saved_albums")) return;
        if (failed(state, artists, "load_followed_artists")) return;
        benchmark::DoNotOptimize(playlists->size());
        benchmark::DoNotOptimize(liked->size());
        benchmark::DoNotOptimize(recent->size());
        benchmark::DoNotOptimize(albums->size());
        benchmark::DoNotOptimize(artists->size());
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()) * state.range(0));
}
BENCHMARK(BM_StartupRead)->Name("library_db/startup_read")->Arg(50)->Arg(500);

void BM_LoadPlaylist(benchmark::State& state) {
    const size_t n = static_cast<size_t>(state.range(0));
    TempDir dir("playlist-" + std::to_string(n));
    const auto path = dir.path / "library.db";
    auto tracks = make_tracks(n);
    {
        auto opened = core::LibraryDb::open(path);
        if (failed(state, opened, "playlist seed open")) return;
        if (failed(state, seed_playlist(*opened, "pl", tracks), "playlist seed")) return;
    }
    auto opened = core::LibraryDb::open(path);
    if (failed(state, opened, "playlist open")) return;
    for (auto _ : state) {
        auto loaded = opened->load_playlist_tracks("pl");
        if (failed(state, loaded, "load_playlist_tracks")) return;
        benchmark::DoNotOptimize(loaded->size());
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()) * state.range(0));
}
BENCHMARK(BM_LoadPlaylist)->Name("library_db/load_playlist")->Arg(50)->Arg(500)->Arg(5000);

void BM_Fts(benchmark::State& state) {
    const size_t n = static_cast<size_t>(state.range(0));
    const bool short_query = state.range(1) != 0;
    const char* query = short_query ? "si" : "silver";
    TempDir dir(std::string("fts-") + query + "-" + std::to_string(n));
    const auto path = dir.path / "library.db";
    {
        auto opened = core::LibraryDb::open(path);
        if (failed(state, opened, "fts seed open")) return;
        if (failed(state, opened->upsert_tracks(make_tracks(n)), "fts seed")) return;
    }
    auto opened = core::LibraryDb::open(path);
    if (failed(state, opened, "fts open")) return;
    auto probe = opened->search_tracks_fts(query, 100);
    if (failed(state, probe, "fts probe")) return;
    if (probe->empty()) {
        state.SkipWithError("fts probe matched nothing");
        return;
    }
    state.SetLabel(short_query ? "short" : "word");
    for (auto _ : state) {
        auto found = opened->search_tracks_fts(query, 100);
        if (failed(state, found, "search_tracks_fts")) return;
        benchmark::DoNotOptimize(found->size());
    }
}
BENCHMARK(BM_Fts)
    ->Name("library_db/search")
    ->Args({1000, 0})
    ->Args({10000, 0})
    ->Args({50000, 0})
    ->Args({1000, 1})
    ->Args({10000, 1})
    ->Args({50000, 1});

void BM_UpsertTracks(benchmark::State& state) {
    const size_t n = static_cast<size_t>(state.range(0));
    TempDir dir("upsert-" + std::to_string(n));
    auto opened = core::LibraryDb::open(dir.path / "library.db");
    if (failed(state, opened, "upsert open")) return;
    auto tracks = make_tracks(n);
    if (failed(state, opened->upsert_tracks(tracks), "upsert warmup")) return;
    for (auto _ : state) {
        if (failed(state, opened->upsert_tracks(tracks), "upsert_tracks")) return;
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()) * state.range(0));
}
BENCHMARK(BM_UpsertTracks)->Name("library_db/upsert_tracks")->Arg(500)->Arg(5000);

void BM_ReplacePlaylistTracks(benchmark::State& state) {
    const size_t n = static_cast<size_t>(state.range(0));
    TempDir dir("replace-" + std::to_string(n));
    auto opened = core::LibraryDb::open(dir.path / "library.db");
    if (failed(state, opened, "replace open")) return;
    auto tracks = make_tracks(n);
    if (failed(state, seed_playlist(*opened, "pl", tracks), "replace warmup")) return;
    for (auto _ : state) {
        if (failed(state, opened->replace_playlist_tracks("pl", tracks), "replace_playlist_tracks"))
            return;
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()) * state.range(0));
}
BENCHMARK(BM_ReplacePlaylistTracks)
    ->Name("library_db/replace_playlist_tracks")
    ->Arg(500)
    ->Arg(5000);

}  // namespace
}  // namespace sppoti::bench
