#include "core/cache/accent_color.hpp"
#include "fixtures.hpp"

namespace sppoti::bench {
namespace {

void BM_AccentPng(benchmark::State& state) {
    const auto png = make_solid_png(256, 256, 220, 40, 60);
    if (png.empty()) {
        state.SkipWithError("png fixture");
        return;
    }
    for (auto _ : state) {
        auto color = core::extract_accent_color(png);
        benchmark::DoNotOptimize(color);
    }
}
BENCHMARK(BM_AccentPng)->Name("accent/png");

void BM_AccentJpeg(benchmark::State& state) {
    const auto jpeg = make_solid_jpeg(256, 256, 35, 215, 55);
    if (jpeg.empty()) {
        state.SkipWithError("jpeg fixture");
        return;
    }
    for (auto _ : state) {
        auto color = core::extract_accent_color(jpeg);
        benchmark::DoNotOptimize(color);
    }
}
BENCHMARK(BM_AccentJpeg)->Name("accent/jpeg");

}  // namespace
}  // namespace sppoti::bench
