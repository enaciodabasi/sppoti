#include <gtest/gtest.h>

#include <QApplication>
#include <QBuffer>
#include <QColor>
#include <QCoreApplication>
#include <QEventLoop>
#include <QImage>
#include <QKeySequence>
#include <QLabel>
#include <QListView>
#include <QPushButton>
#include <QShortcut>
#include <QTimer>
#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "app/models/art_image_loader.hpp"
#include "app/models/library_bridge.hpp"
#include "app/models/player_bridge.hpp"
#include "app/platform/single_instance.hpp"
#include "app/ui/error_banner.hpp"
#include "app/ui/home_view.hpp"
#include "app/ui/login_overlay.hpp"
#include "app/ui/lyrics_view.hpp"
#include "app/ui/main_window.hpp"
#include "app/ui/now_playing_bar.hpp"
#include "app/ui/queue_drawer.hpp"
#include "app/ui/search_view.hpp"
#include "app/ui/sidebar.hpp"
#include "app/ui/track_table_view.hpp"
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

class WidgetsSmokeTest : public ::testing::Test {
protected:
    void SetUp() override {
        test_dir_ = fs::temp_directory_path() /
                    ("sppoti_widgets_smoke_" +
                     std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        fs::create_directories(test_dir_);

        sppoti::core::AppServiceDeps deps{
            .db_path = test_dir_ / "library.db",
            .cache_dir = test_dir_ / "cache",
            .http_client = std::make_shared<FakeHttpClient>(),
            .secret_store = std::make_shared<FakeSecretStore>(),
            .audio_output = std::make_unique<sppoti::core::NullAudioOutput>(),
            .pcm_source = std::make_unique<sppoti::core::SyntheticPcmSource>(),
        };

        app_service_ = std::make_shared<sppoti::core::AppService>(std::move(deps));
        player_bridge_ = std::make_unique<PlayerBridge>(app_service_);
        library_bridge_ = std::make_unique<LibraryBridge>(app_service_);

        auto image_cache = std::make_shared<sppoti::core::ImageCache>(
            test_dir_ / "art_cache",
            [](std::string_view) { return make_test_png(QColor(30, 215, 96), 64, 64); });
        art_loader_ = std::make_unique<ArtImageLoader>(image_cache);

        window_ = std::make_unique<MainWindow>(player_bridge_.get(), library_bridge_.get(),
                                               art_loader_.get());
        window_->show();
        processEvents(50);
    }

    void TearDown() override {
        window_.reset();
        art_loader_.reset();
        player_bridge_.reset();
        library_bridge_.reset();
        app_service_.reset();
        std::error_code ec;
        fs::remove_all(test_dir_, ec);
    }

    void processEvents(int ms = 50) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
        while (std::chrono::steady_clock::now() < deadline) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
            std::this_thread::sleep_for(5ms);
        }
    }

    fs::path test_dir_;
    std::shared_ptr<sppoti::core::AppService> app_service_;
    std::unique_ptr<PlayerBridge> player_bridge_;
    std::unique_ptr<LibraryBridge> library_bridge_;
    std::unique_ptr<ArtImageLoader> art_loader_;
    std::unique_ptr<MainWindow> window_;
};

TEST_F(WidgetsSmokeTest, AC1_ThreePaneLayoutAndCoreComponentsExist) {
    EXPECT_NE(window_->findChild<Sidebar*>(QStringLiteral("sidebar")), nullptr);

    auto* trackTableView = window_->findChild<TrackTableView*>(QStringLiteral("trackTableView"));
    ASSERT_NE(trackTableView, nullptr);
    auto* listView = trackTableView->trackListView();
    ASSERT_NE(listView, nullptr);
    EXPECT_TRUE(listView->uniformItemSizes());

    EXPECT_NE(window_->findChild<NowPlayingBar*>(QStringLiteral("nowPlayingBar")), nullptr);
    EXPECT_NE(window_->findChild<QueueDrawer*>(QStringLiteral("queueDrawer")), nullptr);
    EXPECT_NE(window_->findChild<HomeView*>(QStringLiteral("homeView")), nullptr);
    EXPECT_NE(window_->findChild<SearchView*>(QStringLiteral("searchView")), nullptr);
    EXPECT_NE(window_->findChild<LyricsView*>(QStringLiteral("lyricsView")), nullptr);
}

TEST_F(WidgetsSmokeTest, AC1_KeyboardShortcutsConfigured) {
    const std::vector<QString> expected_shortcuts = {
        QStringLiteral("Space"),    QStringLiteral("Ctrl+K"),     QStringLiteral("Left"),
        QStringLiteral("Right"),    QStringLiteral("Ctrl+Right"), QStringLiteral("Ctrl+Left"),
        QStringLiteral("Alt+Left"), QStringLiteral("Alt+Right"),  QStringLiteral("M"),
        QStringLiteral("Ctrl+Q"),
    };

    const auto shortcuts = window_->findChildren<QShortcut*>();
    for (const auto& expected : expected_shortcuts) {
        bool found = false;
        for (const auto* sc : shortcuts) {
            if (sc->key() == QKeySequence(expected)) {
                found = true;
                break;
            }
        }
        EXPECT_TRUE(found) << "Missing shortcut: " << expected.toStdString();
    }
}

