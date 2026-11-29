#include <unistd.h>

#include <QApplication>
#include <QCoreApplication>
#include <QEvent>
#include <QEventLoop>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPixmapCache>
#include <QPointer>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <utility>

#include "app/models/art_image_loader.hpp"
#include "app/models/library_bridge.hpp"
#include "app/models/player_bridge.hpp"
#include "app/models/track_list_model.hpp"
#include "app/ui/lyrics_view.hpp"
#include "app/ui/main_window.hpp"
#include "app/ui/track_table_view.hpp"
#include "core/api/http_client.hpp"
#include "core/audio/playback_backend.hpp"
#include "core/auth/secret_store.hpp"
#include "core/cache/image_cache.hpp"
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

void ensure_qt() {
    static QApplication* app = nullptr;
    if (app) return;
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QPA_PLATFORMTHEME", "generic");
    QPixmapCache::setCacheLimit(16384);
    static int argc = 1;
    static char name[] = "sppoti_bench_qt";
    static char* argv[] = {name, nullptr};
    app = new QApplication(argc, argv);
}

std::shared_ptr<core::AppService> make_service(const std::filesystem::path& db_path,
                                               const std::filesystem::path& cache_dir) {
    core::AppServiceDeps deps;
    deps.db_path = db_path;
    deps.cache_dir = cache_dir;
    deps.http_client = std::make_shared<FailHttp>();
    deps.secret_store = std::make_shared<EmptyStore>();
    deps.playback_backend = std::make_unique<SilentBackend>();
    return std::make_shared<core::AppService>(std::move(deps));
}

void BM_TrackFilter(benchmark::State& state) {
    ensure_qt();
    constexpr size_t kRows = 5000;
    TempDir dir("qt-filter");
    const auto db_path = dir.path / "library.db";
    {
        auto opened = core::LibraryDb::open(db_path);
        if (failed(state, opened, "filter seed open")) return;
        if (failed(state, opened->upsert_tracks(make_tracks(kRows)), "filter seed")) return;
    }
    auto service = make_service(db_path, dir.path / "cache");
    app::LibraryBridge library(service);
    app::TrackTableView view(&library, nullptr, nullptr);
    view.resize(1000, 700);
    view.show();
    QCoreApplication::processEvents();
    auto* edit = view.findChild<QLineEdit*>(QStringLiteral("trackFilterInput"));
    auto* model = view.trackListView() ? view.trackListView()->model() : nullptr;
    if (!edit || !model || model->rowCount() != static_cast<int>(kRows)) {
        state.SkipWithError("filter view");
        return;
    }
    bool narrow = false;
    for (auto _ : state) {
        narrow = !narrow;
        edit->setText(narrow ? QStringLiteral("silver") : QStringLiteral("nomatchqq"));
        benchmark::DoNotOptimize(model->rowCount());
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()) * static_cast<int64_t>(kRows));
}
BENCHMARK(BM_TrackFilter)->Name("qt/track_filter");

void BM_Lyrics(benchmark::State& state) {
    ensure_qt();
    const size_t lines = static_cast<size_t>(state.range(0));
    TempDir dir("qt-lyrics-" + std::to_string(lines));
    const auto db_path = dir.path / "library.db";
    const auto track = make_track(0);
    {
        auto opened = core::LibraryDb::open(db_path);
        if (failed(state, opened, "lyrics seed open")) return;
        core::Lyrics lyrics;
        lyrics.track_id = track.id;
        lyrics.synced_lrc = make_lrc(lines);
        lyrics.plain = "silver";
        if (failed(state, opened->save_lyrics(lyrics), "lyrics seed")) return;
    }
    auto service = make_service(db_path, dir.path / "cache");
    auto player = std::make_unique<app::PlayerBridge>(service);
    app::LyricsView view(player.get());
    view.resize(900, 700);
    view.show();
    service->playTrack(track.uri, {track}, 0);
    service->fetchLyricsForCurrentTrack();
    QCoreApplication::processEvents();
    if (view.lineCount() != lines) {
        state.SkipWithError("lyrics lines");
        return;
    }
    bool wide = false;
    int y = 120;
    for (auto _ : state) {
        wide = !wide;
        view.resize(wide ? 960 : 880, 700);
        y += 37;
        if (y > 640) y = 120;
        const QPointF at(120, y);
        QMouseEvent move(QEvent::MouseMove, at, at, Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(view.viewport(), &move);
        benchmark::DoNotOptimize(view.lineCount());
        benchmark::DoNotOptimize(view.activeLineIndex());
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()) * state.range(0));
}
BENCHMARK(BM_Lyrics)->Name("qt/lyrics_relayout_hit")->Arg(200)->Arg(2000);

