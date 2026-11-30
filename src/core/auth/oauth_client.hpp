#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <expected>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

#include "core/api/http_client.hpp"
#include "core/auth/secret_store.hpp"
#include "core/types.hpp"

namespace sppoti::core {

class OAuthClient {
public:
    static std::string generate_code_verifier();
    static std::string compute_code_challenge(std::string_view verifier);
    static std::string generate_csrf_state();
    static std::string resolve_client_id();

    OAuthClient(std::string client_id, std::shared_ptr<IHttpClient> http,
                std::shared_ptr<ISecretStore> store, uint16_t loopback_port = 43821);

    OAuthClient(std::shared_ptr<IHttpClient> http, std::shared_ptr<ISecretStore> store,
                uint16_t loopback_port = 43821);

    std::string build_authorization_url(std::string_view state,
                                        std::string_view code_challenge) const;

    std::expected<std::string, AppError> listen_for_code(
        std::string_view expected_state,
        std::chrono::milliseconds timeout = std::chrono::milliseconds(180000),
        std::function<void(uint16_t bound_port)> on_listening = nullptr);

    std::expected<AuthTokens, AppError> exchange_code(std::string_view code,
                                                      std::string_view code_verifier);

    std::expected<AuthTokens, AppError> refresh_tokens(std::string_view failed_token = "");

    std::expected<AuthTokens, AppError> login(
        std::chrono::milliseconds timeout = std::chrono::milliseconds(180000),
        std::function<void(const std::string& auth_url)> on_auth_url = nullptr);

    std::expected<std::string, AppError> get_access_token();
    std::expected<AuthTokens, AppError> load_tokens();
    std::expected<void, AppError> clear_tokens();
    void cancel();

private:
    std::expected<AuthTokens, AppError> do_refresh();
    std::expected<AuthTokens, AppError> parse_and_store_tokens(const std::string& body,
                                                               std::string fallback_rt,
                                                               std::string fallback_scope);

    std::string client_id_;
    std::shared_ptr<IHttpClient> http_;
    std::shared_ptr<ISecretStore> store_;
    uint16_t loopback_port_{43821};

    std::mutex refresh_mutex_;
    std::condition_variable refresh_cv_;
    bool refreshing_{false};
    std::expected<AuthTokens, AppError> last_refresh_result_{
        std::unexpected(AppError{0, "", false})};

    mutable std::mutex tokens_mutex_;
    std::optional<AuthTokens> cached_tokens_;
    std::atomic<bool> cancelled_{false};
};

}  // namespace sppoti::core