TEST_F(WidgetsSmokeTest, AC2_AccentColorChangeAnimatesHeaderAndNowPlayingTint) {
    const QColor initial_color = player_bridge_->accentColor();
    const QColor new_accent(180, 50, 220);
    EXPECT_NE(initial_color, new_accent);

    player_bridge_->setAccentColor(new_accent);
    EXPECT_EQ(player_bridge_->accentColor(), new_accent);

    processEvents(120);
    auto* bar = window_->findChild<NowPlayingBar*>(QStringLiteral("nowPlayingBar"));
    ASSERT_NE(bar, nullptr);
    EXPECT_NE(bar->animatedAccentColor(), initial_color);
}

TEST_F(WidgetsSmokeTest, AC3_ErrorBanner_VisibilityAndRetryDismissControls) {
    auto* errorBanner = window_->findChild<ErrorBanner*>(QStringLiteral("errorBanner"));
    ASSERT_NE(errorBanner, nullptr);

    EXPECT_FALSE(errorBanner->isVisible());
    EXPECT_NE(errorBanner->findChild<QPushButton*>(QStringLiteral("retryButton")), nullptr);
    EXPECT_NE(errorBanner->findChild<QPushButton*>(QStringLiteral("dismissButton")), nullptr);

    errorBanner->setErrorMessage(QStringLiteral("Stream disconnected (500)"));
    EXPECT_TRUE(errorBanner->isVisible());

    errorBanner->setDismissed(true);
    EXPECT_FALSE(errorBanner->isVisible());
}

TEST_F(WidgetsSmokeTest, AC3_LoginOverlay_PresentedWhenUnauthenticatedWithClientIdGuidance) {
    ASSERT_FALSE(library_bridge_->authenticated());

    auto* loginOverlay = window_->findChild<LoginOverlay*>(QStringLiteral("loginOverlay"));
    ASSERT_NE(loginOverlay, nullptr);
    EXPECT_TRUE(loginOverlay->isVisible());
    EXPECT_NE(loginOverlay->findChild<QPushButton*>(QStringLiteral("loginButton")), nullptr);

    bool found_guidance = loginOverlay->guidanceText().contains(QStringLiteral("SPPOTI_CLIENT_ID"));
    if (!found_guidance) {
        for (const auto* lbl : loginOverlay->findChildren<QLabel*>()) {
            if (lbl->text().contains(QStringLiteral("SPPOTI_CLIENT_ID"))) {
                found_guidance = true;
                break;
            }
        }
    }
    EXPECT_TRUE(found_guidance);
}

TEST_F(WidgetsSmokeTest, AC4_ModelsAndBridgesRegressionCheck) {
    EXPECT_NE(player_bridge_, nullptr);
    EXPECT_NE(library_bridge_, nullptr);
    EXPECT_NE(library_bridge_->activeTracksModel(), nullptr);
    EXPECT_NE(library_bridge_->queueModel(), nullptr);
    EXPECT_NE(library_bridge_->searchResultsModel(), nullptr);
}

TEST_F(WidgetsSmokeTest, AC5_SingleInstanceGuardAndRoundedPixmapCache) {
    const std::string sock_name =
        "sppoti_test_" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    SingleInstanceGuard primary(sock_name);
    EXPECT_FALSE(primary.tryActivateExisting());
    ASSERT_TRUE(primary.startListening());

    bool activated = false;
    QObject::connect(&primary, &SingleInstanceGuard::activateRequested,
                     [&activated]() { activated = true; });

    SingleInstanceGuard secondary(sock_name);
    EXPECT_TRUE(secondary.tryActivateExisting());
    processEvents(50);
    EXPECT_TRUE(activated);

    const QPixmap rounded =
        art_loader_->cachedRoundedPixmap(QString{}, QSize(38, 38), 4, QColor(0x24, 0x24, 0x24));
    EXPECT_FALSE(rounded.isNull());
    EXPECT_EQ(rounded.size(), QSize(38, 38));
}

TEST_F(WidgetsSmokeTest, AC6_CloseEventExitsEventLoopAndFiresAboutToQuit) {
    bool about_to_quit_fired = false;
    auto conn = QObject::connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit,
                                 [&about_to_quit_fired]() { about_to_quit_fired = true; });
    QTimer::singleShot(20, window_.get(), [this]() { window_->close(); });
    const int rc = QApplication::exec();
    QObject::disconnect(conn);
    EXPECT_EQ(rc, 0);
    EXPECT_TRUE(about_to_quit_fired);
}

}  // namespace sppoti::app::test

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
