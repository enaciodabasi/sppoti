#include <atomic>

#include "core/cache/image_cache.hpp"
#include "fixtures.hpp"

namespace sppoti::bench {
namespace {

constexpr std::string_view kUrl = "https://img.test/cover.png";

void BM_ImageMemHit(benchmark::State& state) {
    TempDir dir("img-mem");
    const auto png = make_solid_png(256, 256, 210, 45, 70);
    if (png.empty()) {
        state.SkipWithError("png fixture");
        return;
    }
    std::atomic<int> fetches{0};
    core::ImageCache cache(
        dir.path,
        [&](std::string_view) -> std::expected<std::vector<uint8_t>, core::AppError> {
            fetches.fetch_add(1, std::memory_order_relaxed);
            return png;
        },
        32ull * 1024 * 1024, 8ull * 1024 * 1024, 1);
    auto warm = cache.get_async(std::string(kUrl)).get();
    if (!warm) {
        state.SkipWithError("image warmup");
        return;
    }
    const int seeded = fetches.load(std::memory_order_relaxed);
    for (auto _ : state) {
        auto hit = cache.get_async(std::string(kUrl)).get();
        if (!hit) {
            state.SkipWithError("mem hit");
            return;
        }
        benchmark::DoNotOptimize(hit->bytes.size());
    }
    if (fetches.load(std::memory_order_relaxed) != seeded) state.SkipWithError("mem hit fetched");
}
BENCHMARK(BM_ImageMemHit)->Name("image_cache/mem_hit");

void BM_ImageDiskHit(benchmark::State& state) {
    TempDir dir("img-disk");
    const auto png = make_solid_png(256, 256, 210, 45, 70);
    if (png.empty()) {
        state.SkipWithError("png fixture");
        return;
    }
    std::atomic<int> fetches{0};
    auto fetch = [&](std::string_view) -> std::expected<std::vector<uint8_t>, core::AppError> {
        fetches.fetch_add(1, std::memory_order_relaxed);
        return png;
    };
    {
        core::ImageCache warm(dir.path, fetch, 32ull * 1024 * 1024, 1, 1);
        auto first = warm.get_async(std::string(kUrl)).get();
        if (!first) {
            state.SkipWithError("disk warmup");
            return;
        }
    }
    if (fetches.load(std::memory_order_relaxed) != 1) {
        state.SkipWithError("disk warmup fetched more than once");
        return;
    }
    core::ImageCache cache(dir.path, fetch, 32ull * 1024 * 1024, 1, 1);
    for (auto _ : state) {
        auto hit = cache.get_async(std::string(kUrl)).get();
        if (!hit) {
            state.SkipWithError("disk hit");
            return;
        }
        benchmark::DoNotOptimize(hit->bytes.size());
    }
    if (fetches.load(std::memory_order_relaxed) != 1) state.SkipWithError("disk hit fetched");
}
BENCHMARK(BM_ImageDiskHit)->Name("image_cache/disk_hit");

}  // namespace
}  // namespace sppoti::bench
