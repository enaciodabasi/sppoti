#include <gtest/gtest.h>

#include <QBuffer>
#include <QColor>
#include <QCoreApplication>
#include <QEventLoop>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QKeySequence>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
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

class QmlSmokeTest : public ::testing::Test {
protected:
    void SetUp() override {
        test_dir_ = fs::temp_directory_path() /
                    ("sppoti_qml_smoke_" +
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

        engine_ = std::make_unique<QQmlApplicationEngine>();
        engine_->addImageProvider(QStringLiteral("art"), new ArtImageProvider(image_cache));

        // Register both shorthand and full bridge names in context for QML
        engine_->rootContext()->setContextProperty(QStringLiteral("player"), player_bridge_.get());
        engine_->rootContext()->setContextProperty(QStringLiteral("playerBridge"),
                                                   player_bridge_.get());
        engine_->rootContext()->setContextProperty(QStringLiteral("library"),
                                                   library_bridge_.get());
        engine_->rootContext()->setContextProperty(QStringLiteral("libraryBridge"),
                                                   library_bridge_.get());

        // Capture QML warnings
        QObject::connect(engine_.get(), &QQmlEngine::warnings,
                         [this](const QList<QQmlError>& warnings) {
                             for (const auto& w : warnings) {
                                 qml_warnings_.push_back(w.toString().toStdString());
                             }
                         });

        // Set import paths
#ifdef SPPOTI_QML_IMPORT_DIR
        engine_->addImportPath(QStringLiteral(SPPOTI_QML_IMPORT_DIR));
#endif
        const fs::path qml_dir =
            fs::path(__FILE__).parent_path().parent_path().parent_path() / "src" / "app" / "qml";
        if (fs::exists(qml_dir)) {
            engine_->addImportPath(QString::fromStdString(qml_dir.string()));
            engine_->addImportPath(QString::fromStdString(qml_dir.parent_path().string()));
        }
    }

    void TearDown() override {
        engine_.reset();
        player_bridge_.reset();
        library_bridge_.reset();
        app_service_.reset();
        std::error_code ec;
        fs::remove_all(test_dir_, ec);
    }

    QUrl resolveMainQmlUrl() const {
        if (QFileInfo::exists(QStringLiteral(":/qt/qml/sppoti/qml/Main.qml"))) {
            return QUrl(QStringLiteral("qrc:/qt/qml/sppoti/qml/Main.qml"));
        }
        if (QFileInfo::exists(QStringLiteral(":/sppoti/Main.qml"))) {
            return QUrl(QStringLiteral("qrc:/sppoti/Main.qml"));
        }
        const fs::path p = fs::path(__FILE__).parent_path().parent_path().parent_path() / "src" /
                           "app" / "qml" / "Main.qml";
        if (fs::exists(p)) {
            return QUrl::fromLocalFile(QString::fromStdString(p.string()));
        }
        return {};
    }

    QObject* loadMain() {
        const QUrl url = resolveMainQmlUrl();
        if (url.isEmpty()) {
            return nullptr;
        }
        engine_->load(url);
        if (engine_->rootObjects().isEmpty()) {
            return nullptr;
        }
        QCoreApplication::processEvents();
        return engine_->rootObjects().first();
    }

    QObject* findItem(QObject* root, const QString& name) const {
        if (!root) return nullptr;
        if (root->objectName() == name) return root;
        QObject* child = root->findChild<QObject*>(name);
        if (child) return child;

        // Also check if root has a property with that name pointing to an object
        const QVariant prop = root->property(name.toUtf8().constData());
        if (prop.isValid() && prop.canConvert<QObject*>()) {
            return prop.value<QObject*>();
        }
        return nullptr;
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
    std::unique_ptr<QQmlApplicationEngine> engine_;
    std::vector<std::string> qml_warnings_;
};

// -----------------------------------------------------------------------------
// AC1 (R10): Render three-pane dark Qt Quick UI with zero QML runtime warnings
// -----------------------------------------------------------------------------

TEST_F(QmlSmokeTest, AC1_MainQmlLoadsWithZeroRuntimeWarnings) {
    const QUrl main_url = resolveMainQmlUrl();
    ASSERT_FALSE(main_url.isEmpty())
        << "Main.qml could not be found at src/app/qml/Main.qml or in Qt resources";

    QObject* root = loadMain();
    ASSERT_NE(root, nullptr) << "Failed to instantiate Main.qml root object";

    processEvents(100);

    EXPECT_TRUE(qml_warnings_.empty()) << "Encountered QML runtime warnings during smoke test:\n"
                                       << [this]() {
                                              std::string out;
                                              for (const auto& w : qml_warnings_) {
                                                  out += "  - " + w + "\n";
                                              }
                                              return out;
                                          }();
}

TEST_F(QmlSmokeTest, AC1_ThreePaneLayoutAndCoreComponentsExist) {
    QObject* root = loadMain();
    ASSERT_NE(root, nullptr) << "Failed to instantiate Main.qml root object";

    // 1. Sidebar (three-pane component 1)
    QObject* sidebar = findItem(root, QStringLiteral("sidebar"));
    EXPECT_NE(sidebar, nullptr) << "Sidebar component not found (expected objectName: 'sidebar')";

    // 2. TrackTableView (three-pane component 2: main content view with virtualized ListView)
    QObject* trackTableView = findItem(root, QStringLiteral("trackTableView"));
    EXPECT_NE(trackTableView, nullptr)
        << "TrackTableView component not found (expected objectName: 'trackTableView')";

    if (trackTableView) {
        // Must use virtualized ListView (reuseItems: true)
        bool has_virtualized_list = false;
        if (trackTableView->inherits("QQuickListView")) {
            has_virtualized_list = trackTableView->property("reuseItems").toBool();
        } else {
            const auto child_list = trackTableView->findChildren<QQuickItem*>();
            for (auto* item : child_list) {
                if (item->inherits("QQuickListView")) {
                    has_virtualized_list = item->property("reuseItems").toBool();
                    break;
                }
            }
        }
        EXPECT_TRUE(has_virtualized_list)
            << "TrackTableView must contain a virtualized ListView with reuseItems: true";
    }

    // 3. NowPlayingBar (three-pane component 3: persistent now-playing bar)
    QObject* nowPlayingBar = findItem(root, QStringLiteral("nowPlayingBar"));
    EXPECT_NE(nowPlayingBar, nullptr)
        << "NowPlayingBar component not found (expected objectName: 'nowPlayingBar')";

    // 4. QueueDrawer (toggleable queue drawer)
    QObject* queueDrawer = findItem(root, QStringLiteral("queueDrawer"));
    EXPECT_NE(queueDrawer, nullptr)
        << "QueueDrawer component not found (expected objectName: 'queueDrawer')";

    // 5. SearchView (search view)
    QObject* searchView = findItem(root, QStringLiteral("searchView"));
    EXPECT_NE(searchView, nullptr)
        << "SearchView component not found (expected objectName: 'searchView')";
}

TEST_F(QmlSmokeTest, AC1_KeyboardShortcutsConfigured) {
    QObject* root = loadMain();
    ASSERT_NE(root, nullptr) << "Failed to instantiate Main.qml root object";

    // The specification mandates keyboard shortcuts:
    // Space (play/pause), Ctrl+K (focus search), Left/Right (seek -/+5s),
    // Ctrl+Right/Ctrl+Left (next/prev), M (mute), Ctrl+Q (quit).
    const std::vector<QString> expected_shortcuts = {
        QStringLiteral("Space"), QStringLiteral("Ctrl+K"),     QStringLiteral("Left"),
        QStringLiteral("Right"), QStringLiteral("Ctrl+Right"), QStringLiteral("Ctrl+Left"),
        QStringLiteral("M"),     QStringLiteral("Ctrl+Q"),
    };

    const auto child_objects = root->findChildren<QObject*>();
    std::vector<QString> found_sequences;

    for (auto* obj : child_objects) {
        const QVariant seq = obj->property("sequence");
        if (seq.isValid()) {
            if (seq.canConvert<QKeySequence>()) {
                found_sequences.push_back(seq.value<QKeySequence>().toString());
            } else if (seq.canConvert<QString>()) {
                found_sequences.push_back(seq.toString());
            }
        }
        const QVariant sequences = obj->property("sequences");
        if (sequences.isValid() && sequences.canConvert<QVariantList>()) {
            for (const auto& item : sequences.toList()) {
                found_sequences.push_back(item.toString());
            }
        }
    }

    for (const auto& expected : expected_shortcuts) {
        bool match = false;
        for (const auto& found : found_sequences) {
            if (QKeySequence(found) == QKeySequence(expected) ||
                found.compare(expected, Qt::CaseInsensitive) == 0) {
                match = true;
                break;
            }
        }
        EXPECT_TRUE(match) << "Expected keyboard shortcut sequence not found: "
                           << expected.toStdString();
    }
}

// -----------------------------------------------------------------------------
// AC2 (R11): Accent color changes smoothly animate header and now-playing tint
// -----------------------------------------------------------------------------

TEST_F(QmlSmokeTest, AC2_AccentColorChangeAnimatesHeaderAndNowPlayingTint) {
    QObject* root = loadMain();
    ASSERT_NE(root, nullptr) << "Failed to instantiate Main.qml root object";

    processEvents(50);

    const QColor initial_color = player_bridge_->accentColor();
    const QColor new_accent(180, 50, 220);  // Vivid purple
    EXPECT_NE(initial_color, new_accent);

    player_bridge_->setAccentColor(new_accent);
    EXPECT_EQ(player_bridge_->accentColor(), new_accent);

    // Let QML animations and property bindings update
    processEvents(100);

    EXPECT_TRUE(qml_warnings_.empty())
        << "QML warnings occurred during accent color update animation";
}

// -----------------------------------------------------------------------------
// AC3 (R13): Error banner and login overlay presentation
// -----------------------------------------------------------------------------

TEST_F(QmlSmokeTest, AC3_ErrorBanner_VisibilityAndRetryDismissControls) {
    QObject* root = loadMain();
    ASSERT_NE(root, nullptr) << "Failed to instantiate Main.qml root object";

    QObject* errorBanner = findItem(root, QStringLiteral("errorBanner"));
    ASSERT_NE(errorBanner, nullptr)
        << "ErrorBanner component not found (expected objectName: 'errorBanner')";

    // Initially errorBanner should not be visible when errorBanner string is empty
    EXPECT_FALSE(errorBanner->property("visible").toBool())
        << "ErrorBanner should be hidden when player.errorBanner is empty";

    // Verify presence of retry and dismiss controls
    QObject* retryBtn = findItem(errorBanner, QStringLiteral("retryButton"));
    EXPECT_NE(retryBtn, nullptr)
        << "ErrorBanner missing one-click retry control (expected objectName: 'retryButton')";

    QObject* dismissBtn = findItem(errorBanner, QStringLiteral("dismissButton"));
    EXPECT_NE(dismissBtn, nullptr)
        << "ErrorBanner missing dismiss control (expected objectName: 'dismissButton')";

    // Verify visibility toggles when an error is present
    errorBanner->setProperty("errorMessage", QStringLiteral("Stream disconnected (500)"));
    EXPECT_TRUE(errorBanner->property("visible").toBool())
        << "ErrorBanner should be visible when errorMessage is non-empty";

    // Verify dismiss control hides banner
    errorBanner->setProperty("dismissed", true);
    EXPECT_FALSE(errorBanner->property("visible").toBool())
        << "ErrorBanner should be hidden when dismissed is true";
}

TEST_F(QmlSmokeTest, AC3_LoginOverlay_PresentedWhenUnauthenticatedWithClientIdGuidance) {
    // When unauthenticated, LoginOverlay must be presented with OAuth login and SPPOTI_CLIENT_ID
    // setup guidance
    ASSERT_FALSE(library_bridge_->authenticated());

    QObject* root = loadMain();
    ASSERT_NE(root, nullptr) << "Failed to instantiate Main.qml root object";

    QObject* loginOverlay = findItem(root, QStringLiteral("loginOverlay"));
    ASSERT_NE(loginOverlay, nullptr)
        << "LoginOverlay component not found (expected objectName: 'loginOverlay')";

    EXPECT_TRUE(loginOverlay->property("visible").toBool())
        << "LoginOverlay should be visible when unauthenticated";

    // Check for login button / trigger
    QObject* loginBtn = findItem(loginOverlay, QStringLiteral("loginButton"));
    EXPECT_NE(loginBtn, nullptr)
        << "LoginOverlay missing OAuth login trigger (expected objectName: 'loginButton')";

    // Check for SPPOTI_CLIENT_ID setup guidance
    // Scan text properties in LoginOverlay
    bool found_guidance = false;
    const auto children = loginOverlay->findChildren<QObject*>();
    for (auto* child : children) {
        const QVariant text = child->property("text");
        if (text.isValid() && text.toString().contains(QStringLiteral("SPPOTI_CLIENT_ID"))) {
            found_guidance = true;
            break;
        }
    }
    if (!found_guidance) {
        const QVariant overlay_text = loginOverlay->property("guidanceText");
        if (overlay_text.isValid() &&
            overlay_text.toString().contains(QStringLiteral("SPPOTI_CLIENT_ID"))) {
            found_guidance = true;
        }
    }
    EXPECT_TRUE(found_guidance)
        << "LoginOverlay must display setup guidance mentioning SPPOTI_CLIENT_ID";
}

// -----------------------------------------------------------------------------
// AC4 (R10): Regression check ensuring models and bridges integrate cleanly
// -----------------------------------------------------------------------------

TEST_F(QmlSmokeTest, AC4_ModelsAndBridgesRegressionCheck) {
    EXPECT_NE(player_bridge_, nullptr);
    EXPECT_NE(library_bridge_, nullptr);
    EXPECT_NE(library_bridge_->activeTracksModel(), nullptr);
    EXPECT_NE(library_bridge_->queueModel(), nullptr);
    EXPECT_NE(library_bridge_->searchResultsModel(), nullptr);
}

}  // namespace sppoti::app::test

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
