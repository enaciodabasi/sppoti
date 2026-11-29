#include "core/api/lrclib_client.hpp"
#include "fixtures.hpp"

namespace sppoti::bench {
namespace {

void BM_ParseLrc(benchmark::State& state) {
    const auto lrc = make_lrc(static_cast<size_t>(state.range(0)));
    for (auto _ : state) {
        auto lines = core::LrclibClient::parse_lrc(lrc);
        benchmark::DoNotOptimize(lines.size());
        benchmark::DoNotOptimize(lines.front().time_ms);
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()) * state.range(0));
}
BENCHMARK(BM_ParseLrc)->Name("lyrics/parse_lrc")->Arg(8)->Arg(500);

void BM_LoadLyrics(benchmark::State& state) {
    const bool missing = state.range(0) != 0;
    TempDir dir(missing ? "lyrics-miss" : "lyrics-hit");
    auto opened = core::LibraryDb::open(dir.path / "library.db");
    if (failed(state, opened, "lyrics open")) return;
    core::Lyrics lyrics;
    lyrics.track_id = missing ? "missing" : "t0";
    lyrics.not_found = missing;
    if (!missing) {
        lyrics.synced_lrc = make_lrc(40);
        lyrics.synced = core::LrclibClient::parse_lrc(lyrics.synced_lrc);
        lyrics.plain = "silver line";
    }
    if (failed(state, opened->save_lyrics(lyrics), "save_lyrics")) return;
    state.SetLabel(missing ? "not_found" : "hit");
    for (auto _ : state) {
        auto loaded = opened->load_lyrics(lyrics.track_id);
        if (failed(state, loaded, "load_lyrics")) return;
        benchmark::DoNotOptimize(loaded->has_value());
        if (*loaded) benchmark::DoNotOptimize((*loaded)->not_found);
    }
}
BENCHMARK(BM_LoadLyrics)->Name("library_db/load_lyrics")->Arg(0)->Arg(1);

}  // namespace
}  // namespace sppoti::bench
