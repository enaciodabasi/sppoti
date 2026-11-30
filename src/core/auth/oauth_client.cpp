#include "core/auth/oauth_client.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>

namespace sppoti::core {
namespace {

struct SocketGuard {
    int fd{-1};
    SocketGuard() = default;
    explicit SocketGuard(int f) : fd(f) {}
    ~SocketGuard() {
        if (fd >= 0) close(fd);
    }
    SocketGuard(const SocketGuard&) = delete;
    SocketGuard& operator=(const SocketGuard&) = delete;
    SocketGuard(SocketGuard&& o) noexcept : fd(o.fd) { o.fd = -1; }
    SocketGuard& operator=(SocketGuard&& o) noexcept {
        if (this != &o) {
            if (fd >= 0) close(fd);
            fd = o.fd;
            o.fd = -1;
        }
        return *this;
    }
    int get() const { return fd; }
};

std::string url_decode(std::string_view value) {
    std::string decoded;
    decoded.reserve(value.size());
    for (size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '+') {
            decoded.push_back(' ');
        } else if (value[i] == '%' && i + 2 < value.size()) {
            char hex[3] = {value[i + 1], value[i + 2], '\0'};
            char* end = nullptr;
            long byte_val = std::strtol(hex, &end, 16);
            if (end == hex + 2) {
                decoded.push_back(static_cast<char>(byte_val));
                i += 2;
                continue;
            }
            decoded.push_back(value[i]);
        } else {
            decoded.push_back(value[i]);
        }
    }
    return decoded;
}

std::string random_string(std::string_view chars, size_t len) {
    if (chars.empty() || len == 0) return "";
    std::string s;
    s.reserve(len);
    const size_t n = chars.size();
    const unsigned int limit = 256 - (256 % n);
    while (s.size() < len) {
        unsigned char buf[64];
        if (RAND_bytes(buf, sizeof(buf)) != 1) {
            std::cerr << "[oauth] RAND_bytes failed\n";
            break;
        }
        for (size_t i = 0; i < sizeof(buf) && s.size() < len; ++i) {
            if (buf[i] < limit) {
                s.push_back(chars[buf[i] % n]);
            }
        }
    }
    return s;
}

}  // namespace

std::string OAuthClient::generate_code_verifier() {
    return random_string("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~", 64);
}

std::string OAuthClient::compute_code_challenge(std::string_view verifier) {
    unsigned char hash[SHA256_DIGEST_LENGTH];
    SHA256(reinterpret_cast<const unsigned char*>(verifier.data()), verifier.size(), hash);

    static constexpr char kBase64Url[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string result;
    result.reserve(43);

    for (size_t i = 0; i < 30; i += 3) {
        uint32_t t = (static_cast<uint32_t>(hash[i]) << 16) |
                     (static_cast<uint32_t>(hash[i + 1]) << 8) | static_cast<uint32_t>(hash[i + 2]);
        result.push_back(kBase64Url[(t >> 18) & 0x3F]);
        result.push_back(kBase64Url[(t >> 12) & 0x3F]);
        result.push_back(kBase64Url[(t >> 6) & 0x3F]);
        result.push_back(kBase64Url[t & 0x3F]);
    }
    uint32_t rem = (static_cast<uint32_t>(hash[30]) << 16) | (static_cast<uint32_t>(hash[31]) << 8);
    result.push_back(kBase64Url[(rem >> 18) & 0x3F]);
    result.push_back(kBase64Url[(rem >> 12) & 0x3F]);
    result.push_back(kBase64Url[(rem >> 6) & 0x3F]);
    return result;
}

std::string OAuthClient::generate_csrf_state() {
    return random_string("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789", 32);
}

std::string OAuthClient::resolve_client_id() {
    if (const char* env = std::getenv("SPPOTI_CLIENT_ID"); env && *env) return env;

    std::filesystem::path cfg;
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && *xdg) {
        cfg = std::filesystem::path(xdg);
    } else if (const char* home = std::getenv("HOME"); home && *home) {
        cfg = std::filesystem::path(home) / ".config";
    } else {
        return "";
    }

    std::ifstream f(cfg / "sppoti" / "config.toml");
    if (!f.is_open()) return "";

    std::string line;
    while (std::getline(f, line)) {
        if (auto comment_pos = line.find('#'); comment_pos != std::string::npos) {
            line = line.substr(0, comment_pos);
        }
        if (auto pos = line.find("client_id"); pos != std::string::npos) {
            std::string_view prefix(line.data(), pos);
            if (prefix.find_first_not_of(" \t") != std::string_view::npos) {
                continue;
            }
            if (auto eq = line.find('=', pos); eq != std::string::npos) {
                std::string v = line.substr(eq + 1);
                auto first = v.find_first_not_of(" \t\r\n\"'");
                auto last = v.find_last_not_of(" \t\r\n\"'");
                if (first != std::string::npos && last >= first) {
                    return v.substr(first, last - first + 1);
                }
            }
        }
    }
    return "";
}

