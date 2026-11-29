#include "core/api/lrclib_client.hpp"

#include <gtest/gtest.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/cache/library_db.hpp"

namespace sppoti::core::test {
namespace {

class FakeHttpClient : public IHttpClient {
public:
    using Handler = std::function<std::expected<HttpResponse, AppError>(const HttpRequest&)>;
    explicit FakeHttpClient(Handler h) : handler_(std::move(h)) {}

    std::expected<HttpResponse, AppError> send(const HttpRequest& req) override {
        requests.push_back(req);
        return handler_(req);
    }

    std::vector<HttpRequest> requests;

private:
    Handler handler_;
};

}  // namespace

TEST(LrclibClientTest, ParsesStandardAndMultiTimestampLrc) {
    const std::string lrc =
        "[ti:Song Title]\n"
        "[00:05.50] First line\n"
        "[00:12.345] Second line\n"
        "[00:20.00][01:00.25] Repeated chorus\n"
        "invalid line without timestamp\n"
        "[00:10.0] Earlier out-of-order line\n";

    auto lines = LrclibClient::parse_lrc(lrc);
    ASSERT_EQ(lines.size(), 5u);

    EXPECT_EQ(lines[0].time_ms, 5500u);
    EXPECT_EQ(lines[0].text, "First line");

    EXPECT_EQ(lines[1].time_ms, 10000u);
    EXPECT_EQ(lines[1].text, "Earlier out-of-order line");

    EXPECT_EQ(lines[2].time_ms, 12345u);
    EXPECT_EQ(lines[2].text, "Second line");

    EXPECT_EQ(lines[3].time_ms, 20000u);
    EXPECT_EQ(lines[3].text, "Repeated chorus");

    EXPECT_EQ(lines[4].time_ms, 60250u);
    EXPECT_EQ(lines[4].text, "Repeated chorus");
}

TEST(LrclibClientTest, FetchesExactMatchWithUserAgent) {
    auto http = std::make_shared<FakeHttpClient>([](const HttpRequest&) {
        return HttpResponse{
            200,
            {},
            R"({"instrumental":false,"syncedLyrics":"[00:01.00] Hello\n[00:03.50] World","plainLyrics":"Hello\nWorld"})"};
    });

    LrclibClient client(http);
    Track t{.id = "t1",
            .title = "The Chain",
            .artist = "Fleetwood Mac",
            .album = "Rumours",
            .duration_ms = 270000};
    auto res = client.fetch_lyrics(t);
    ASSERT_TRUE(res.has_value());
    EXPECT_FALSE(res->not_found);
    EXPECT_FALSE(res->instrumental);
    ASSERT_EQ(res->synced.size(), 2u);
    EXPECT_EQ(res->synced[0].time_ms, 1000u);
    EXPECT_EQ(res->synced[1].text, "World");

    ASSERT_EQ(http->requests.size(), 1u);
    EXPECT_NE(http->requests[0].url.find("https://lrclib.net/api/get?"), std::string::npos);
    bool has_ua = false;
    for (const auto& [k, v] : http->requests[0].headers) {
        if (k == "User-Agent" && v == LrclibClient::kUserAgent) has_ua = true;
    }
    EXPECT_TRUE(has_ua);
}

TEST(LrclibClientTest, FallsBackToSearchOn404AndHandlesInstrumental) {
    auto http = std::make_shared<FakeHttpClient>([](const HttpRequest& req) {
        if (req.url.find("/api/get") != std::string::npos) {
            return HttpResponse{404, {}, "{}"};
        }
        return HttpResponse{
            200,
            {},
            R"([{"duration":181,"instrumental":true,"syncedLyrics":null,"plainLyrics":null}])"};
    });

    LrclibClient client(http);
    Track t{.id = "t2", .title = "Orion", .artist = "Metallica", .duration_ms = 180000};
    auto res = client.fetch_lyrics(t);
    ASSERT_TRUE(res.has_value());
    EXPECT_TRUE(res->instrumental);
    EXPECT_FALSE(res->not_found);
    EXPECT_EQ(http->requests.size(), 2u);
}

TEST(LrclibClientTest, PersistsAndReloadsLyricsInLibraryDb) {
    auto db_res = LibraryDb::open(":memory:");
    ASSERT_TRUE(db_res.has_value());

    Lyrics lyr;
    lyr.track_id = "track_cache_1";
    lyr.synced_lrc = "[00:02.00] Cached line";
    lyr.plain = "Cached line";
    ASSERT_TRUE(db_res->save_lyrics(lyr).has_value());

    auto loaded = db_res->load_lyrics("track_cache_1");
    ASSERT_TRUE(loaded.has_value());
    ASSERT_TRUE(loaded->has_value());
    EXPECT_EQ((*loaded)->track_id, "track_cache_1");
    ASSERT_EQ((*loaded)->synced.size(), 1u);
    EXPECT_EQ((*loaded)->synced[0].time_ms, 2000u);
    EXPECT_EQ((*loaded)->synced[0].text, "Cached line");
}

}  // namespace sppoti::core::test
