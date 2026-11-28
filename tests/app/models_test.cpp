#include <gtest/gtest.h>

#include <QBuffer>
#include <QColor>
#include <QCoreApplication>
#include <QEventLoop>
#include <QGuiApplication>
#include <QImage>
#include <QQuickAsyncImageProvider>
#include <QQuickImageResponse>
#include <QQuickTextureFactory>
#include <QSignalSpy>
#include <QTest>
#include <QThread>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <regex>
#include <string>
#include <vector>

#include "app/models/art_image_provider.hpp"
#include "app/models/library_bridge.hpp"
#include "app/models/player_bridge.hpp"
#include "app/models/queue_list_model.hpp"
#include "app/models/track_list_model.hpp"
#include "core/app_service.hpp"
#include "core/audio/audio_output.hpp"
#include "core/audio/pcm_source.hpp"
#include "core/auth/secret_store.hpp"
#include "core/cache/image_cache.hpp"
#include "core/types.hpp"

namespace sppoti::app::test {

namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {

class FakeSecretStore : public sppoti::core::ISecretStore {
public:
    std::expected<void, sppoti::core::AppError> store_tokens(
        const sppoti::core::AuthTokens& tokens) override {
        tokens_ = tokens;
        return {};
    }

    std::expected<sppoti::core::AuthTokens, sppoti::core::AppError> load_tokens() override {
        if (!tokens_) {
            return std::unexpected(sppoti::core::AppError{-1, "No tokens stored", false});
        }
        return *tokens_;
    }

    std::expected<void, sppoti::core::AppError> clear_tokens() override {
        tokens_.reset();
        return {};
    }

private:
    std::optional<sppoti::core::AuthTokens> tokens_;
};

class FakeHttpClient : public sppoti::core::IHttpClient {
public:
    using Handler = std::function<std::expected<sppoti::core::HttpResponse, sppoti::core::AppError>(
        const sppoti::core::HttpRequest&)>;
    explicit FakeHttpClient(Handler handler = nullptr) : handler_(std::move(handler)) {}

    std::expected<sppoti::core::HttpResponse, sppoti::core::AppError> send(
        const sppoti::core::HttpRequest& req) override {
        if (handler_) return handler_(req);
        return sppoti::core::HttpResponse{200, {}, "{}"};
    }

private:
    Handler handler_;
};

std::vector<sppoti::core::Track> make_tracks(size_t count, const std::string& prefix = "tr") {
    std::vector<sppoti::core::Track> tracks(count);
    for (size_t i = 0; i < count; ++i) {
        const std::string id = prefix + "_" + std::to_string(i);
        tracks[i].id = id;
        tracks[i].uri = "spotify:track:" + id;
        tracks[i].title = "Track " + id;
        tracks[i].artist = "Artist " + std::to_string(i % 10);
        tracks[i].album = "Album " + std::to_string(i % 5);
        tracks[i].art_url = "https://example.com/art/" + id + ".png";
        tracks[i].duration_ms = 180000 + static_cast<uint32_t>(i * 500);
    }
    return tracks;
}

std::vector<uint8_t> make_test_png(const QColor& color, int width = 16, int height = 16) {
    QImage img(width, height, QImage::Format_ARGB32);
    img.fill(color);
    QByteArray ba;
    QBuffer buf(&ba);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    return std::vector<uint8_t>(ba.begin(), ba.end());
}

}  // namespace

// -----------------------------------------------------------------------------
// AC1 (R9): ArtImageProvider async fetching and decoding without blocking GUI thread
// -----------------------------------------------------------------------------

TEST(ModelsTest, AC1_ArtImageProvider_FetchesAndDecodesArtworkAsynchronously) {
    const fs::path cache_dir = fs::temp_directory_path() / "sppoti_test_art_provider";
    fs::remove_all(cache_dir);
    fs::create_directories(cache_dir);

    const auto png_bytes = make_test_png(QColor(220, 40, 60), 32, 32);

    auto fetch_fn = [png_bytes](std::string_view)
        -> std::expected<std::vector<uint8_t>, sppoti::core::AppError> { return png_bytes; };

    auto image_cache = std::make_shared<sppoti::core::ImageCache>(cache_dir, fetch_fn);
    ArtImageProvider provider(image_cache);

    QQuickImageResponse* response = provider.requestImageResponse("test_art_key", QSize(32, 32));
    ASSERT_NE(response, nullptr);

    QSignalSpy finishedSpy(response, &QQuickImageResponse::finished);

    const bool finished = finishedSpy.wait(3000);
    EXPECT_TRUE(finished);
    EXPECT_EQ(finishedSpy.count(), 1);

    std::unique_ptr<QQuickTextureFactory> textureFactory(response->textureFactory());
    EXPECT_NE(textureFactory, nullptr);
    if (textureFactory) {
        const QImage decoded = textureFactory->image();
        EXPECT_FALSE(decoded.isNull());
        EXPECT_EQ(decoded.size(), QSize(32, 32));
    }

    response->deleteLater();
    QCoreApplication::processEvents();

    std::error_code ec;
    fs::remove_all(cache_dir, ec);
}

TEST(ModelsTest, AC1_ArtImageProvider_ErrorHandlingDoesNotCrashOrBlock) {
    const fs::path cache_dir = fs::temp_directory_path() / "sppoti_test_art_err";
    fs::remove_all(cache_dir);
    fs::create_directories(cache_dir);

    auto fetch_err =
        [](std::string_view) -> std::expected<std::vector<uint8_t>, sppoti::core::AppError> {
        return std::unexpected(sppoti::core::AppError{404, "Art Not Found", false});
    };

    auto image_cache = std::make_shared<sppoti::core::ImageCache>(cache_dir, fetch_err);
    ArtImageProvider provider(image_cache);

    QQuickImageResponse* response = provider.requestImageResponse("invalid_key", QSize(32, 32));
    ASSERT_NE(response, nullptr);

    QSignalSpy finishedSpy(response, &QQuickImageResponse::finished);
    const bool finished = finishedSpy.wait(2000);
    EXPECT_TRUE(finished);
    EXPECT_EQ(finishedSpy.count(), 1);

    response->deleteLater();
    QCoreApplication::processEvents();

    std::error_code ec;
    fs::remove_all(cache_dir, ec);
}

// -----------------------------------------------------------------------------
// AC2 (R10): TrackListModel & QueueListModel virtualization and role support
// -----------------------------------------------------------------------------

TEST(ModelsTest, AC2_TrackListModel_Supports10000RowsAndRoles) {
    TrackListModel model;

    const auto roleNames = model.roleNames();
    EXPECT_TRUE(roleNames.values().contains("trackId"));
    EXPECT_TRUE(roleNames.values().contains("uri"));
    EXPECT_TRUE(roleNames.values().contains("title"));
    EXPECT_TRUE(roleNames.values().contains("artist"));
    EXPECT_TRUE(roleNames.values().contains("album"));
    EXPECT_TRUE(roleNames.values().contains("durationMs"));
    EXPECT_TRUE(roleNames.values().contains("artUrl"));
    EXPECT_TRUE(roleNames.values().contains("isPlaying"));

    constexpr size_t kLargeCount = 10005;
    const auto sample_tracks = make_tracks(kLargeCount, "perf");

    model.setTracks(sample_tracks, sample_tracks[42].uri);
    EXPECT_EQ(model.rowCount(), static_cast<int>(kLargeCount));

    int trackIdRole = -1;
    int titleRole = -1;
    int isPlayingRole = -1;
    for (auto it = roleNames.begin(); it != roleNames.end(); ++it) {
        if (it.value() == "trackId")
            trackIdRole = it.key();
        else if (it.value() == "title")
            titleRole = it.key();
        else if (it.value() == "isPlaying")
            isPlayingRole = it.key();
    }
    ASSERT_NE(trackIdRole, -1);
    ASSERT_NE(titleRole, -1);
    ASSERT_NE(isPlayingRole, -1);

    const QModelIndex firstIndex = model.index(0, 0);
    EXPECT_EQ(model.data(firstIndex, trackIdRole).toString().toStdString(), "perf_0");
    EXPECT_EQ(model.data(firstIndex, titleRole).toString().toStdString(), "Track perf_0");
    EXPECT_FALSE(model.data(firstIndex, isPlayingRole).toBool());

    const QModelIndex playingIndex = model.index(42, 0);
    EXPECT_TRUE(model.data(playingIndex, isPlayingRole).toBool());

    const QModelIndex lastIndex = model.index(static_cast<int>(kLargeCount - 1), 0);
    EXPECT_EQ(model.data(lastIndex, trackIdRole).toString().toStdString(), "perf_10004");
    EXPECT_FALSE(model.data(lastIndex, isPlayingRole).toBool());
}

TEST(ModelsTest, AC2_QueueListModel_PopulatesQueueAndRoles) {
    QueueListModel model;

    const auto roleNames = model.roleNames();
    EXPECT_TRUE(roleNames.values().contains("title"));
    EXPECT_TRUE(roleNames.values().contains("artist"));

    sppoti::core::QueueState queue;
    queue.items = make_tracks(3, "user_q");
    queue.current_index = 0;

    model.setQueue(queue);
    EXPECT_GE(model.rowCount(), 3);
}

// -----------------------------------------------------------------------------
// AC2 (R10): PlayerBridge & LibraryBridge thread marshaling onto Qt main thread
// -----------------------------------------------------------------------------

TEST(ModelsTest, AC2_PlayerBridge_MarshalsBackgroundSnapshotsToQtMainThread) {
    const fs::path test_dir = fs::temp_directory_path() / "sppoti_test_pb_marshal";
    fs::remove_all(test_dir);
    fs::create_directories(test_dir);

    sppoti::core::AppServiceDeps deps{
        .db_path = test_dir / "library.db",
        .cache_dir = test_dir / "cache",
        .http_client = std::make_shared<FakeHttpClient>(),
        .secret_store = std::make_shared<FakeSecretStore>(),
        .audio_output = std::make_unique<sppoti::core::NullAudioOutput>(),
        .pcm_source = std::make_unique<sppoti::core::SyntheticPcmSource>(),
    };

    auto app_service = std::make_shared<sppoti::core::AppService>(std::move(deps));
    PlayerBridge player_bridge(app_service);

    QSignalSpy playingSpy(&player_bridge, &PlayerBridge::playingChanged);
    QSignalSpy volumeSpy(&player_bridge, &PlayerBridge::volumeChanged);

    player_bridge.setVolume(0.75f);

    const auto deadline = std::chrono::steady_clock::now() + 2000ms;
    while (std::chrono::steady_clock::now() < deadline && volumeSpy.isEmpty()) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        std::this_thread::sleep_for(10ms);
    }

