#pragma once

#include <atomic>
#include <expected>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/types.hpp"

namespace sppoti::core {

inline std::string url_encode(std::string_view value) {
    std::string encoded;
    for (unsigned char c : value) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') {
            encoded.push_back(static_cast<char>(c));
        } else {
            char buf[4];
            std::snprintf(buf, sizeof(buf), "%%%02X", c);
            encoded.append(buf);
        }
    }
    return encoded;
}

struct HttpRequest {
    std::string method{"GET"};
    std::string url{};
    std::vector<std::pair<std::string, std::string>> headers{};
    std::string body{};
    bool operator==(const HttpRequest&) const = default;
};

struct HttpResponse {
    int status_code{0};
    std::vector<std::pair<std::string, std::string>> headers{};
    std::string body{};
    bool operator==(const HttpResponse&) const = default;
};

class IHttpClient {
public:
    virtual ~IHttpClient() = default;
    virtual std::expected<HttpResponse, AppError> send(const HttpRequest& request) = 0;
    virtual void cancel() {}
};

class CurlHttpClient : public IHttpClient {
public:
    explicit CurlHttpClient(long timeout_seconds = 30);
    ~CurlHttpClient() override = default;

    std::expected<HttpResponse, AppError> send(const HttpRequest& request) override;
    void cancel() override;

private:
    long timeout_seconds_{30};
    std::atomic<bool> cancelled_{false};
};

}  // namespace sppoti::core