OAuthClient::OAuthClient(std::string client_id, std::shared_ptr<IHttpClient> http,
                         std::shared_ptr<ISecretStore> store, uint16_t loopback_port)
    : client_id_(std::move(client_id)),
      http_(std::move(http)),
      store_(std::move(store)),
      loopback_port_(loopback_port) {}

OAuthClient::OAuthClient(std::shared_ptr<IHttpClient> http, std::shared_ptr<ISecretStore> store,
                         uint16_t loopback_port)
    : client_id_(resolve_client_id()),
      http_(std::move(http)),
      store_(std::move(store)),
      loopback_port_(loopback_port) {}

std::string OAuthClient::build_authorization_url(std::string_view state,
                                                 std::string_view code_challenge) const {
    const std::string redirect = "http://127.0.0.1:" + std::to_string(loopback_port_) + "/callback";
    const std::string scopes =
        "user-read-private user-read-email user-library-read user-library-modify "
        "user-follow-read playlist-read-private playlist-read-collaborative "
        "playlist-modify-private playlist-modify-public streaming";

    return "https://accounts.spotify.com/authorize?response_type=code&client_id=" +
           url_encode(client_id_) + "&scope=" + url_encode(scopes) +
           "&redirect_uri=" + url_encode(redirect) + "&state=" + url_encode(state) +
           "&code_challenge=" + url_encode(code_challenge) + "&code_challenge_method=S256";
}