    EXPECT_FALSE(volumeSpy.isEmpty());
    EXPECT_NEAR(player_bridge.property("volume").toFloat(), 0.75f, 0.05f);

    std::error_code ec;
    fs::remove_all(test_dir, ec);
}

TEST(ModelsTest, AC2_LibraryBridge_MarshalsBackgroundSnapshotsAndEmitsSignals) {
    const fs::path test_dir = fs::temp_directory_path() / "sppoti_test_lb_marshal";
    fs::remove_all(test_dir);
    fs::create_directories(test_dir);

    auto secret_store = std::make_shared<FakeSecretStore>();
    secret_store->store_tokens(sppoti::core::AuthTokens{"tok", "ref", "scope", 9999999999});

    sppoti::core::AppServiceDeps deps{
        .db_path = test_dir / "library.db",
        .cache_dir = test_dir / "cache",
        .http_client = std::make_shared<FakeHttpClient>(),
        .secret_store = secret_store,
        .audio_output = std::make_unique<sppoti::core::NullAudioOutput>(),
        .pcm_source = std::make_unique<sppoti::core::SyntheticPcmSource>(),
    };

    auto app_service = std::make_shared<sppoti::core::AppService>(std::move(deps));
    LibraryBridge library_bridge(app_service);

    EXPECT_NE(library_bridge.property("activeTracksModel").value<QObject*>(), nullptr);
    EXPECT_NE(library_bridge.property("queueModel").value<QObject*>(), nullptr);

    QSignalSpy authSpy(&library_bridge, &LibraryBridge::authenticatedChanged);

    EXPECT_TRUE(library_bridge.property("authenticated").toBool());

    library_bridge.logout();

    const auto deadline = std::chrono::steady_clock::now() + 2000ms;
    while (std::chrono::steady_clock::now() < deadline && authSpy.isEmpty()) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        std::this_thread::sleep_for(10ms);
    }

    EXPECT_GE(authSpy.count(), 1);
    EXPECT_FALSE(library_bridge.property("authenticated").toBool());

    std::error_code ec;
    fs::remove_all(test_dir, ec);
}

