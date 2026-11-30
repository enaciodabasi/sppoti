#include <arpa/inet.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif
#include <netinet/in.h>
#include <signal.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif
#include <sys/socket.h>
#include <unistd.h>

#include <QApplication>
#include <QDesktopServices>
#include <QLoggingCategory>
#include <QMetaObject>
#include <QPixmapCache>
#include <QProcess>
#include <QStandardPaths>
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

#include "app/models/art_image_loader.hpp"
#include "app/models/library_bridge.hpp"
#include "app/models/player_bridge.hpp"
#include "app/platform/mpris_adapter.hpp"
#include "app/platform/single_instance.hpp"
#include "app/platform/soloist_updater.hpp"
#include "app/ui/icons.hpp"
#include "app/ui/main_window.hpp"
#include "app/ui/theme.hpp"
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
    // Prefer X11/XWayland (xcb) when DISPLAY is available: gives native server-side window
    // decorations on GNOME and avoids Qt6 Wayland's EGL/Mesa/LLVM (~60 MB) overhead.
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM") && !qEnvironmentVariableIsEmpty("DISPLAY")) {
        qputenv("QT_QPA_PLATFORM", "xcb");
    }
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORMTHEME")) {
        qputenv("QT_QPA_PLATFORMTHEME", "generic");
    }
    if (qEnvironmentVariableIsEmpty("QT_WAYLAND_DECORATION")) {
        qputenv("QT_WAYLAND_DECORATION", "bradient");
    }

    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Sppoti"));
    app.setOrganizationName(QStringLiteral("sppoti"));
    app.setDesktopFileName(QStringLiteral("sppoti"));
    app.setWindowIcon(sppoti::app::icons::makeIcon(sppoti::app::icons::Glyph::BrandLogo,
                                                   QSize(64, 64), sppoti::app::theme::kAccent));

    sppoti::app::SingleInstanceGuard single_instance("sppoti");
    if (single_instance.tryActivateExisting()) {
        std::cerr << "[sppoti] Existing instance detected; raising window.\n";
        return 0;
    }
    single_instance.startListening();

    sppoti::app::theme::applyDarkTheme(app);
    QLoggingCategory::setFilterRules(QStringLiteral("qt.gui.icc.warning=false"));
    QThreadPool::globalInstance()->setMaxThreadCount(2);
    QPixmapCache::setCacheLimit(16384);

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
    std::shared_ptr<sppoti::core::CurlHttpClient> bg_update_http;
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

        if (!tcp_port_open(target_host, target_port)) {
            const char* env_bin = std::getenv("SPPOTI_SOLOIST_BIN");
            const std::string env_bin_str = (env_bin && *env_bin) ? std::string(env_bin) : "";
            const QString sys_found = QStandardPaths::findExecutable(QStringLiteral("soloist"));
            fs::path sys_bin = sys_found.isEmpty() ? fs::path{} : fs::path(sys_found.toStdString());
            if (sys_bin.empty()) {
                for (const fs::path& cand :
                     {fs::path("/usr/local/bin/soloist"), home / ".local" / "bin" / "soloist",
                      fs::path("/usr/bin/soloist")}) {
                    if (fs::is_regular_file(cand, ec)) {
                        sys_bin = cand;
                        break;
                    }
                }
            }
            const fs::path managed_bin = sppoti::app::SoloistUpdater::managedBinaryPath(app_data);
            const std::string dl_url = sppoti::app::SoloistUpdater::downloadUrlForCurrentArch();

            fs::path bin_path =
                sppoti::app::SoloistUpdater::resolveBinary(app_data, env_bin_str, sys_bin);

            auto download_latest = [&]() -> bool {
                std::cerr << "[soloist] Downloading latest Soloist build from " << dl_url
                          << "...\n";
                sppoti::core::CurlHttpClient dl_http(60);
                auto installed =
                    sppoti::app::SoloistUpdater::downloadAndInstall(managed_bin, dl_url, dl_http);
                if (!installed) {
                    std::cerr << "[soloist] Auto-update failed: " << installed.error().message
                              << '\n';
                    return false;
                }
                bin_path = *installed;
                std::cerr << "[soloist] Installed updated binary to " << bin_path.string() << '\n';
                return true;
            };

            if (bin_path.empty() && env_bin_str.empty()) {
                download_latest();
            }

            const QString ws_arg =
                QString::fromStdString(target_host + ":" + std::to_string(target_port));
            QStringList soloist_args = {QStringLiteral("--device-name"), QStringLiteral("Sppoti"),
                                        QStringLiteral("--ws"), ws_arg};
            if (!soloist_api_key.empty()) {
                soloist_args << QStringLiteral("--api-key")
                             << QString::fromStdString(soloist_api_key);
            }

            auto launch_soloist = [&]() -> int {
                std::cerr << "[soloist] Launching " << bin_path.string() << " on "
                          << ws_arg.toStdString() << '\n';
                soloist_proc = std::make_unique<QProcess>();
                soloist_proc->setProcessChannelMode(QProcess::ForwardedChannels);
#ifdef __linux__
                const pid_t parent_pid = ::getpid();
                soloist_proc->setChildProcessModifier([parent_pid]() {
                    ::prctl(PR_SET_PDEATHSIG, SIGTERM);
                    if (::getppid() != parent_pid) ::_exit(1);
                });
#endif
                soloist_proc->start(QString::fromStdString(bin_path.string()), soloist_args);
                if (!soloist_proc->waitForStarted(2000)) {
                    std::cerr << "[soloist] Failed to auto-launch '" << bin_path.string()
                              << "': " << soloist_proc->errorString().toStdString() << '\n';
                    soloist_proc.reset();
                    return -1;
                }
                for (int i = 0; i < 60 && !tcp_port_open(target_host, target_port); ++i) {
                    if (soloist_proc->waitForFinished(50)) {
                        const int code = soloist_proc->exitCode();
                        std::cerr << "[soloist] Exited early with code " << code << '\n';
                        soloist_proc.reset();
                        return code;
                    }
                }
                return 0;
            };

            int launch_rc = bin_path.empty() ? -1 : launch_soloist();
            if (launch_rc == sppoti::app::SoloistUpdater::kExpiredExitCode && env_bin_str.empty()) {
                std::cerr << "[soloist] Binary expired (exit code 10), updating...\n";
                if (download_latest()) {
                    launch_rc = launch_soloist();
                }
            }

            if (soloist_proc) {
                soloist_cfg.host = target_host;
                soloist_cfg.port = target_port;

                // Proactive background refresh when binary is >= 75 days old (90-day TTL).
                if (env_bin_str.empty()) {
                    const char* force_env = std::getenv("SPPOTI_SOLOIST_FORCE_UPDATE");
                    const bool force_update = (force_env && std::string_view(force_env) == "1");
                    const auto build_ts =
                        sppoti::app::SoloistUpdater::queryBuildTimestamp(bin_path);
                    const int64_t now_ts = std::chrono::duration_cast<std::chrono::seconds>(
                                               std::chrono::system_clock::now().time_since_epoch())
                                               .count();
                    if (force_update || (build_ts && sppoti::app::SoloistUpdater::isExpiringSoon(
                                                         *build_ts, now_ts))) {
                        bg_update_http = std::make_shared<sppoti::core::CurlHttpClient>(60);
                        QThreadPool::globalInstance()->start([managed_bin, dl_url,
                                                              bg_http = bg_update_http]() {
                            std::cerr << "[soloist] Build is nearing 90-day expiry; refreshing in "
                                         "background...\n";
                            auto res = sppoti::app::SoloistUpdater::downloadAndInstall(
                                managed_bin, dl_url, *bg_http);
                            if (res) {
                                std::cerr << "[soloist] Background update ready at "
                                          << res->string() << '\n';
                            } else {
                                std::cerr
                                    << "[soloist] Background update failed: " << res.error().message
                                    << '\n';
                            }
                        });
                    }
                }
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
    sppoti::app::ArtImageLoader art_loader(app_service->image_cache());

    sppoti::app::MainWindow window(&player_bridge, &library_bridge, &art_loader);
    window.restoreUiState();
    QObject::connect(&single_instance, &sppoti::app::SingleInstanceGuard::activateRequested,
                     &window, &sppoti::app::MainWindow::raiseAndActivate);
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &window, [&]() {
        window.saveUiState();
        QThreadPool::globalInstance()->clear();
        if (bg_update_http) bg_update_http->cancel();
        app_service->shutdown();
        if (soloist_proc && soloist_proc->state() != QProcess::NotRunning) {
            soloist_proc->terminate();
            if (!soloist_proc->waitForFinished(2000)) {
                soloist_proc->kill();
                soloist_proc->waitForFinished(1000);
            }
        }
        QThreadPool::globalInstance()->waitForDone(2000);
    });
    window.show();

#ifdef __GLIBC__
    QTimer trim_timer;
    trim_timer.setInterval(30000);
    QObject::connect(&trim_timer, &QTimer::timeout, &app, []() { malloc_trim(0); });
    trim_timer.start();
    QTimer::singleShot(3000, &app, []() { malloc_trim(0); });
#endif

    return app.exec();
}
