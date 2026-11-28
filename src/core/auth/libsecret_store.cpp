#include <libsecret/secret.h>

#include <iostream>
#include <memory>
#include <nlohmann/json.hpp>

#include "core/auth/secret_store.hpp"

namespace sppoti::core {

LibsecretStore::LibsecretStore(std::string schema_name, std::string account)
    : schema_name_(std::move(schema_name)), account_(std::move(account)) {
    schema_ = secret_schema_new(schema_name_.c_str(), SECRET_SCHEMA_NONE, "account",
                                SECRET_SCHEMA_ATTRIBUTE_STRING, nullptr);
}

LibsecretStore::~LibsecretStore() {
    if (schema_) {
        secret_schema_unref(static_cast<SecretSchema*>(schema_));
    }
}

std::expected<void, AppError> LibsecretStore::store_tokens(const AuthTokens& tokens) {
    nlohmann::json j{{"access_token", tokens.access_token},
                     {"refresh_token", tokens.refresh_token},
                     {"scope", tokens.scope},
                     {"expires_at_epoch", tokens.expires_at_epoch}};
    const std::string payload = j.dump();

    GError* error = nullptr;
    const gboolean ok = secret_password_store_sync(
        static_cast<const SecretSchema*>(schema_), SECRET_COLLECTION_DEFAULT,
        "Sppoti Spotify Tokens", payload.c_str(), nullptr, &error, "account", account_.c_str(),
        nullptr);

    if (!ok) {
        std::string msg = error && error->message ? error->message : "Keyring storage failed";
        if (error) g_error_free(error);
        std::cerr << "[libsecret] Failed to store tokens: " << msg << '\n';
        return std::unexpected(AppError{1010, "Failed to store tokens in keyring: " + msg, false});
    }
    return {};
}

std::expected<AuthTokens, AppError> LibsecretStore::load_tokens() {
    GError* error = nullptr;
    std::unique_ptr<gchar, decltype(&secret_password_free)> pass(
        secret_password_lookup_sync(static_cast<const SecretSchema*>(schema_), nullptr, &error,
                                    "account", account_.c_str(), nullptr),
        &secret_password_free);

    if (error) {
        std::string msg = error->message ? error->message : "Unknown error";
        g_error_free(error);
        std::cerr << "[libsecret] Failed to lookup tokens: " << msg << '\n';
        return std::unexpected(AppError{1011, "Failed to lookup tokens in keyring: " + msg, false});
    }
    if (!pass) {
        return std::unexpected(AppError{1012, "No tokens stored in keyring", false});
    }

    try {
        auto j = nlohmann::json::parse(pass.get());
        if (!j.is_object()) {
            std::cerr << "[libsecret] Corrupt token payload: not a JSON object\n";
            return std::unexpected(AppError{1013, "Corrupt token payload in keyring", false});
        }
        return AuthTokens{
            .access_token = (j.contains("access_token") && j["access_token"].is_string())
                                ? j["access_token"].get<std::string>()
                                : "",
            .refresh_token = (j.contains("refresh_token") && j["refresh_token"].is_string())
                                 ? j["refresh_token"].get<std::string>()
                                 : "",
            .scope = (j.contains("scope") && j["scope"].is_string()) ? j["scope"].get<std::string>()
                                                                     : "",
            .expires_at_epoch =
                (j.contains("expires_at_epoch") && j["expires_at_epoch"].is_number())
                    ? j["expires_at_epoch"].get<int64_t>()
                    : int64_t{0},
        };
    } catch (...) {
        std::cerr << "[libsecret] Failed to parse token payload in keyring\n";
        return std::unexpected(AppError{1013, "Corrupt token payload in keyring", false});
    }
}

std::expected<void, AppError> LibsecretStore::clear_tokens() {
    GError* error = nullptr;
    const gboolean ok =
        secret_password_clear_sync(static_cast<const SecretSchema*>(schema_), nullptr, &error,
                                   "account", account_.c_str(), nullptr);

    if (!ok && error) {
        std::string msg = error->message ? error->message : "Keyring clear failed";
        g_error_free(error);
        std::cerr << "[libsecret] Failed to clear tokens: " << msg << '\n';
        return std::unexpected(AppError{1014, "Failed to clear tokens in keyring: " + msg, false});
    }
    return {};
}

}  // namespace sppoti::core