void BM_RoundedPixmapHit(benchmark::State& state) {
    ensure_qt();
    TempDir dir("qt-art");
    const auto png = make_solid_png(160, 160, 210, 45, 70);
    if (png.empty()) {
        state.SkipWithError("png fixture");
        return;
    }
    auto cache = std::make_shared<core::ImageCache>(
        dir.path, [png](std::string_view) -> std::expected<std::vector<uint8_t>, core::AppError> {
            return png;
        });
    app::ArtImageLoader loader(cache);
    const QString url = QStringLiteral("https://img.test/cover.png");
    const QSize size(160, 160);
    loader.requestImage(url, size);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (loader.cachedPixmap(url, size).isNull() && std::chrono::steady_clock::now() < deadline) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    const QColor bg(20, 20, 20);
    auto primed = loader.cachedRoundedPixmap(url, size, 4, bg);
    if (primed.isNull() || !loader.hasCachedRoundedPixmap(url, size, 4)) {
        state.SkipWithError("rounded pixmap prime");
        return;
    }
    for (auto _ : state) {
        auto hit = loader.cachedRoundedPixmap(url, size, 4, bg);
        benchmark::DoNotOptimize(hit.isNull());
        benchmark::DoNotOptimize(loader.hasCachedRoundedPixmap(url, size, 4));
    }
}
BENCHMARK(BM_RoundedPixmapHit)->Name("qt/rounded_pixmap_hit");

void BM_SetTracks(benchmark::State& state) {
    ensure_qt();
    constexpr size_t kRows = 5000;
    app::TrackListModel model;
    auto tracks = make_tracks(kRows);
    bool mark = false;
    for (auto _ : state) {
        mark = !mark;
        tracks[0].title = mark ? "silver mark" : "silver";
        model.setTracks(tracks);
        benchmark::DoNotOptimize(model.rowCount());
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()) * static_cast<int64_t>(kRows));
}
BENCHMARK(BM_SetTracks)->Name("qt/set_tracks");

struct ProcUse {
    long rss_kb{0};
    long hwm_kb{0};
    unsigned long utime{0};
    unsigned long stime{0};
};

ProcUse read_proc() {
    ProcUse use;
    std::ifstream status("/proc/self/status");
    std::string status_line;
    while (std::getline(status, status_line)) {
        if (status_line.starts_with("VmRSS:"))
            use.rss_kb = std::strtol(status_line.c_str() + 6, nullptr, 10);
        else if (status_line.starts_with("VmHWM:"))
            use.hwm_kb = std::strtol(status_line.c_str() + 6, nullptr, 10);
    }
    std::ifstream stat("/proc/self/stat");
    std::string line;
    std::getline(stat, line);
    const auto end = line.rfind(')');
    if (end == std::string::npos) return use;
    std::istringstream rest(line.substr(end + 2));
    std::string skip;
    for (int i = 0; i < 11; ++i) rest >> skip;
    rest >> use.utime >> use.stime;
    return use;
}

struct GpuUse {
    bool client{false};
    uint64_t engine_ns{0};
    int system_busy_pct{-1};
};

