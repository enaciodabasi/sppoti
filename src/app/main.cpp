#include <arpa/inet.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <QDesktopServices>
#include <QGuiApplication>
#include <QMetaObject>
#include <QPixmapCache>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <thread>

#include "app/models/art_image_provider.hpp"
#include "app/models/library_bridge.hpp"
#include "app/models/player_bridge.hpp"
#include "app/platform/mpris_adapter.hpp"
#include "core/api/http_client.hpp"
#include "core/app_service.hpp"
#include "core/audio/audio_output.hpp"
#ifdef SPPOTI_ENABLE_LIBRESPOT
#include "core/audio/librespot_source.hpp"
#endif
#include "core/audio/soloist_backend.hpp"
#include "core/auth/secret_store.hpp"

namespace fs = std::filesystem;

namespace {

std::string resolve_soloist_api_key() {
    if (const char* env = std::getenv("SOLOIST_API_KEY"); env && *env) return env;
    fs::path cfg;
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) {
        cfg = fs::path(xdg);
    } else if (const char* home = std::getenv("HOME"); home && *home) {
        cfg = fs::path(home) / ".config";
    } else {
        return {};
    }
    std::ifstream f(cfg / "sppoti" / "config.toml");
    if (!f.is_open()) return {};
    std::string line;
    while (std::getline(f, line)) {
        if (auto hash = line.find('#'); hash != std::string::npos) line.resize(hash);
        auto pos = line.find("soloist_api_key");
        if (pos == std::string::npos) continue;
        if (std::string_view(line.data(), pos).find_first_not_of(" \t") != std::string_view::npos) {
            continue;
        }
        auto eq = line.find('=', pos);
        if (eq == std::string::npos) continue;
        std::string v = line.substr(eq + 1);
        auto first = v.find_first_not_of(" \t\r\n\"'");
        auto last = v.find_last_not_of(" \t\r\n\"'");
        if (first != std::string::npos && last >= first) {
            return v.substr(first, last - first + 1);
        }
    }
    return {};
}

bool tcp_port_open(const std::string& host, uint16_t port) {
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return false;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    const bool ok = (inet_pton(AF_INET, host.c_str(), &addr.sin_addr) == 1) &&
                    (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);
    ::close(fd);
    return ok;
}

}  // namespace

int main(int argc, char* argv[]) {
#ifdef __GLIBC__
    mallopt(M_ARENA_MAX, 2);
#endif
    const char* env_gpu = std::getenv("SPPOTI_GPU");
    const char* env_qt_backend = std::getenv("QT_QUICK_BACKEND");
    if ((!env_gpu || std::string_view(env_gpu) != "1") && (!env_qt_backend || !*env_qt_backend)) {
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Sppoti"));
    app.setOrganizationName(QStringLiteral("sppoti"));
    QThreadPool::globalInstance()->setMaxThreadCount(2);
    QPixmapCache::setCacheLimit(4096);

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
        .on_auth_url =
            [&app](const std::string& url) {
                const QUrl qurl(QString::fromStdString(url));
                QMetaObject::invokeMethod(
                    &app, [qurl]() { QDesktopServices::openUrl(qurl); }, Qt::QueuedConnection);
            },
    };

    const char* env_backend = std::getenv("SPPOTI_BACKEND");
    const char* env_soloist_ws = std::getenv("SPPOTI_SOLOIST_WS");
    const std::string soloist_api_key = resolve_soloist_api_key();
#ifdef SPPOTI_ENABLE_LIBRESPOT
    const bool force_librespot = (env_backend && std::string_view(env_backend) == "librespot");
    const bool use_soloist =
        !force_librespot && ((env_backend && std::string_view(env_backend) == "soloist") ||
                             (env_soloist_ws && *env_soloist_ws) || !soloist_api_key.empty());
#else
    (void)env_backend;
    const bool use_soloist = true;
#endif

    std::unique_ptr<QProcess> soloist_proc;
    if (use_soloist) {
        sppoti::core::SoloistConfig soloist_cfg;
        if (env_soloist_ws && *env_soloist_ws) {
            if (auto ep = sppoti::core::SoloistConfig::parse_endpoint(env_soloist_ws)) {
                soloist_cfg.host = ep->first;
                soloist_cfg.port = ep->second;
            }
        }
        std::string target_host = soloist_cfg.host.empty() ? "127.0.0.1" : soloist_cfg.host;
        uint16_t target_port = (soloist_cfg.port == 0) ? 9090 : soloist_cfg.port;
        if (soloist_cfg.host.empty() && soloist_cfg.port == 0) {
            if (auto disc = sppoti::core::SoloistConfig::discover_endpoint()) {
                if (tcp_port_open(disc->first, disc->second)) {
                    target_host = disc->first;
                    target_port = disc->second;
                }
            }
        }

        if (!tcp_port_open(target_host, target_port) && !soloist_api_key.empty()) {
            const char* env_bin = std::getenv("SPPOTI_SOLOIST_BIN");
            const QString bin =
                (env_bin && *env_bin) ? QString::fromUtf8(env_bin) : QStringLiteral("soloist");
            const QString ws_arg =
                QString::fromStdString(target_host + ":" + std::to_string(target_port));
            soloist_proc = std::make_unique<QProcess>();
            soloist_proc->setProcessChannelMode(QProcess::ForwardedChannels);
            soloist_proc->start(
                bin, {QStringLiteral("--device-name"), QStringLiteral("Sppoti"),
                      QStringLiteral("--api-key"), QString::fromStdString(soloist_api_key),
                      QStringLiteral("--ws"), ws_arg});
            if (soloist_proc->waitForStarted(2000)) {
                for (int i = 0; i < 60 && !tcp_port_open(target_host, target_port); ++i) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(50));
                }
                soloist_cfg.host = target_host;
                soloist_cfg.port = target_port;
                QObject::connect(&app, &QCoreApplication::aboutToQuit, [&soloist_proc]() {
                    if (soloist_proc && soloist_proc->state() != QProcess::NotRunning) {
                        soloist_proc->terminate();
                        if (!soloist_proc->waitForFinished(2000)) soloist_proc->kill();
                    }
                });
            } else {
                std::cerr << "[soloist] Failed to auto-launch '" << bin.toStdString()
                          << "': " << soloist_proc->errorString().toStdString() << '\n';
                soloist_proc.reset();
            }
        }
        deps.playback_backend =
            std::make_unique<sppoti::core::SoloistPlaybackBackend>(std::move(soloist_cfg));
    } else {
#ifdef SPPOTI_ENABLE_LIBRESPOT
        deps.audio_output = sppoti::core::make_pipewire_output();
        deps.pcm_source = std::make_unique<sppoti::core::LibrespotPcmSource>(
            (app_cache / "librespot").string().c_str());
#endif
    }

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

    QTimer gc_timer;
    gc_timer.setInterval(30000);
    QObject::connect(&gc_timer, &QTimer::timeout, &app, [&engine]() {
        engine.collectGarbage();
#ifdef __GLIBC__
        malloc_trim(0);
#endif
    });
    gc_timer.start();
#ifdef __GLIBC__
    QTimer::singleShot(3000, &app, [&engine]() {
        engine.collectGarbage();
        malloc_trim(0);
    });
#endif

    return app.exec();
}