std::expected<std::string, AppError> OAuthClient::listen_for_code(
    std::string_view expected_state, std::chrono::milliseconds timeout,
    std::function<void(uint16_t)> on_listening) {
    SocketGuard server(socket(AF_INET, SOCK_STREAM, 0));
    if (server.get() < 0) {
        std::cerr << "[oauth] Failed to create socket\n";
        return std::unexpected(AppError{1002, "Failed to create socket", false});
    }

    int opt = 1;
    setsockopt(server.get(), SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(loopback_port_);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);

    if (bind(server.get(), reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        const int err = errno;
        std::cerr << "[oauth] Failed to bind loopback socket on port " << loopback_port_ << ": "
                  << std::strerror(err) << '\n';
        return std::unexpected(AppError{1003,
                                        "Failed to bind loopback socket on port " +
                                            std::to_string(loopback_port_) + ": " +
                                            std::strerror(err),
                                        false});
    }
    if (listen(server.get(), 1) < 0) {
        std::cerr << "[oauth] Failed to listen on loopback socket\n";
        return std::unexpected(AppError{1004, "Failed to listen on loopback socket", false});
    }

    sockaddr_in bound_addr{};
    socklen_t bound_len = sizeof(bound_addr);
    uint16_t actual_port = loopback_port_;
    if (getsockname(server.get(), reinterpret_cast<sockaddr*>(&bound_addr), &bound_len) == 0) {
        actual_port = ntohs(bound_addr.sin_port);
        loopback_port_ = actual_port;
    }

    if (on_listening) {
        on_listening(actual_port);
    }

    const auto start_time = std::chrono::steady_clock::now();
    const auto end_time = start_time + timeout;

    while (true) {
        if (cancelled_.load(std::memory_order_acquire)) {
            return std::unexpected(AppError{-1, "OAuth cancelled", false});
        }
        const auto now = std::chrono::steady_clock::now();
        if (now >= end_time) {
            std::cerr << "[oauth] Callback wait timed out\n";
            return std::unexpected(AppError{1005, "OAuth callback wait timed out", false});
        }
        auto remaining_ms =
            std::chrono::duration_cast<std::chrono::milliseconds>(end_time - now).count();
        const int slice_ms = static_cast<int>(std::min<int64_t>(remaining_ms, 100));

        pollfd pfd{.fd = server.get(), .events = POLLIN, .revents = 0};
        int poll_ret = poll(&pfd, 1, slice_ms);
        if (poll_ret == 0) {
            continue;
        }
        if (poll_ret < 0) {
            if (errno == EINTR) continue;
            std::cerr << "[oauth] Poll on loopback listener returned " << poll_ret << '\n';
            return std::unexpected(AppError{1006, "OAuth callback wait failed", false});
        }

        sockaddr_in client_addr{};
        socklen_t client_len = sizeof(client_addr);
        SocketGuard client(
            accept(server.get(), reinterpret_cast<sockaddr*>(&client_addr), &client_len));
        if (client.get() < 0) {
            std::cerr << "[oauth] Accept failed on loopback socket\n";
            return std::unexpected(AppError{1007, "Accept error on loopback socket", false});
        }

        const auto now_client = std::chrono::steady_clock::now();
        if (now_client >= end_time) {
            std::cerr << "[oauth] Callback wait timed out before read\n";
            return std::unexpected(AppError{1005, "OAuth callback wait timed out", false});
        }
        auto client_remaining_ms =
            std::chrono::duration_cast<std::chrono::milliseconds>(end_time - now_client).count();

        pollfd cpfd{.fd = client.get(), .events = POLLIN, .revents = 0};
        int cpoll_ret = poll(&cpfd, 1, static_cast<int>(client_remaining_ms));
        if (cpoll_ret <= 0) {
            continue;
        }

        char buf[4096];
        ssize_t bytes = recv(client.get(), buf, sizeof(buf) - 1, 0);
        if (bytes <= 0) {
            continue;
        }
        buf[bytes] = '\0';

        std::string_view req_sv(buf, static_cast<size_t>(bytes));
        size_t line_end = req_sv.find("\r\n");
        if (line_end == std::string_view::npos) line_end = req_sv.find('\n');
        std::string_view req_line = req_sv.substr(0, line_end);

        size_t first_space = req_line.find(' ');
        size_t second_space = (first_space != std::string_view::npos)
                                  ? req_line.find(' ', first_space + 1)
                                  : std::string_view::npos;
        if (first_space == std::string_view::npos || second_space == std::string_view::npos ||
            req_line.substr(0, first_space) != "GET") {
            static constexpr char k400[] =
                "HTTP/1.1 400 Bad Request\r\nContent-Type: text/plain\r\nConnection: "
                "close\r\n\r\nBad Request";
            send(client.get(), k400, sizeof(k400) - 1, 0);
            continue;
        }

        std::string_view target =
            req_line.substr(first_space + 1, second_space - (first_space + 1));
        size_t q_pos = target.find('?');
        std::string_view path =
            (q_pos != std::string_view::npos) ? target.substr(0, q_pos) : target;

        if (path != "/callback") {
            static constexpr char k404[] =
                "HTTP/1.1 404 Not Found\r\nContent-Type: text/plain\r\nConnection: "
                "close\r\n\r\nNot Found";
            send(client.get(), k404, sizeof(k404) - 1, 0);
            continue;
        }

        std::string_view query = (q_pos != std::string_view::npos) ? target.substr(q_pos + 1) : "";
        std::string code, state, error;
        for (size_t start = 0; start < query.size();) {
            size_t amp = query.find('&', start);
            std::string_view p = (amp == std::string_view::npos) ? query.substr(start)
                                                                 : query.substr(start, amp - start);
            if (auto eq = p.find('='); eq != std::string_view::npos) {
                std::string k = url_decode(p.substr(0, eq));
                std::string v = url_decode(p.substr(eq + 1));
                if (k == "code")
                    code = v;
                else if (k == "state")
                    state = v;
                else if (k == "error")
                    error = v;
            }
            if (amp == std::string_view::npos) break;
            start = amp + 1;
        }

        auto respond = [&](int status, const char* body) {
            std::string resp =
                (status == 200)
                    ? "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nConnection: close\r\n\r\n"
                    : "HTTP/1.1 400 Bad Request\r\nContent-Type: text/html\r\nConnection: "
                      "close\r\n\r\n";
            resp += body;
            send(client.get(), resp.data(), resp.size(), 0);
        };

        if (!error.empty()) {
            respond(400, "<html><body><h1>Authentication Failed</h1></body></html>");
            std::cerr << "[oauth] Spotify returned OAuth error\n";
            return std::unexpected(AppError{1009, "Spotify OAuth returned error: " + error, false});
        }
        if (state != expected_state) {
            respond(400, "<html><body><h1>Invalid State</h1></body></html>");
            std::cerr << "[oauth] OAuth state mismatch\n";
            return std::unexpected(AppError{1010, "OAuth CSRF state mismatch", false});
        }
        if (code.empty()) {
            respond(400, "<html><body><h1>Missing Code</h1></body></html>");
            std::cerr << "[oauth] Missing authorization code in callback\n";
            return std::unexpected(AppError{1011, "Missing authorization code in callback", false});
        }

        respond(200,
                "<html><body><h1>Authentication Successful</h1><p>You can close this "
                "window.</p></body></html>");
        return code;
    }
}

std::expected<AuthTokens, AppError> OAuthClient::parse_and_store_tokens(
    const std::string& body, std::string fallback_rt, std::string fallback_scope) {
    try {
        auto j = nlohmann::json::parse(body);
        if (!j.is_object()) {
            std::cerr << "[oauth] Token response is not a JSON object\n";
            return std::unexpected(AppError{1012, "Token response is not a JSON object", false});
        }

        std::string access_token;
        if (j.contains("access_token") && j["access_token"].is_string()) {
            access_token = j["access_token"].get<std::string>();
        }
        if (access_token.empty()) {
            std::cerr << "[oauth] Empty or missing access_token in token response\n";
            return std::unexpected(
                AppError{1012, "Empty or missing access_token in token response", false});
        }

        std::string refresh_token = std::move(fallback_rt);
        if (j.contains("refresh_token") && j["refresh_token"].is_string()) {
            refresh_token = j["refresh_token"].get<std::string>();
        }

        std::string scope = std::move(fallback_scope);
        if (j.contains("scope") && j["scope"].is_string()) {
            scope = j["scope"].get<std::string>();
        }

        int64_t expires_in = 3600;
        if (j.contains("expires_in") && j["expires_in"].is_number()) {
            expires_in = j["expires_in"].get<int64_t>();
        }

        auto now = std::chrono::duration_cast<std::chrono::seconds>(
                       std::chrono::system_clock::now().time_since_epoch())
                       .count();

        AuthTokens tokens{
            .access_token = std::move(access_token),
            .refresh_token = std::move(refresh_token),
            .scope = std::move(scope),
            .expires_at_epoch = now + expires_in,
        };

        if (store_) {
            auto store_res = store_->store_tokens(tokens);
            if (!store_res) return std::unexpected(store_res.error());
        }

        {
            std::lock_guard lock(tokens_mutex_);
            cached_tokens_ = tokens;
        }

        return tokens;
    } catch (const std::exception& e) {
        std::cerr << "[oauth] Failed to parse token response: " << e.what() << '\n';
        return std::unexpected(
            AppError{1012, "Failed to parse token response: " + std::string(e.what()), false});
    }
}

std::expected<AuthTokens, AppError> OAuthClient::exchange_code(std::string_view code,
                                                               std::string_view code_verifier) {
    if (client_id_.empty()) {
        std::cerr << "[oauth] Missing Spotify client ID for token exchange\n";
        return std::unexpected(AppError{1001, "Missing Spotify client ID", false});
    }

    HttpRequest req;
    req.method = "POST";
    req.url = "https://accounts.spotify.com/api/token";
    req.headers = {{"Content-Type", "application/x-www-form-urlencoded"}};
    req.body = "grant_type=authorization_code&client_id=" + url_encode(client_id_) +
               "&code=" + url_encode(code) + "&redirect_uri=" +
               url_encode("http://127.0.0.1:" + std::to_string(loopback_port_) + "/callback") +
               "&code_verifier=" + url_encode(code_verifier);

    auto res = http_->send(req);
    if (!res) return std::unexpected(res.error());
    if (res->status_code != 200) {
        std::cerr << "[oauth] Token exchange failed with HTTP " << res->status_code << '\n';
        return std::unexpected(
            AppError{res->status_code,
                     "Token exchange failed with HTTP " + std::to_string(res->status_code), false});
    }

    return parse_and_store_tokens(res->body, "", "");
}

std::expected<AuthTokens, AppError> OAuthClient::refresh_tokens(std::string_view failed_token) {
    std::unique_lock lock(refresh_mutex_);
    if (!failed_token.empty()) {
        std::lock_guard tlock(tokens_mutex_);
        if (cached_tokens_ && !cached_tokens_->access_token.empty() &&
            cached_tokens_->access_token != failed_token) {
            return *cached_tokens_;
        }
    }

    if (refreshing_) {
        refresh_cv_.wait(lock, [this]() { return !refreshing_; });
        return last_refresh_result_;
    }
    refreshing_ = true;
    lock.unlock();

    struct RefreshGuard {
        std::mutex& mtx;
        std::condition_variable& cv;
        bool& flag;
        bool active{true};
        ~RefreshGuard() {
            if (active) {
                std::lock_guard l(mtx);
                flag = false;
                cv.notify_all();
            }
        }
    } guard{refresh_mutex_, refresh_cv_, refreshing_};

    auto result = do_refresh();

    lock.lock();
    last_refresh_result_ = result;
    refreshing_ = false;
    guard.active = false;
    lock.unlock();
    refresh_cv_.notify_all();

    return result;
}

std::expected<AuthTokens, AppError> OAuthClient::do_refresh() {
    if (client_id_.empty()) {
        std::cerr << "[oauth] Missing Spotify client ID for token refresh\n";
        return std::unexpected(AppError{1001, "Missing Spotify client ID", false});
    }

    std::string rt, old_scope;
    {
        std::lock_guard lock(tokens_mutex_);
        if (cached_tokens_ && !cached_tokens_->refresh_token.empty()) {
            rt = cached_tokens_->refresh_token;
            old_scope = cached_tokens_->scope;
        }
    }
    if (rt.empty() && store_) {
        auto loaded = store_->load_tokens();
        if (loaded && !loaded->refresh_token.empty()) {
            rt = loaded->refresh_token;
            old_scope = loaded->scope;
            std::lock_guard lock(tokens_mutex_);
            cached_tokens_ = *loaded;
        }
    }
    if (rt.empty()) {
        std::cerr << "[oauth] No refresh token available\n";
        return std::unexpected(AppError{1013, "No refresh token available", false});
    }

    HttpRequest req;
    req.method = "POST";
    req.url = "https://accounts.spotify.com/api/token";
    req.headers = {{"Content-Type", "application/x-www-form-urlencoded"}};
    req.body = "grant_type=refresh_token&refresh_token=" + url_encode(rt) +
               "&client_id=" + url_encode(client_id_);

    auto res = http_->send(req);
    if (!res) return std::unexpected(res.error());
    if (res->status_code != 200) {
        std::cerr << "[oauth] Token refresh failed with HTTP " << res->status_code << '\n';
        return std::unexpected(
            AppError{res->status_code,
                     "Token refresh failed with HTTP " + std::to_string(res->status_code), false});
    }

    return parse_and_store_tokens(res->body, std::move(rt), std::move(old_scope));
}

std::expected<AuthTokens, AppError> OAuthClient::login(
    std::chrono::milliseconds timeout, std::function<void(const std::string&)> on_auth_url) {
    if (client_id_.empty()) {
        std::cerr << "[oauth] Spotify client ID is required for authentication\n";
        return std::unexpected(
            AppError{1001, "Spotify client ID is required for authentication", false});
    }

    const std::string verifier = generate_code_verifier();
    const std::string challenge = compute_code_challenge(verifier);
    const std::string state = generate_csrf_state();

    auto on_listening = [&](uint16_t /*bound_port*/) {
        const std::string auth_url = build_authorization_url(state, challenge);
        if (on_auth_url) {
            on_auth_url(auth_url);
        }
    };

    auto code_res = listen_for_code(state, timeout, on_listening);
    if (!code_res) return std::unexpected(code_res.error());

    return exchange_code(*code_res, verifier);
}

std::expected<std::string, AppError> OAuthClient::get_access_token() {
    std::lock_guard lock(tokens_mutex_);
    if (!cached_tokens_ || cached_tokens_->access_token.empty()) {
        if (store_) {
            auto loaded = store_->load_tokens();
            if (loaded) cached_tokens_ = *loaded;
        }
    }
    if (!cached_tokens_ || cached_tokens_->access_token.empty()) {
        return std::unexpected(AppError{1015, "Not authenticated", false});
    }
    return cached_tokens_->access_token;
}

std::expected<AuthTokens, AppError> OAuthClient::load_tokens() {
    std::lock_guard lock(tokens_mutex_);
    if (store_) {
        auto loaded = store_->load_tokens();
        if (loaded) {
            cached_tokens_ = *loaded;
            return *loaded;
        }
        return loaded;
    }
    if (cached_tokens_) return *cached_tokens_;
    return std::unexpected(AppError{1016, "No tokens available", false});
}

std::expected<void, AppError> OAuthClient::clear_tokens() {
    std::lock_guard lock(tokens_mutex_);
    cached_tokens_.reset();
    if (store_) return store_->clear_tokens();
    return {};
}

void OAuthClient::cancel() { cancelled_.store(true, std::memory_order_release); }

}  // namespace sppoti::core
