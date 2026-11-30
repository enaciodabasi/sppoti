#include <arpa/inet.h>
#include <gtest/gtest.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "core/api/http_client.hpp"
#include "core/auth/oauth_client.hpp"
#include "core/auth/secret_store.hpp"
#include "core/types.hpp"

namespace sppoti::core {
namespace {

using namespace std::chrono_literals;

class FakeSecretStore : public ISecretStore {
public:
    std::expected<void, AppError> store_tokens(const AuthTokens& tokens) override {
        std::lock_guard lock(mutex_);
        tokens_ = tokens;
        return {};
    }

    std::expected<AuthTokens, AppError> load_tokens() override {
        std::lock_guard lock(mutex_);
        if (!tokens_) {
            return std::unexpected(AppError{-1, "No tokens stored", false});
        }
        return *tokens_;
    }

    std::expected<void, AppError> clear_tokens() override {
        std::lock_guard lock(mutex_);
        tokens_.reset();
        return {};
    }

    void set_tokens(const AuthTokens& tokens) {
        std::lock_guard lock(mutex_);
        tokens_ = tokens;
    }

private:
    std::mutex mutex_;
    std::optional<AuthTokens> tokens_;
};

class FakeHttpClient : public IHttpClient {
public:
    using Handler = std::function<std::expected<HttpResponse, AppError>(const HttpRequest&)>;

    explicit FakeHttpClient(Handler handler = nullptr) : handler_(std::move(handler)) {}

    void set_handler(Handler handler) {
        std::lock_guard lock(mutex_);
        handler_ = std::move(handler);
    }

    std::expected<HttpResponse, AppError> send(const HttpRequest& request) override {
        std::lock_guard lock(mutex_);
        requests_.push_back(request);
        if (handler_) return handler_(request);
        return HttpResponse{200, {}, "{}"};
    }

    std::vector<HttpRequest> requests() const {
        std::lock_guard lock(mutex_);
        return requests_;
    }

private:
    mutable std::mutex mutex_;
    Handler handler_;
    std::vector<HttpRequest> requests_;
};

bool send_http_get(uint16_t port, std::string_view path, std::string* response_out = nullptr) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return false;

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    if (connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        close(fd);
        return false;
    }

    std::string req = "GET " + std::string(path) +
                      " HTTP/1.1\r\nHost: 127.0.0.1:" + std::to_string(port) +
                      "\r\nConnection: close\r\n\r\n";
    if (send(fd, req.data(), req.size(), 0) < 0) {
        close(fd);
        return false;
    }

    if (response_out) {
        char buf[1024];
        ssize_t n = 0;
        response_out->clear();
        while ((n = recv(fd, buf, sizeof(buf) - 1, 0)) > 0) {
            buf[n] = '\0';
            response_out->append(buf, static_cast<size_t>(n));
        }
    }

