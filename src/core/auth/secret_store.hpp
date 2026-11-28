#pragma once

#include <expected>
#include <string>

#include "core/types.hpp"

namespace sppoti::core {

class ISecretStore {
public:
    virtual ~ISecretStore() = default;
    virtual std::expected<void, AppError> store_tokens(const AuthTokens& tokens) = 0;
    virtual std::expected<AuthTokens, AppError> load_tokens() = 0;
    virtual std::expected<void, AppError> clear_tokens() = 0;
};

class LibsecretStore : public ISecretStore {
public:
    explicit LibsecretStore(std::string schema_name = "dev.sppoti.oauth",
                            std::string account = "default");
    ~LibsecretStore() override;

    LibsecretStore(const LibsecretStore&) = delete;
    LibsecretStore& operator=(const LibsecretStore&) = delete;
    LibsecretStore(LibsecretStore&&) = delete;
    LibsecretStore& operator=(LibsecretStore&&) = delete;

    std::expected<void, AppError> store_tokens(const AuthTokens& tokens) override;
    std::expected<AuthTokens, AppError> load_tokens() override;
    std::expected<void, AppError> clear_tokens() override;

private:
    std::string schema_name_;
    std::string account_;
    void* schema_{nullptr};
};

}  // namespace sppoti::core