TEST(ModelsTest, AC2_Bridges_UnsubscribeCleanlyOnDestruction) {
    const fs::path test_dir = fs::temp_directory_path() / "sppoti_test_unsub";
    fs::remove_all(test_dir);
    fs::create_directories(test_dir);

    sppoti::core::AppServiceDeps deps{
        .db_path = test_dir / "library.db",
        .cache_dir = test_dir / "cache",
        .http_client = std::make_shared<FakeHttpClient>(),
        .secret_store = std::make_shared<FakeSecretStore>(),
        .audio_output = std::make_unique<sppoti::core::NullAudioOutput>(),
        .pcm_source = std::make_unique<sppoti::core::SyntheticPcmSource>(),
    };

    auto app_service = std::make_shared<sppoti::core::AppService>(std::move(deps));

    {
        PlayerBridge pb(app_service);
        LibraryBridge lb(app_service);
    }

    app_service->setVolume(0.5f);
    app_service->togglePlayPause();
    std::this_thread::sleep_for(50ms);

    std::error_code ec;
    fs::remove_all(test_dir, ec);
}

// -----------------------------------------------------------------------------
// AC3 (R11): Active track changes and artwork accent color propagation
// -----------------------------------------------------------------------------

TEST(ModelsTest, AC3_PlayerBridge_UpdatesAccentColorOnActiveTrackArtwork) {
    const fs::path test_dir = fs::temp_directory_path() / "sppoti_test_accent";
    fs::remove_all(test_dir);
    fs::create_directories(test_dir);

    const auto png_bytes = make_test_png(QColor(180, 50, 70), 32, 32);

    auto http_client = std::make_shared<FakeHttpClient>(
        [png_bytes](const sppoti::core::HttpRequest& req)
            -> std::expected<sppoti::core::HttpResponse, sppoti::core::AppError> {
            if (req.url.find("red_art.png") != std::string::npos) {
                return sppoti::core::HttpResponse{
                    200, {}, std::string(png_bytes.begin(), png_bytes.end())};
            }
            return sppoti::core::HttpResponse{200, {}, "{}"};
        });

    sppoti::core::AppServiceDeps deps{
        .db_path = test_dir / "library.db",
        .cache_dir = test_dir / "cache",
        .http_client = http_client,
        .secret_store = std::make_shared<FakeSecretStore>(),
        .audio_output = std::make_unique<sppoti::core::NullAudioOutput>(),
        .pcm_source = std::make_unique<sppoti::core::SyntheticPcmSource>(),
    };

    auto app_service = std::make_shared<sppoti::core::AppService>(std::move(deps));
    PlayerBridge player_bridge(app_service);

    const QColor initialColor = player_bridge.property("accentColor").value<QColor>();
    EXPECT_TRUE(initialColor.isValid());

    QSignalSpy accentSpy(&player_bridge, &PlayerBridge::accentColorChanged);

    const QColor newAccent(10, 20, 30);
    player_bridge.setAccentColor(newAccent);

    EXPECT_EQ(accentSpy.count(), 1);
    EXPECT_EQ(player_bridge.property("accentColor").value<QColor>(), newAccent);

    sppoti::core::Track track;
    track.id = "red_1";
    track.uri = "spotify:track:red_1";
    track.title = "Red Track";
    track.art_url = "https://example.com/art/red_art.png";

    app_service->playTrack(track.uri, {track}, 0);

    const auto deadline = std::chrono::steady_clock::now() + 3000ms;
    while (std::chrono::steady_clock::now() < deadline && accentSpy.count() < 2) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        std::this_thread::sleep_for(10ms);
    }

    EXPECT_GE(accentSpy.count(), 2);
    const QColor resolvedColor = player_bridge.property("accentColor").value<QColor>();
    EXPECT_NEAR(resolvedColor.red(), 180, 25);
    EXPECT_NEAR(resolvedColor.green(), 50, 25);
    EXPECT_NEAR(resolvedColor.blue(), 70, 25);

    std::error_code ec;
    fs::remove_all(test_dir, ec);
}

