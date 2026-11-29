#include "core/api/lrclib_client.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <nlohmann/json.hpp>

namespace sppoti::core {
namespace {

std::string_view trim_view(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r'))
        s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r'))
        s.remove_suffix(1);
    return s;
}

std::optional<uint32_t> parse_timestamp(std::string_view tag) {
    // Expected: mm:ss.xx or mm:ss.xxx or mm:ss
    const size_t colon = tag.find(':');
    if (colon == std::string_view::npos || colon == 0) return std::nullopt;

    uint32_t mins = 0;
    auto [p1, ec1] = std::from_chars(tag.data(), tag.data() + colon, mins);
    if (ec1 != std::errc{} || p1 != tag.data() + colon) return std::nullopt;

    std::string_view rest = tag.substr(colon + 1);
    const size_t dot = rest.find('.');
    std::string_view sec_str = (dot == std::string_view::npos) ? rest : rest.substr(0, dot);
    if (sec_str.empty()) return std::nullopt;

    uint32_t secs = 0;
    auto [p2, ec2] = std::from_chars(sec_str.data(), sec_str.data() + sec_str.size(), secs);
    if (ec2 != std::errc{} || p2 != sec_str.data() + sec_str.size()) return std::nullopt;

    uint32_t frac_ms = 0;
    if (dot != std::string_view::npos) {
        std::string_view frac = rest.substr(dot + 1);
        if (!frac.empty()) {
            if (frac.size() > 3) frac = frac.substr(0, 3);
            uint32_t val = 0;
            auto [p3, ec3] = std::from_chars(frac.data(), frac.data() + frac.size(), val);
            if (ec3 != std::errc{} || p3 != frac.data() + frac.size()) return std::nullopt;
            if (frac.size() == 1)
                frac_ms = val * 100;
            else if (frac.size() == 2)
                frac_ms = val * 10;
            else
                frac_ms = val;
        }
    }

    return (mins * 60 + secs) * 1000 + frac_ms;
}

std::string get_str(const nlohmann::json& j, const char* key) {
    if (j.contains(key) && j[key].is_string()) return j[key].get<std::string>();
    return {};
}

Lyrics parse_record(const nlohmann::json& j, const std::string& track_id) {
    Lyrics out;
    out.track_id = track_id;
    out.instrumental = j.value("instrumental", false);
    out.synced_lrc = get_str(j, "syncedLyrics");
    out.plain = get_str(j, "plainLyrics");
    if (!out.synced_lrc.empty()) {
        out.synced = LrclibClient::parse_lrc(out.synced_lrc);
    }
    if (!out.instrumental && out.synced.empty() && out.plain.empty()) {
        out.not_found = true;
    }
    return out;
}

}  // namespace

LrclibClient::LrclibClient(std::shared_ptr<IHttpClient> http) : http_(std::move(http)) {}

std::vector<LyricLine> LrclibClient::parse_lrc(std::string_view lrc) {
    std::vector<LyricLine> lines;
    size_t pos = 0;
    while (pos < lrc.size()) {
        size_t nl = lrc.find('\n', pos);
        if (nl == std::string_view::npos) nl = lrc.size();
        std::string_view line = trim_view(lrc.substr(pos, nl - pos));
        pos = nl + 1;
        if (line.empty()) continue;

        std::vector<uint32_t> timestamps;
        size_t cursor = 0;
        while (cursor < line.size() && line[cursor] == '[') {
            const size_t close = line.find(']', cursor + 1);
            if (close == std::string_view::npos) break;
            if (auto ts = parse_timestamp(line.substr(cursor + 1, close - cursor - 1))) {
                timestamps.push_back(*ts);
                cursor = close + 1;
            } else {
                break;
            }
        }

        if (timestamps.empty()) continue;
        std::string_view text = trim_view(line.substr(cursor));
        for (uint32_t ts : timestamps) {
            lines.push_back(LyricLine{ts, std::string(text)});
        }
    }

    std::stable_sort(lines.begin(), lines.end(),
                     [](const LyricLine& a, const LyricLine& b) { return a.time_ms < b.time_ms; });
    return lines;
}

std::expected<Lyrics, AppError> LrclibClient::fetch_lyrics(const Track& track) {
    if (!http_) return std::unexpected(AppError{-1, "No HTTP client", false});
    if (track.title.empty() || track.artist.empty()) {
        Lyrics nf;
        nf.track_id = track.id;
        nf.not_found = true;
        return nf;
    }

    const uint32_t dur_sec = (track.duration_ms + 500) / 1000;
    std::string url = "https://lrclib.net/api/get?track_name=" + url_encode(track.title) +
                      "&artist_name=" + url_encode(track.artist);
    if (!track.album.empty()) url += "&album_name=" + url_encode(track.album);
    if (dur_sec > 0) url += "&duration=" + std::to_string(dur_sec);

    HttpRequest req{"GET", url};
    req.headers.emplace_back("User-Agent", std::string(kUserAgent));
    auto res = http_->send(req);
    if (!res) return std::unexpected(res.error());

    if (res->status_code == 200) {
        try {
            auto j = nlohmann::json::parse(res->body);
            if (j.is_object()) return parse_record(j, track.id);
        } catch (...) {
        }
    }

    // Fallback: /api/search for slight title/album variations (e.g. "- Remastered")
    if (res->status_code == 404) {
        std::string search_url =
            "https://lrclib.net/api/search?track_name=" + url_encode(track.title) +
            "&artist_name=" + url_encode(track.artist);
        HttpRequest sreq{"GET", search_url};
        sreq.headers.emplace_back("User-Agent", std::string(kUserAgent));
        auto sres = http_->send(sreq);
        if (sres && sres->status_code == 200) {
            try {
                auto arr = nlohmann::json::parse(sres->body);
                if (arr.is_array() && !arr.empty()) {
                    const nlohmann::json* best = nullptr;
                    int best_score = -1;
                    for (const auto& item : arr) {
                        if (!item.is_object()) continue;
                        const double d = item.value("duration", 0.0);
                        const double diff = (dur_sec > 0 && d > 0.0)
                                                ? std::abs(d - static_cast<double>(dur_sec))
                                                : 0.0;
                        if (dur_sec > 0 && d > 0.0 && diff > 5.0) continue;

                        const bool has_synced = !get_str(item, "syncedLyrics").empty();
                        const bool has_plain = !get_str(item, "plainLyrics").empty();
                        const bool inst = item.value("instrumental", false);
                        int score = has_synced ? 100 : (has_plain ? 50 : (inst ? 25 : 0));
                        score -= static_cast<int>(diff);
                        if (score > best_score) {
                            best_score = score;
                            best = &item;
                        }
                    }
                    if (best) return parse_record(*best, track.id);
                }
            } catch (...) {
            }
        }
        Lyrics nf;
        nf.track_id = track.id;
        nf.not_found = true;
        return nf;
    }

    return std::unexpected(
        AppError{res->status_code, "LRCLIB HTTP " + std::to_string(res->status_code), true});
}

}  // namespace sppoti::core
