#include <memory>
#include <utility>

#include "core/api/http_client.hpp"
#include "core/app_service.hpp"
#include "core/audio/playback_backend.hpp"
#include "core/auth/secret_store.hpp"
#include "fixtures.hpp"

namespace sppoti::bench {
namespace {

class FailHttp final : public core::IHttpClient {
public:
    std::expected<core::HttpResponse, core::AppError> send(const core::HttpRequest&) override {
        return std::unexpected(core::AppError{-1, "bench http", false});
    }
};

class EmptyStore final : public core::ISecretStore {
public:
    std::expected<void, core::AppError> store_tokens(const core::AuthTokens&) override {
        return {};
    }
    std::expected<core::AuthTokens, core::AppError> load_tokens() override {
        return std::unexpected(core::AppError{1, "no tokens", false});
    }
    std::expected<void, core::AppError> clear_tokens() override { return {}; }
};

class SilentBackend final : public core::IPlaybackBackend {
public:
    bool play(std::string_view, uint32_t) override { return true; }
    void pause() override {}
    void resume() override {}
    void stop() override {}
    void seek_ms(uint32_t) override {}
    void set_volume(float) override {}
    void set_muted(bool) override {}
    void set_on_track_ended(std::function<void()>) override {}
    void set_on_error(std::function<void(const core::AppError&)>) override {}
};

core::AppServiceDeps make_deps(const std::filesystem::path& db_path,
                               const std::filesystem::path& cache_dir) {
    core::AppServiceDeps deps;
    deps.db_path = db_path;
    deps.cache_dir = cache_dir;
    deps.http_client = std::make_shared<FailHttp>();
    deps.secret_store = std::make_shared<EmptyStore>();
    deps.playback_backend = std::make_unique<SilentBackend>();
    return deps;
}

void BM_Construct(benchmark::State& state) {
    const size_t n = static_cast<size_t>(state.range(0));
    TempDir dir("app-ctor-" + std::to_string(n));
    const auto db_path = dir.path / "library.db";
    {
        auto opened = core::LibraryDb::open(db_path);
        if (failed(state, opened, "app seed open")) return;
        if (failed(state, seed_home(*opened, n), "app seed")) return;
    }
    for (auto _ : state) {
        auto service = std::make_unique<core::AppService>(make_deps(db_path, dir.path / "cache"));
        benchmark::DoNotOptimize(service->snapshot().playlists.size());
        state.PauseTiming();
        service.reset();
        state.ResumeTiming();
    }
}
BENCHMARK(BM_Construct)->Name("app_service/construct")->Arg(50)->Arg(500);

void BM_SnapshotShared(benchmark::State& state) {
    TempDir dir("app-snap");
    const auto db_path = dir.path / "library.db";
    {
        auto opened = core::LibraryDb::open(db_path);
        if (failed(state, opened, "snapshot seed open")) return;
        std::vector<core::Playlist> playlists;
        playlists.reserve(500);
        for (size_t i = 0; i < 500; ++i) playlists.push_back(make_playlist(i, 10));
        if (failed(state, opened->upsert_playlists(playlists), "snapshot playlists")) return;
        if (failed(state, opened->upsert_tracks(make_tracks(5000)), "snapshot liked")) return;
        if (failed(state, seed_home(*opened, 30), "snapshot home")) return;
    }
    core::AppService service(make_deps(db_path, dir.path / "cache"));
    for (auto _ : state) {
        auto snap = service.snapshot_shared();
        benchmark::DoNotOptimize(snap->playlists.size());
        benchmark::DoNotOptimize(snap->active_tracks.size());
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()) *
                            static_cast<int64_t>(service.snapshot().active_tracks.size()));
}
BENCHMARK(BM_SnapshotShared)->Name("app_service/snapshot_shared");

}  // namespace
}  // namespace sppoti::bench