    close(fd);
    return true;
}

// AC1: PKCE S256 verification with RFC 7636 Appendix B test vector
TEST(OAuthTest, AC1_PkceS256Rfc7636Vector) {
    constexpr std::string_view kVerifier = "dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk";
    constexpr std::string_view kExpectedChallenge = "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM";

    EXPECT_EQ(OAuthClient::compute_code_challenge(kVerifier), kExpectedChallenge);

    const std::string verifier = OAuthClient::generate_code_verifier();
    EXPECT_GE(verifier.size(), 43u);
    EXPECT_LE(verifier.size(), 128u);
    for (char c : verifier) {
        const bool valid = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                           (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' || c == '~';
        EXPECT_TRUE(valid);
    }
}

// AC1: Build authorization URL with required parameters
TEST(OAuthTest, AC1_BuildAuthorizationUrl) {
    auto http = std::make_shared<FakeHttpClient>();
    auto store = std::make_shared<FakeSecretStore>();
    OAuthClient client("test_client_id", http, store, 43821);

    const std::string state = "csrf_state_123";
    const std::string challenge = "test_challenge_abc";
    const std::string url = client.build_authorization_url(state, challenge);

    EXPECT_TRUE(url.starts_with("https://accounts.spotify.com/authorize"));
    EXPECT_NE(url.find("client_id=test_client_id"), std::string::npos);
    EXPECT_NE(url.find("response_type=code"), std::string::npos);
    EXPECT_NE(url.find("state=csrf_state_123"), std::string::npos);
    EXPECT_NE(url.find("code_challenge=test_challenge_abc"), std::string::npos);
    EXPECT_NE(url.find("code_challenge_method=S256"), std::string::npos);
    EXPECT_NE(url.find("127.0.0.1"), std::string::npos);
}

// AC1: Loopback listener accepts valid callback and returns 200 HTML
TEST(OAuthTest, AC1_LoopbackListenerAcceptsValidCallback) {
    auto http = std::make_shared<FakeHttpClient>();
    auto store = std::make_shared<FakeSecretStore>();
    constexpr uint16_t kPort = 43831;
    OAuthClient client("test_client_id", http, store, kPort);

    std::string received_code;
    std::thread listener_thread([&]() {
        auto res = client.listen_for_code("expected_state_abc", 5000ms);
        ASSERT_TRUE(res.has_value());
        received_code = *res;
    });

    std::this_thread::sleep_for(100ms);
    std::string response;
    bool ok =
        send_http_get(kPort, "/callback?code=sp_auth_code_999&state=expected_state_abc", &response);
    EXPECT_TRUE(ok);
    EXPECT_NE(response.find("200 OK"), std::string::npos);

    listener_thread.join();
    EXPECT_EQ(received_code, "sp_auth_code_999");
}

// AC1: Exchange authorization code and persist tokens via ISecretStore
TEST(OAuthTest, AC1_ExchangeCodeAndStoreTokens) {
    auto http = std::make_shared<FakeHttpClient>([](const HttpRequest& req) {
        EXPECT_EQ(req.method, "POST");
        EXPECT_EQ(req.url, "https://accounts.spotify.com/api/token");
        EXPECT_NE(req.body.find("grant_type=authorization_code"), std::string::npos);
        EXPECT_NE(req.body.find("code=code_xyz"), std::string::npos);
        EXPECT_NE(req.body.find("code_verifier=verifier_123"), std::string::npos);

        const std::string json =
            R"({"access_token":"at_111","token_type":"Bearer","expires_in":3600,"refresh_token":"rt_222","scope":"user-read-private"})";
        return HttpResponse{200, {}, json};
    });
    auto store = std::make_shared<FakeSecretStore>();
    OAuthClient client("test_client_id", http, store, 43821);

    auto result = client.exchange_code("code_xyz", "verifier_123");
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->access_token, "at_111");
    EXPECT_EQ(result->refresh_token, "rt_222");

    auto loaded = store->load_tokens();
    ASSERT_TRUE(loaded.has_value());
    EXPECT_EQ(loaded->access_token, "at_111");
    EXPECT_EQ(loaded->refresh_token, "rt_222");
}

// AC1: Silent token refresh updates tokens and persists to store
TEST(OAuthTest, AC1_SilentTokenRefresh) {
    auto store = std::make_shared<FakeSecretStore>();
    store->set_tokens(AuthTokens{"expired_at", "refresh_valid", "scope", 1000});

    auto http = std::make_shared<FakeHttpClient>([](const HttpRequest& req) {
        EXPECT_EQ(req.method, "POST");
        EXPECT_NE(req.body.find("grant_type=refresh_token"), std::string::npos);
        EXPECT_NE(req.body.find("refresh_token=refresh_valid"), std::string::npos);

        const std::string json =
            R"({"access_token":"refreshed_at","token_type":"Bearer","expires_in":3600})";
        return HttpResponse{200, {}, json};
    });

    OAuthClient client("test_client_id", http, store, 43821);
    auto refreshed = client.refresh_tokens();
    ASSERT_TRUE(refreshed.has_value());
    EXPECT_EQ(refreshed->access_token, "refreshed_at");
    EXPECT_EQ(refreshed->refresh_token, "refresh_valid");

    auto loaded = store->load_tokens();
    ASSERT_TRUE(loaded.has_value());
    EXPECT_EQ(loaded->access_token, "refreshed_at");
}

// AC1: Single-flight token refresh coalesces concurrent refresh calls
TEST(OAuthTest, AC1_SingleFlightTokenRefreshRaceSafety) {
    auto store = std::make_shared<FakeSecretStore>();
    store->set_tokens(AuthTokens{"old_at", "rt_concurrent", "scope", 1000});

    std::atomic<int> http_calls{0};
    auto http = std::make_shared<FakeHttpClient>([&](const HttpRequest&) {
        http_calls.fetch_add(1);
        std::this_thread::sleep_for(50ms);
        const std::string json =
            R"({"access_token":"new_concurrent_at","token_type":"Bearer","expires_in":3600})";
        return HttpResponse{200, {}, json};
    });

    OAuthClient client("test_client_id", http, store, 43821);

    constexpr int kThreads = 8;
    std::vector<std::thread> workers;
    std::vector<std::expected<AuthTokens, AppError>> results(kThreads);

    for (int i = 0; i < kThreads; ++i) {
        workers.emplace_back([&, i]() { results[i] = client.refresh_tokens(); });
    }

    for (auto& w : workers) w.join();

    EXPECT_EQ(http_calls.load(), 1);
    for (const auto& res : results) {
        ASSERT_TRUE(res.has_value());
        EXPECT_EQ(res->access_token, "new_concurrent_at");
    }
}

// AC4: Missing client_id returns structured AppError
TEST(OAuthTest, AC4_MissingClientIdReturnsStructuredAppError) {
    auto http = std::make_shared<FakeHttpClient>();
    auto store = std::make_shared<FakeSecretStore>();
    OAuthClient client("", http, store, 43821);

    auto res = client.login(100ms);
    ASSERT_FALSE(res.has_value());
    EXPECT_NE(res.error().code, 0);
    EXPECT_FALSE(res.error().recoverable);
    EXPECT_FALSE(res.error().message.empty());
}

// AC4: CSRF state mismatch rejects callback
TEST(OAuthTest, AC4_CsrfStateMismatchRejectsCallback) {
    auto http = std::make_shared<FakeHttpClient>();
    auto store = std::make_shared<FakeSecretStore>();
    constexpr uint16_t kPort = 43832;
    OAuthClient client("test_client_id", http, store, kPort);

    std::expected<std::string, AppError> result;
    std::thread listener_thread([&]() { result = client.listen_for_code("legit_state", 5000ms); });

    std::this_thread::sleep_for(100ms);
    send_http_get(kPort, "/callback?code=spoofed_code&state=attack_state");

    listener_thread.join();
    ASSERT_FALSE(result.has_value());
    EXPECT_NE(result.error().code, 0);
}

// AC4: Spotify error callback query parameter returns structured AppError
TEST(OAuthTest, AC4_CallbackErrorParamReturnsAppError) {
    auto http = std::make_shared<FakeHttpClient>();
    auto store = std::make_shared<FakeSecretStore>();
    constexpr uint16_t kPort = 43833;
    OAuthClient client("test_client_id", http, store, kPort);

    std::expected<std::string, AppError> result;
    std::thread listener_thread([&]() { result = client.listen_for_code("my_state", 5000ms); });

    std::this_thread::sleep_for(100ms);
    send_http_get(kPort, "/callback?error=access_denied&state=my_state");

    listener_thread.join();
    ASSERT_FALSE(result.has_value());
    EXPECT_NE(result.error().code, 0);
}

// AC4: Token exchange HTTP failure returns structured AppError
TEST(OAuthTest, AC4_TokenExchangeHttpFailureReturnsAppError) {
    auto http = std::make_shared<FakeHttpClient>([](const HttpRequest&) {
        return HttpResponse{500, {}, R"({"error":"internal_server_error"})"};
    });
    auto store = std::make_shared<FakeSecretStore>();
    OAuthClient client("test_client_id", http, store, 43821);

    auto result = client.exchange_code("code_xyz", "verifier_123");
    ASSERT_FALSE(result.has_value());
    EXPECT_NE(result.error().code, 0);
}

// AC4: Never leak secrets or tokens into error messages
TEST(OAuthTest, AC4_NoSecretsLoggedOrLeakedInErrors) {
    const std::string secret_refresh = "super_secret_refresh_token_99999";
    auto store = std::make_shared<FakeSecretStore>();
    store->set_tokens(AuthTokens{"expired_at", secret_refresh, "scope", 1000});

    auto http = std::make_shared<FakeHttpClient>(
        [](const HttpRequest&) { return HttpResponse{400, {}, R"({"error":"invalid_grant"})"}; });

    OAuthClient client("test_client_id", http, store, 43821);
    auto res = client.refresh_tokens();
    ASSERT_FALSE(res.has_value());
    EXPECT_EQ(res.error().message.find(secret_refresh), std::string::npos);
}

// AC1: Non-/callback request receives 404 and does not abort listener before valid callback
TEST(OAuthTest, AC1_NonCallbackRequestReturns404AndDoesNotAbort) {
    auto http = std::make_shared<FakeHttpClient>();
    auto store = std::make_shared<FakeSecretStore>();
    constexpr uint16_t kPort = 43835;
    OAuthClient client("test_client_id", http, store, kPort);

    std::expected<std::string, AppError> result;
    std::thread listener_thread(
        [&]() { result = client.listen_for_code("expected_state_123", 5000ms); });

    std::this_thread::sleep_for(100ms);

    // Send non-/callback request (e.g. favicon)
    std::string non_callback_resp;
    bool ok1 = send_http_get(kPort, "/favicon.ico", &non_callback_resp);
    EXPECT_TRUE(ok1);
    EXPECT_NE(non_callback_resp.find("404 Not Found"), std::string::npos);

    // Send valid callback request
    std::string callback_resp;
    bool ok2 = send_http_get(kPort, "/callback?code=valid_code_789&state=expected_state_123",
                             &callback_resp);
    EXPECT_TRUE(ok2);
    EXPECT_NE(callback_resp.find("200 OK"), std::string::npos);

    listener_thread.join();
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(*result, "valid_code_789");
}

// AC1: login() invokes on_auth_url with valid Spotify authorize URL containing PKCE challenge &
// state
TEST(OAuthTest, AC1_LoginInvokesOnAuthUrlWithValidSpotifyUrl) {
    auto http = std::make_shared<FakeHttpClient>([](const HttpRequest& req) {
        if (req.url == "https://accounts.spotify.com/api/token") {
            const std::string json =
                R"({"access_token":"login_at_123","token_type":"Bearer","expires_in":3600,"refresh_token":"login_rt_456"})";
            return HttpResponse{200, {}, json};
        }
        return HttpResponse{404, {}, "Not found"};
    });
    auto store = std::make_shared<FakeSecretStore>();
    constexpr uint16_t kPort = 43836;
    OAuthClient client("test_client_id", http, store, kPort);

    std::string captured_auth_url;
    std::mutex cv_m;
    std::condition_variable cv;
    bool url_received = false;

    std::expected<AuthTokens, AppError> login_result;
    std::thread login_thread([&]() {
        login_result = client.login(5000ms, [&](const std::string& url) {
            {
                std::lock_guard lock(cv_m);
                captured_auth_url = url;
                url_received = true;
            }
            cv.notify_one();
        });
    });

    {
        std::unique_lock lock(cv_m);
        ASSERT_TRUE(cv.wait_for(lock, 2000ms, [&] { return url_received; }));
    }

    EXPECT_TRUE(captured_auth_url.starts_with("https://accounts.spotify.com/authorize"));
    EXPECT_NE(captured_auth_url.find("client_id=test_client_id"), std::string::npos);
    EXPECT_NE(captured_auth_url.find("response_type=code"), std::string::npos);
    EXPECT_NE(captured_auth_url.find("code_challenge="), std::string::npos);
    EXPECT_NE(captured_auth_url.find("code_challenge_method=S256"), std::string::npos);
    EXPECT_NE(captured_auth_url.find("state="), std::string::npos);

    auto state_pos = captured_auth_url.find("state=");
    ASSERT_NE(state_pos, std::string::npos);
    auto state_end = captured_auth_url.find('&', state_pos);
    std::string state = (state_end != std::string::npos)
                            ? captured_auth_url.substr(state_pos + 6, state_end - (state_pos + 6))
                            : captured_auth_url.substr(state_pos + 6);

    std::string response;
    bool ok = send_http_get(kPort, "/callback?code=mock_code&state=" + state, &response);
    EXPECT_TRUE(ok);
    EXPECT_NE(response.find("200 OK"), std::string::npos);

    login_thread.join();
    ASSERT_TRUE(login_result.has_value());
    EXPECT_EQ(login_result->access_token, "login_at_123");
    EXPECT_EQ(login_result->refresh_token, "login_rt_456");
}

// AC4: Loopback listener with short timeout times out cleanly with structured AppError
TEST(OAuthTest, AC4_LoopbackListenerShortTimeoutTimesOutCleanly) {
    auto http = std::make_shared<FakeHttpClient>();
    auto store = std::make_shared<FakeSecretStore>();
    constexpr uint16_t kPort = 43834;
    OAuthClient client("test_client_id", http, store, kPort);

    auto start = std::chrono::steady_clock::now();
    auto result = client.listen_for_code("state_timeout", 200ms);
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start);

    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error().code, 1005);
    EXPECT_FALSE(result.error().recoverable);
    EXPECT_GE(elapsed.count(), 150);
}

