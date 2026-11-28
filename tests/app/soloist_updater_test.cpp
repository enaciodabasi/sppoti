#include "app/platform/soloist_updater.hpp"

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QProcess>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

namespace sppoti::app::test {

namespace fs = std::filesystem;

namespace {

class FakeHttpClient : public sppoti::core::IHttpClient {
public:
    explicit FakeHttpClient(sppoti::core::HttpResponse resp) : resp_(std::move(resp)) {}

    std::expected<sppoti::core::HttpResponse, sppoti::core::AppError> send(
        const sppoti::core::HttpRequest&) override {
        return resp_;
    }

private:
    sppoti::core::HttpResponse resp_;
};

void writeExecutableScript(const fs::path& p, const std::string& content) {
    fs::create_directories(p.parent_path());
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f << content;
    f.close();
    fs::permissions(p, fs::perms::owner_all | fs::perms::group_exec | fs::perms::others_exec,
                    fs::perm_options::replace);
}

}  // namespace

TEST(SoloistUpdaterTest, ParsesRealVersionTimestamp) {
    const std::string out =
        "soloist 1.4.0.23 build 1795802503 (20261127) (gcedbef4d51) (linux/x86_64)\n";
    auto ts = SoloistUpdater::parseBuildTimestamp(out);
    ASSERT_TRUE(ts.has_value());
    EXPECT_EQ(*ts, 1795802503);

    EXPECT_FALSE(SoloistUpdater::parseBuildTimestamp("soloist 1.4.0").has_value());
    EXPECT_FALSE(SoloistUpdater::parseBuildTimestamp("build invalid").has_value());
}

TEST(SoloistUpdaterTest, DetectsExpiringSoonThreshold) {
    constexpr int64_t kBuild = 1700000000;
    EXPECT_FALSE(SoloistUpdater::isExpiringSoon(kBuild, kBuild + 74 * 86400, 75));
    EXPECT_TRUE(SoloistUpdater::isExpiringSoon(kBuild, kBuild + 75 * 86400, 75));
    EXPECT_TRUE(SoloistUpdater::isExpiringSoon(kBuild, kBuild + 91 * 86400, 75));
    EXPECT_FALSE(SoloistUpdater::isExpiringSoon(0, kBuild + 91 * 86400, 75));
}

TEST(SoloistUpdaterTest, ResolvesNewerBinaryBetweenManagedAndSystem) {
    const fs::path tmp =
        fs::temp_directory_path() /
        ("sppoti_soloist_resolve_" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const fs::path managed = SoloistUpdater::managedBinaryPath(tmp);
    const fs::path sys_bin = tmp / "usr_local_bin" / "soloist";

    writeExecutableScript(sys_bin, "#!/bin/sh\necho 'soloist 1.4.0 build 1700000000'\n");
    EXPECT_EQ(SoloistUpdater::resolveBinary(tmp, "", sys_bin), sys_bin);

    // Managed binary is newer -> should win over /usr/local/bin/soloist
    writeExecutableScript(managed, "#!/bin/sh\necho 'soloist 1.5.0 build 1800000000'\n");
    EXPECT_EQ(SoloistUpdater::resolveBinary(tmp, "", sys_bin), managed);

    // Explicit env override always wins
    EXPECT_EQ(SoloistUpdater::resolveBinary(tmp, "/custom/soloist", sys_bin),
              fs::path("/custom/soloist"));

    std::error_code ec;
    fs::remove_all(tmp, ec);
}

TEST(SoloistUpdaterTest, DownloadsExtractsAndInstallsAtomically) {
    const fs::path tmp =
        fs::temp_directory_path() /
        ("sppoti_soloist_dl_" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const fs::path src_dir = tmp / "src";
    const fs::path dummy_bin = src_dir / "soloist";
    const fs::path tar_path = tmp / "pkg.tar.gz";

    writeExecutableScript(dummy_bin, "#!/bin/sh\necho 'soloist 1.5.0 build 1800000000'\n");

    QProcess tar;
    tar.start(
        QStringLiteral("tar"),
        {QStringLiteral("-czf"), QString::fromStdString(tar_path.string()), QStringLiteral("-C"),
         QString::fromStdString(src_dir.string()), QStringLiteral("soloist")});
    ASSERT_TRUE(tar.waitForFinished(5000));
    ASSERT_EQ(tar.exitCode(), 0);

    std::ifstream in(tar_path, std::ios::binary);
    const std::string tar_bytes((std::istreambuf_iterator<char>(in)),
                                std::istreambuf_iterator<char>());
    ASSERT_FALSE(tar_bytes.empty());

    FakeHttpClient http(sppoti::core::HttpResponse{200, {}, tar_bytes});
    const fs::path managed = SoloistUpdater::managedBinaryPath(tmp / "data");
    auto res =
        SoloistUpdater::downloadAndInstall(managed, "https://example.invalid/soloist.tar.gz", http);
    ASSERT_TRUE(res.has_value()) << res.error().message;
    EXPECT_EQ(*res, managed);
    EXPECT_TRUE(fs::is_regular_file(managed));

    auto ts = SoloistUpdater::queryBuildTimestamp(managed);
    ASSERT_TRUE(ts.has_value());
    EXPECT_EQ(*ts, 1800000000);

    std::error_code ec;
    fs::remove_all(tmp, ec);
}

}  // namespace sppoti::app::test

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
