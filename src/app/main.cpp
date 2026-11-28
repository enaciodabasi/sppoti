#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QUrl>
#include <cstdlib>
#include <filesystem>
#include <memory>

#include "app/models/art_image_provider.hpp"
#include "app/models/library_bridge.hpp"
#include "app/models/player_bridge.hpp"
#include "app/platform/mpris_adapter.hpp"
#include "core/api/http_client.hpp"
#include "core/app_service.hpp"
#include "core/audio/audio_output.hpp"
#include "core/audio/librespot_source.hpp"
#include "core/auth/secret_store.hpp"

namespace fs = std::filesystem;

int main(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Sppoti"));
    app.setOrganizationName(QStringLiteral("sppoti"));

    const char* env_home = std::getenv("HOME");
    const fs::path home = (env_home && *env_home) ? fs::path(env_home) : "/tmp";

    const char* env_cache = std::getenv("XDG_CACHE_HOME");
    const fs::path base_cache = (env_cache && *env_cache) ? fs::path(env_cache) : (home / ".cache");
    const fs::path app_cache = base_cache / "sppoti";

    const char* env_data = std::getenv("XDG_DATA_HOME");
    const fs::path base_data =
        (env_data && *env_data) ? fs::path(env_data) : (home / ".local" / "share");
    const fs::path app_data = base_data / "sppoti";
    const fs::path db_path = app_data / "library.db";

    std::error_code ec;
    fs::create_directories(app_data, ec);
    fs::create_directories(app_cache / "art", ec);

    sppoti::core::AppServiceDeps deps{
        .db_path = db_path,
        .cache_dir = app_cache,
        .http_client = std::make_shared<sppoti::core::CurlHttpClient>(),
        .secret_store = std::make_shared<sppoti::core::LibsecretStore>(),
        .audio_output = sppoti::core::make_pipewire_output(),
        .pcm_source = std::make_unique<sppoti::core::LibrespotPcmSource>(
            (app_cache / "librespot").string().c_str()),
    };

    auto app_service = std::make_shared<sppoti::core::AppService>(std::move(deps));
    sppoti::app::PlayerBridge player_bridge(app_service);
    sppoti::app::LibraryBridge library_bridge(app_service);
    sppoti::app::MprisAdapter mpris_adapter(app_service);

    QQmlApplicationEngine engine;
#ifdef SPPOTI_QML_IMPORT_DIR
    engine.addImportPath(QStringLiteral(SPPOTI_QML_IMPORT_DIR));
#endif
    engine.addImageProvider(QStringLiteral("art"),
                            new sppoti::app::ArtImageProvider(app_service->image_cache()));
    engine.rootContext()->setContextProperty(QStringLiteral("player"), &player_bridge);
    engine.rootContext()->setContextProperty(QStringLiteral("playerBridge"), &player_bridge);
    engine.rootContext()->setContextProperty(QStringLiteral("library"), &library_bridge);
    engine.rootContext()->setContextProperty(QStringLiteral("libraryBridge"), &library_bridge);

    const QUrl qrc_url(QStringLiteral("qrc:/qt/qml/sppoti/qml/Main.qml"));
    engine.load(qrc_url);
    if (engine.rootObjects().isEmpty()) {
        const QUrl fallback_url = QUrl::fromLocalFile(QStringLiteral("src/app/qml/Main.qml"));
        engine.load(fallback_url);
    }
    if (engine.rootObjects().isEmpty()) {
        return -1;
    }

    return app.exec();
}
