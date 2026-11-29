#pragma once

#include <benchmark/benchmark.h>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <iostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/cache/library_db.hpp"
#include "core/types.hpp"

namespace sppoti::bench {

struct TempDir {
    std::filesystem::path path;
    explicit TempDir(std::string_view tag);
    ~TempDir();
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
};

core::Track make_track(size_t index);
std::vector<core::Track> make_tracks(size_t count);
core::Playlist make_playlist(size_t index, uint32_t track_count);
core::Album make_album(size_t index);
core::Artist make_artist(size_t index);

std::expected<void, core::AppError> seed_home(core::LibraryDb& db, size_t count);
std::expected<void, core::AppError> seed_playlist(core::LibraryDb& db, std::string_view playlist_id,
                                                  std::span<const core::Track> tracks);

std::vector<uint8_t> make_solid_png(int width, int height, uint8_t r, uint8_t g, uint8_t b);
std::vector<uint8_t> make_solid_jpeg(int width, int height, uint8_t r, uint8_t g, uint8_t b);

std::string make_lrc(size_t line_count);

template <typename T>
bool failed(benchmark::State& state, const std::expected<T, core::AppError>& result,
            const char* what) {
    if (result) return false;
    std::cerr << "[sppoti_bench] " << what << ": " << result.error().message << '\n';
    state.SkipWithError(what);
    return true;
}

}  // namespace sppoti::bench
