#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "core/api/http_client.hpp"
#include "core/types.hpp"

namespace sppoti::app {

class SoloistUpdater {
public:
    static constexpr int kExpiredExitCode = 10;
    static constexpr int kDefaultRefreshDays = 75;

    static std::filesystem::path managedBinaryPath(const std::filesystem::path& app_data_dir);
    static std::string downloadUrlForCurrentArch();

    static std::optional<int64_t> parseBuildTimestamp(std::string_view version_output);
    static std::optional<int64_t> queryBuildTimestamp(const std::filesystem::path& binary_path);
    static bool isExpiringSoon(int64_t build_ts, int64_t now_ts,
                               int threshold_days = kDefaultRefreshDays) noexcept;

    static std::filesystem::path resolveBinary(const std::filesystem::path& app_data_dir,
                                               const std::string& env_override,
                                               const std::filesystem::path& system_binary);

    static std::expected<std::filesystem::path, sppoti::core::AppError> downloadAndInstall(
        const std::filesystem::path& managed_binary_path, const std::string& url,
        sppoti::core::IHttpClient& http_client);
};

}  // namespace sppoti::app
