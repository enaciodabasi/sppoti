#include <curl/curl.h>

#include <iostream>
#include <mutex>

#include "core/api/http_client.hpp"

namespace sppoti::core {
namespace {

std::once_flag g_curl_init_flag;

struct ThreadCurlHandle {
    CURL* handle{nullptr};
    ThreadCurlHandle() {
        std::call_once(g_curl_init_flag, []() { curl_global_init(CURL_GLOBAL_DEFAULT); });
        handle = curl_easy_init();
    }
    ~ThreadCurlHandle() {
        if (handle) curl_easy_cleanup(handle);
    }
    ThreadCurlHandle(const ThreadCurlHandle&) = delete;
    ThreadCurlHandle& operator=(const ThreadCurlHandle&) = delete;
};

size_t write_cb(char* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* out = static_cast<std::string*>(userdata);
    const size_t total = size * nmemb;
    out->append(ptr, total);
    return total;
}

size_t header_cb(char* buffer, size_t size, size_t nitems, void* userdata) {
    auto* out = static_cast<std::vector<std::pair<std::string, std::string>>*>(userdata);
    const size_t total = size * nitems;
    std::string line(buffer, total);

    auto colon = line.find(':');
    if (colon != std::string::npos) {
        std::string key = line.substr(0, colon);
        std::string val = line.substr(colon + 1);

        auto trim = [](std::string& s) {
            size_t first = s.find_first_not_of(" \t\r\n");
            size_t last = s.find_last_not_of(" \t\r\n");
            if (first == std::string::npos)
                s.clear();
            else
                s = s.substr(first, last - first + 1);
        };
        trim(key);
        trim(val);
        out->emplace_back(std::move(key), std::move(val));
    }
    return total;
}

int xferinfo_cb(void* clientp, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    const auto* cancelled = static_cast<const std::atomic<bool>*>(clientp);
    return (cancelled && cancelled->load(std::memory_order_acquire)) ? 1 : 0;
}

}  // namespace

CurlHttpClient::CurlHttpClient(long timeout_seconds) : timeout_seconds_(timeout_seconds) {
    std::call_once(g_curl_init_flag, []() { curl_global_init(CURL_GLOBAL_DEFAULT); });
}

void CurlHttpClient::cancel() { cancelled_.store(true, std::memory_order_release); }

std::expected<HttpResponse, AppError> CurlHttpClient::send(const HttpRequest& request) {
    if (cancelled_.load(std::memory_order_acquire)) {
        return std::unexpected(AppError{-1, "HTTP request cancelled", false});
    }
    thread_local ThreadCurlHandle tl_curl;
    CURL* curl = tl_curl.handle;
    if (!curl) {
        return std::unexpected(AppError{1020, "Failed to initialize CURL handle", false});
    }
    curl_easy_reset(curl);

    curl_easy_setopt(curl, CURLOPT_URL, request.url.c_str());
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, timeout_seconds_);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "https,http");
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "https,http");
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, xferinfo_cb);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &cancelled_);

    if (request.method == "POST") {
        curl_easy_setopt(curl, CURLOPT_POST, 1L);
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, request.body.data());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(request.body.size()));
    } else if (request.method == "PUT") {
        curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "PUT");
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, request.body.data());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(request.body.size()));
    } else if (request.method == "DELETE") {
        curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "DELETE");
    } else {
        curl_easy_setopt(curl, CURLOPT_HTTPGET, 1L);
    }

    curl_slist* header_list = nullptr;
    for (const auto& [k, v] : request.headers) {
        std::string h = k + ": " + v;
        header_list = curl_slist_append(header_list, h.c_str());
    }
    if (header_list) {
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, header_list);
    }

    std::string response_body;
    std::vector<std::pair<std::string, std::string>> response_headers;

    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_cb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response_body);
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, header_cb);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &response_headers);

    CURLcode res = curl_easy_perform(curl);
    if (header_list) {
        curl_slist_free_all(header_list);
    }

    if (res != CURLE_OK) {
        std::string err = curl_easy_strerror(res);
        std::cerr << "[http_client] Request failed: " << err << '\n';
        return std::unexpected(
            AppError{static_cast<int32_t>(res), "HTTP request failed: " + err, true});
    }

    long http_code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &http_code);

    return HttpResponse{static_cast<int>(http_code), std::move(response_headers),
                        std::move(response_body)};
}

}  // namespace sppoti::core
