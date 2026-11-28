#include "app/platform/soloist_updater.hpp"

#include <QProcess>
#include <charconv>
#include <chrono>
#include <fstream>

namespace sppoti::app {

namespace fs = std::filesystem;

fs::path SoloistUpdater::managedBinaryPath(const fs::path& app_data_dir) {
    return app_data_dir / "bin" / "soloist";
}

std::string SoloistUpdater::downloadUrlForCurrentArch() {
#if defined(__x86_64__) || defined(_M_X64)
    return "https://soloist-builds.spotifycdn.com/soloist_release_x86_64.tar.gz";
#elif defined(__aarch64__) || defined(_M_ARM64)
    return "https://soloist-builds.spotifycdn.com/soloist_release_arm64.tar.gz";
#elif defined(__arm__) || defined(_M_ARM)
    return "https://soloist-builds.spotifycdn.com/soloist_release_arm32.tar.gz";
#else
    return {};
#endif
}

std::optional<int64_t> SoloistUpdater::parseBuildTimestamp(std::string_view version_output) {
    const std::string_view marker = "build ";
    const size_t pos = version_output.find(marker);
    if (pos == std::string_view::npos) return std::nullopt;

    const size_t start = pos + marker.size();
    if (start >= version_output.size()) return std::nullopt;

    int64_t ts = 0;
    const char* begin = version_output.data() + start;
    const char* end = version_output.data() + version_output.size();
    auto [ptr, ec] = std::from_chars(begin, end, ts);
    if (ec != std::errc{} || ts <= 0) return std::nullopt;
    return ts;
}

std::optional<int64_t> SoloistUpdater::queryBuildTimestamp(const fs::path& binary_path) {
    if (binary_path.empty()) return std::nullopt;
    std::error_code ec;
    if (!fs::is_regular_file(binary_path, ec)) return std::nullopt;

    QProcess proc;
    proc.start(QString::fromStdString(binary_path.string()), {QStringLiteral("--version")});
    if (!proc.waitForFinished(2000)) {
        proc.kill();
        proc.waitForFinished(500);
        return std::nullopt;
    }
    const QByteArray out = proc.readAllStandardOutput() + proc.readAllStandardError();
    return parseBuildTimestamp(std::string_view(out.constData(), static_cast<size_t>(out.size())));
}

bool SoloistUpdater::isExpiringSoon(int64_t build_ts, int64_t now_ts, int threshold_days) noexcept {
    if (build_ts <= 0 || now_ts <= build_ts) return false;
    const int64_t age_sec = now_ts - build_ts;
    return age_sec >= static_cast<int64_t>(threshold_days) * 86400;
}

fs::path SoloistUpdater::resolveBinary(const fs::path& app_data_dir,
                                       const std::string& env_override,
                                       const fs::path& system_binary) {
    if (!env_override.empty()) {
        return fs::path(env_override);
    }

    const fs::path managed = managedBinaryPath(app_data_dir);
    std::error_code ec;
    const bool has_managed = fs::is_regular_file(managed, ec);
    const bool has_system = !system_binary.empty() && fs::is_regular_file(system_binary, ec);

    if (has_managed && has_system) {
        const auto managed_ts = queryBuildTimestamp(managed);
        const auto system_ts = queryBuildTimestamp(system_binary);
        if (managed_ts && system_ts) {
            return (*managed_ts >= *system_ts) ? managed : system_binary;
        }
        return managed;
    }
    if (has_managed) return managed;
    if (has_system) return system_binary;
    return {};
}

std::expected<fs::path, sppoti::core::AppError> SoloistUpdater::downloadAndInstall(
    const fs::path& managed_binary_path, const std::string& url,
    sppoti::core::IHttpClient& http_client) {
    if (url.empty()) {
        return std::unexpected(
            sppoti::core::AppError{-1, "Unsupported architecture for Soloist auto-update", false});
    }

    auto res = http_client.send(sppoti::core::HttpRequest{.method = "GET", .url = url});
    if (!res) {
        return std::unexpected(res.error());
    }
    if (res->status_code != 200 || res->body.empty()) {
        return std::unexpected(sppoti::core::AppError{
            res->status_code,
            "Soloist download failed with HTTP " + std::to_string(res->status_code), true});
    }

    const fs::path bin_dir = managed_binary_path.parent_path();
    std::error_code ec;
    fs::create_directories(bin_dir, ec);
    if (ec) {
        return std::unexpected(
            sppoti::core::AppError{-1, "Failed to create directory: " + bin_dir.string(), false});
    }

    const auto stamp = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    const fs::path archive_path = bin_dir / ("soloist_" + stamp + ".tar.gz.tmp");
    const fs::path stage_dir = bin_dir / ("stage_" + stamp);

    auto cleanup = [&]() {
        std::error_code cec;
        fs::remove(archive_path, cec);
        fs::remove_all(stage_dir, cec);
    };

    {
        std::ofstream out(archive_path, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            cleanup();
            return std::unexpected(
                sppoti::core::AppError{-1, "Failed to write temporary archive", false});
        }
        out.write(res->body.data(), static_cast<std::streamsize>(res->body.size()));
        if (!out.good()) {
            cleanup();
            return std::unexpected(
                sppoti::core::AppError{-1, "Failed to flush temporary archive", false});
        }
    }

    fs::create_directories(stage_dir, ec);
    if (ec) {
        cleanup();
        return std::unexpected(
            sppoti::core::AppError{-1, "Failed to create staging directory", false});
    }

    QProcess tar;
    tar.start(QStringLiteral("tar"),
              {QStringLiteral("-xzf"), QString::fromStdString(archive_path.string()),
               QStringLiteral("-C"), QString::fromStdString(stage_dir.string())});
    if (!tar.waitForFinished(30000) || tar.exitStatus() != QProcess::NormalExit ||
        tar.exitCode() != 0) {
        const std::string err = tar.readAllStandardError().toStdString();
        cleanup();
        return std::unexpected(
            sppoti::core::AppError{-1, "Failed to extract Soloist archive: " + err, false});
    }

    fs::path extracted_bin;
    for (const auto& entry : fs::recursive_directory_iterator(stage_dir, ec)) {
        if (entry.is_regular_file(ec) && entry.path().filename() == "soloist") {
            extracted_bin = entry.path();
            break;
        }
    }
    if (extracted_bin.empty()) {
        cleanup();
        return std::unexpected(
            sppoti::core::AppError{-1, "Soloist binary not found inside archive", false});
    }

    fs::permissions(extracted_bin,
                    fs::perms::owner_read | fs::perms::owner_write | fs::perms::owner_exec |
                        fs::perms::group_read | fs::perms::group_exec | fs::perms::others_read |
                        fs::perms::others_exec,
                    fs::perm_options::replace, ec);

    const fs::path staged_target = bin_dir / ("soloist_" + stamp + ".new");
    fs::rename(extracted_bin, staged_target, ec);
    if (ec) {
        cleanup();
        return std::unexpected(
            sppoti::core::AppError{-1, "Failed to stage Soloist binary: " + ec.message(), false});
    }

    fs::rename(staged_target, managed_binary_path, ec);
    if (ec) {
        std::error_code rec;
        fs::remove(staged_target, rec);
        cleanup();
        return std::unexpected(
            sppoti::core::AppError{-1, "Failed to install Soloist binary: " + ec.message(), false});
    }

    cleanup();
    return managed_binary_path;
}

}  // namespace sppoti::app
