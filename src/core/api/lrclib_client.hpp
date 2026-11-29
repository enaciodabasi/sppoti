#pragma once

#include <expected>
#include <memory>
#include <string_view>
#include <vector>

#include "core/api/http_client.hpp"
#include "core/types.hpp"

namespace sppoti::core {

class LrclibClient {
public:
    static constexpr std::string_view kUserAgent =
        "Sppoti/0.1.0 (https://github.com/enaciodabasi/sppoti)";

    explicit LrclibClient(std::shared_ptr<IHttpClient> http);

    static std::vector<LyricLine> parse_lrc(std::string_view lrc);

    std::expected<Lyrics, AppError> fetch_lyrics(const Track& track);

private:
    std::shared_ptr<IHttpClient> http_;
};

}  // namespace sppoti::core