// AC4: Diagnostic stderr logging never leaks access_token or refresh_token
TEST(OAuthTest, AC4_DiagnosticStderrNeverLeaksTokens) {
    const std::string secret_at = "sensitive_access_token_xyz_98765";
    const std::string secret_rt = "sensitive_refresh_token_abc_12345";

    auto store = std::make_shared<FakeSecretStore>();
    store->set_tokens(AuthTokens{secret_at, secret_rt, "scope", 1000});

    auto http = std::make_shared<FakeHttpClient>(
        [](const HttpRequest&) { return HttpResponse{400, {}, R"({"error":"invalid_grant"})"}; });

    OAuthClient client("test_client_id", http, store, 43821);

    std::ostringstream captured_stderr;
    auto* old_buf = std::cerr.rdbuf(captured_stderr.rdbuf());

    auto refresh_res = client.refresh_tokens();
    auto exchange_res = client.exchange_code("code", "verifier");

    std::cerr.rdbuf(old_buf);

    ASSERT_FALSE(refresh_res.has_value());
    ASSERT_FALSE(exchange_res.has_value());

    const std::string err_output = captured_stderr.str();
    EXPECT_EQ(err_output.find(secret_at), std::string::npos);
    EXPECT_EQ(err_output.find(secret_rt), std::string::npos);
}

TEST(OAuthTest, CancelInterruptsListenForCodePromptly) {
    auto http = std::make_shared<FakeHttpClient>();
    auto store = std::make_shared<FakeSecretStore>();
    OAuthClient client("test_client_id", http, store, 0);

    std::atomic<bool> listening{false};
    std::expected<std::string, AppError> result;
    const auto t0 = std::chrono::steady_clock::now();
    std::thread listener([&]() {
        result = client.listen_for_code("state_cancel", 60000ms,
                                        [&](uint16_t) { listening.store(true); });
    });

    while (!listening.load()) std::this_thread::sleep_for(5ms);
    client.cancel();
    listener.join();
    const auto elapsed = std::chrono::steady_clock::now() - t0;

    EXPECT_FALSE(result.has_value());
    EXPECT_LT(elapsed, 2000ms);
}

}  // namespace
}  // namespace sppoti::core
