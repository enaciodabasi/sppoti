#include "core/playback/playback_controller.hpp"
#include "fixtures.hpp"

namespace sppoti::bench {
namespace {

void BM_Play(benchmark::State& state) {
    const auto tracks = make_tracks(static_cast<size_t>(state.range(0)));
    core::PlaybackController controller;
    for (auto _ : state) {
        controller.play(tracks, 0);
        benchmark::DoNotOptimize(controller.playback_state().status);
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()) * state.range(0));
}
BENCHMARK(BM_Play)->Name("playback/play")->Arg(500)->Arg(5000);

void BM_Shuffle(benchmark::State& state) {
    const auto tracks = make_tracks(static_cast<size_t>(state.range(0)));
    core::PlaybackController controller;
    controller.play(tracks, 0);
    bool enabled = false;
    for (auto _ : state) {
        enabled = !enabled;
        controller.set_shuffle(enabled);
        benchmark::DoNotOptimize(enabled);
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()) * state.range(0));
}
BENCHMARK(BM_Shuffle)->Name("playback/shuffle")->Arg(500)->Arg(5000);

void BM_Advance(benchmark::State& state) {
    const size_t n = static_cast<size_t>(state.range(0));
    const auto tracks = make_tracks(n);
    core::PlaybackController controller;
    controller.play(tracks, 0);
    size_t step = 0;
    for (auto _ : state) {
        if (step + 1 >= n) {
            state.PauseTiming();
            controller.play(tracks, 0);
            step = 0;
            state.ResumeTiming();
        }
        controller.next();
        ++step;
        benchmark::DoNotOptimize(step);
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()));
}
BENCHMARK(BM_Advance)->Name("playback/advance")->Arg(500)->Arg(5000);

}  // namespace
}  // namespace sppoti::bench
