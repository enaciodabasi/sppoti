#include <memory>
#include <utility>

#include "core/api/http_client.hpp"
#include "core/api/spotify_api.hpp"
#include "core/auth/oauth_client.hpp"
#include "core/auth/secret_store.hpp"
#include "fixtures.hpp"

namespace sppoti::bench {
namespace {

class TokenStore final : public core::ISecretStore {
public:
    std::expected<void, core::AppError> store_tokens(const core::AuthTokens&) override {
        return {};
    }
    std::expected<core::AuthTokens, core::AppError> load_tokens() override {
        return core::AuthTokens{.access_token = "bench-token", .refresh_token = "bench-refresh"};
    }
    std::expected<void, core::AppError> clear_tokens() override { return {}; }
};

class BodyHttp final : public core::IHttpClient {
public:
    explicit BodyHttp(std::string body) : body_(std::move(body)) {}
    std::expected<core::HttpResponse, core::AppError> send(const core::HttpRequest&) override {
        return core::HttpResponse{.status_code = 200, .body = body_};
    }

private:
    std::string body_;
};

std::string playlist_page(size_t count) {
    std::string body;
    body.reserve(count * 240 + 32);
    body += R"({"items":[)";
    for (size_t i = 0; i < count; ++i) {
        if (i != 0) body.push_back(',');
        const std::string n = std::to_string(i);
        body += R"({"track":{"id":"t)";
        body += n;
        body += R"(","uri":"spotify:track:t)";
        body += n;
        body += R"(","name":"silver )";
        body += n;
        body += R"(","duration_ms":180000,"artists":[{"id":"ar1","name":"silver artist"}],)";
        body +=
            R"("album":{"id":"al1","name":"album 1","images":[{"url":"https://img.test/a.jpg"}]}}})";
    }
    body += R"(],"next":null})";
    return body;
}

void BM_ParsePlaylistPage(benchmark::State& state) {
    const size_t n = static_cast<size_t>(state.range(0));
    auto http = std::make_shared<BodyHttp>(playlist_page(n));
    auto store = std::make_shared<TokenStore>();
    auto oauth = std::make_shared<core::OAuthClient>(http, store);
    core::SpotifyApi api(http, oauth);
    auto probe = api.get_playlist_tracks("pl", static_cast<uint32_t>(n));
    if (failed(state, probe, "playlist parse probe")) return;
    if (probe->size() != n) {
        state.SkipWithError("playlist parse size");
        return;
    }
    for (auto _ : state) {
        auto tracks = api.get_playlist_tracks("pl", static_cast<uint32_t>(n));
        if (failed(state, tracks, "get_playlist_tracks")) return;
        benchmark::DoNotOptimize(tracks->size());
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()) * state.range(0));
}
BENCHMARK(BM_ParsePlaylistPage)->Name("spotify_api/parse_playlist_page")->Arg(50)->Arg(100);

}  // namespace
}  // namespace sppoti::bench