GpuUse read_gpu() {
    GpuUse gpu;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator("/proc/self/fd", ec)) {
        auto target = std::filesystem::read_symlink(entry.path(), ec);
        if (ec || target.string().find("/dev/dri/") == std::string::npos) {
            ec.clear();
            continue;
        }
        gpu.client = true;
        std::ifstream info("/proc/self/fdinfo/" + entry.path().filename().string());
        std::string line;
        while (std::getline(info, line)) {
            if (!line.starts_with("drm-engine-")) continue;
            const auto colon = line.find(':');
            if (colon == std::string::npos) continue;
            gpu.engine_ns += std::strtoull(line.c_str() + colon + 1, nullptr, 10);
        }
    }
    int busy = -1;
    for (const auto& entry : std::filesystem::directory_iterator("/sys/class/drm", ec)) {
        const auto name = entry.path().filename().string();
        if (name.rfind("card", 0) != 0 || name.find('-') != std::string::npos) continue;
        std::ifstream in(entry.path() / "device/gpu_busy_percent");
        int value = 0;
        if (in >> value) busy = std::max(busy, value);
    }
    gpu.system_busy_pct = busy;
    return gpu;
}

void BM_Resources(benchmark::State& state) {
    ensure_qt();
    TempDir dir("qt-resources");
    const auto db_path = dir.path / "library.db";
    {
        auto opened = core::LibraryDb::open(db_path);
        if (failed(state, opened, "resource seed open")) return;
        if (failed(state, seed_home(*opened, 200), "resource seed")) return;
    }
    auto service = make_service(db_path, dir.path / "cache");
    auto player = std::make_unique<app::PlayerBridge>(service);
    auto library = std::make_unique<app::LibraryBridge>(service);
    auto cache = service->image_cache();
    auto art = std::make_unique<app::ArtImageLoader>(cache);
    app::MainWindow window(player.get(), library.get(), art.get());
    window.resize(1200, 800);
    window.show();
    QCoreApplication::processEvents();

    const auto idle = read_proc();
    const auto gpu_before = read_gpu();
    const auto ticks = sysconf(_SC_CLK_TCK);
    const auto wall0 = std::chrono::steady_clock::now();
    auto* edit = window.findChild<QLineEdit*>(QStringLiteral("trackFilterInput"));
    bool narrow = false;
    while (std::chrono::steady_clock::now() - wall0 < std::chrono::milliseconds(400)) {
        narrow = !narrow;
        if (edit) edit->setText(narrow ? QStringLiteral("silver") : QStringLiteral("nomatchqq"));
        window.update();
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    }
    const auto wall1 = std::chrono::steady_clock::now();
    const auto busy = read_proc();
    const auto gpu_after = read_gpu();
    const double wall_s = std::chrono::duration<double>(wall1 - wall0).count();
    const double cpu_s =
        static_cast<double>((busy.utime + busy.stime) - (idle.utime + idle.stime)) /
        static_cast<double>(ticks > 0 ? ticks : 100);
    const double cpu_pct = wall_s > 0 ? 100.0 * cpu_s / wall_s : 0;
    const double engine_pct =
        wall_s > 0 ? 100.0 * static_cast<double>(gpu_after.engine_ns - gpu_before.engine_ns) /
                         (wall_s * 1e9)
                   : 0;
    const auto platform = QApplication::platformName().toUtf8();

    for (auto _ : state) {
        long rss = idle.rss_kb;
        benchmark::DoNotOptimize(rss);
    }
    state.counters["rss_mb"] = idle.rss_kb / 1024.0;
    state.counters["hwm_mb"] = busy.hwm_kb / 1024.0;
    state.counters["cpu_pct"] = cpu_pct;
    state.counters["gpu_client"] = gpu_after.client ? 1.0 : 0.0;
    state.counters["gpu_engine_pct"] = gpu_after.client ? engine_pct : 0.0;
    if (gpu_after.system_busy_pct >= 0)
        state.counters["system_gpu_busy_pct"] = gpu_after.system_busy_pct;
    state.SetLabel(platform.constData());

    std::cerr << "[resources] platform=" << QApplication::platformName().toStdString()
              << " rss=" << (idle.rss_kb / 1024.0) << "MB" << " hwm=" << (busy.hwm_kb / 1024.0)
              << "MB" << " cpu=" << cpu_pct << "% over " << wall_s << "s"
              << " gpu_client=" << (gpu_after.client ? "yes" : "no")
              << " gpu_engine=" << (gpu_after.client ? engine_pct : 0.0) << "%"
              << " system_gpu_busy=" << gpu_after.system_busy_pct << "%\n";
}
BENCHMARK(BM_Resources)->Name("resources/main_window")->Iterations(1);

}  // namespace
}  // namespace sppoti::bench