// -----------------------------------------------------------------------------
// AC4 (R10): Keep sppoti_core free of Qt dependencies and verify regression check
// -----------------------------------------------------------------------------

TEST(ModelsTest, AC4_CoreFreeOfQtDependencies) {
    const fs::path core_dir =
        fs::path(__FILE__).parent_path().parent_path().parent_path() / "src" / "core";
    ASSERT_TRUE(fs::exists(core_dir)) << "Core source directory not found: " << core_dir;

    const std::regex qt_include_pattern(
        R"(#\s*include\s*<Q[a-zA-Z0-9]+>|#\s*include\s*<Qt[a-zA-Z0-9/]+>)");

    size_t files_scanned = 0;
    for (const auto& entry : fs::recursive_directory_iterator(core_dir)) {
        if (!entry.is_regular_file()) continue;
        const auto ext = entry.path().extension();
        if (ext != ".hpp" && ext != ".cpp" && ext != ".h") continue;

        ++files_scanned;
        std::ifstream file(entry.path());
        std::string line;
        size_t line_no = 0;
        while (std::getline(file, line)) {
            ++line_no;
            EXPECT_FALSE(std::regex_search(line, qt_include_pattern))
                << "Forbidden Qt include in core source: " << entry.path().filename().string()
                << ":" << line_no << " -> " << line;
        }
    }

    EXPECT_GT(files_scanned, 10u);
}

}  // namespace sppoti::app::test

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
