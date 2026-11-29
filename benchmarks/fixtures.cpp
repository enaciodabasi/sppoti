#include "fixtures.hpp"

#include <jpeglib.h>
#include <png.h>
#include <unistd.h>

#include <algorithm>
#include <csetjmp>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace sppoti::bench {
namespace {

constexpr std::string_view kWords[] = {"silver", "river", "amber", "night", "copper", "glass"};

}  // namespace

TempDir::TempDir(std::string_view tag) {
    path = std::filesystem::temp_directory_path() /
           ("sppoti_bench_" + std::to_string(static_cast<unsigned>(::getpid())) + "_" +
            std::string(tag));
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
    std::filesystem::create_directories(path, ec);
}

TempDir::~TempDir() {
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
}

core::Track make_track(size_t index) {
    const std::string n = std::to_string(index);
    core::Track track;
    track.id = "t" + n;
    track.uri = "spotify:track:t" + n;
    track.title = std::string(kWords[index % 6]) + " " + n;
    track.artist = std::string(kWords[(index / 6) % 6]) + " artist";
    track.album = "album " + std::to_string(index % 50);
    track.art_url = "https://img.test/" + track.id + ".jpg";
    track.duration_ms = 180000;
    track.album_id = "al" + std::to_string(index % 50);
    track.artist_id = "ar" + std::to_string(index % 20);
    return track;
}

std::vector<core::Track> make_tracks(size_t count) {
    std::vector<core::Track> tracks;
    tracks.reserve(count);
    for (size_t i = 0; i < count; ++i) tracks.push_back(make_track(i));
    return tracks;
}

core::Playlist make_playlist(size_t index, uint32_t track_count) {
    const std::string n = std::to_string(index);
    return core::Playlist{.id = "p" + n,
                          .name = "silver playlist " + n,
                          .owner = "bench",
                          .art_url = "https://img.test/p" + n + ".jpg",
                          .snapshot_id = "snap" + n,
                          .track_count = track_count};
}

core::Album make_album(size_t index) {
    const std::string n = std::to_string(index);
    return core::Album{.id = "al" + n,
                       .uri = "spotify:album:al" + n,
                       .name = "album " + n,
                       .artist = "silver artist",
                       .art_url = "https://img.test/al" + n + ".jpg",
                       .release_date = "2020-01-01",
                       .total_tracks = 10};
}

core::Artist make_artist(size_t index) {
    const std::string n = std::to_string(index);
    return core::Artist{.id = "ar" + n,
                        .uri = "spotify:artist:ar" + n,
                        .name = std::string(kWords[index % 6]) + " artist " + n,
                        .image_url = "https://img.test/ar" + n + ".jpg"};
}

std::expected<void, core::AppError> seed_home(core::LibraryDb& db, size_t count) {
    std::vector<core::Playlist> playlists;
    playlists.reserve(count);
    for (size_t i = 0; i < count; ++i) playlists.push_back(make_playlist(i, 10));
    if (auto r = db.upsert_playlists(playlists); !r) return r;

    auto tracks = make_tracks(count);
    if (auto r = db.upsert_tracks(tracks); !r) return r;

    const size_t recent = std::min<size_t>(count, 30);
    for (size_t i = 0; i < recent; ++i) {
        if (auto r = db.record_recent_play(tracks[i]); !r) return r;
    }

    std::vector<core::Album> albums;
    std::vector<core::Artist> artists;
    albums.reserve(count);
    artists.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        albums.push_back(make_album(i));
        artists.push_back(make_artist(i));
    }
    if (auto r = db.replace_saved_albums(albums); !r) return r;
    return db.replace_followed_artists(artists);
}

std::expected<void, core::AppError> seed_playlist(core::LibraryDb& db, std::string_view playlist_id,
                                                  std::span<const core::Track> tracks) {
    core::Playlist playlist{.id = std::string(playlist_id),
                            .name = "bench playlist",
                            .owner = "bench",
                            .art_url = "https://img.test/playlist.jpg",
                            .snapshot_id = "snap",
                            .track_count = static_cast<uint32_t>(tracks.size())};
    if (auto r = db.upsert_playlists(std::span<const core::Playlist>(&playlist, 1)); !r) return r;
    return db.replace_playlist_tracks(playlist_id, tracks);
}

std::vector<uint8_t> make_solid_png(int width, int height, uint8_t r, uint8_t g, uint8_t b) {
    std::vector<uint8_t> out;
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    png_infop info = png ? png_create_info_struct(png) : nullptr;
    if (!png || !info) return {};
    if (setjmp(png_jmpbuf(png))) {
        png_destroy_write_struct(&png, &info);
        return {};
    }
    png_set_write_fn(
        png, &out,
        [](png_structp p, png_bytep data, size_t len) {
            auto* dest = static_cast<std::vector<uint8_t>*>(png_get_io_ptr(p));
            dest->insert(dest->end(), data, data + len);
        },
        [](png_structp) {});
    png_set_IHDR(png, info, static_cast<png_uint_32>(width), static_cast<png_uint_32>(height), 8,
                 PNG_COLOR_TYPE_RGB, PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT,
                 PNG_FILTER_TYPE_DEFAULT);
    png_write_info(png, info);
    std::vector<png_byte> row(static_cast<size_t>(width) * 3);
    for (int x = 0; x < width; ++x) {
        row[static_cast<size_t>(x) * 3] = r;
        row[static_cast<size_t>(x) * 3 + 1] = g;
        row[static_cast<size_t>(x) * 3 + 2] = b;
    }
    for (int y = 0; y < height; ++y) png_write_row(png, row.data());
    png_write_end(png, info);
    png_destroy_write_struct(&png, &info);
    return out;
}

std::vector<uint8_t> make_solid_jpeg(int width, int height, uint8_t r, uint8_t g, uint8_t b) {
    jpeg_compress_struct cinfo{};
    jpeg_error_mgr jerr{};
    cinfo.err = jpeg_std_error(&jerr);
    jpeg_create_compress(&cinfo);
    unsigned char* mem = nullptr;
    unsigned long mem_size = 0;
    jpeg_mem_dest(&cinfo, &mem, &mem_size);
    cinfo.image_width = static_cast<JDIMENSION>(width);
    cinfo.image_height = static_cast<JDIMENSION>(height);
    cinfo.input_components = 3;
    cinfo.in_color_space = JCS_RGB;
    jpeg_set_defaults(&cinfo);
    jpeg_set_quality(&cinfo, 90, TRUE);
    jpeg_start_compress(&cinfo, TRUE);
    std::vector<uint8_t> row(static_cast<size_t>(width) * 3);
    for (int x = 0; x < width; ++x) {
        row[static_cast<size_t>(x) * 3] = r;
        row[static_cast<size_t>(x) * 3 + 1] = g;
        row[static_cast<size_t>(x) * 3 + 2] = b;
    }
    while (cinfo.next_scanline < cinfo.image_height) {
        JSAMPROW row_ptr = row.data();
        jpeg_write_scanlines(&cinfo, &row_ptr, 1);
    }
    jpeg_finish_compress(&cinfo);
    std::vector<uint8_t> result(mem, mem + mem_size);
    std::free(mem);
    jpeg_destroy_compress(&cinfo);
    return result;
}

std::string make_lrc(size_t line_count) {
    std::string lrc;
    lrc.reserve(line_count * 32);
    for (size_t i = 0; i < line_count; ++i) {
        const uint32_t ms = static_cast<uint32_t>(i * 2000);
        const uint32_t min = ms / 60000;
        const uint32_t sec = (ms / 1000) % 60;
        const uint32_t cs = (ms % 1000) / 10;
        char stamp[16];
        std::snprintf(stamp, sizeof(stamp), "[%02u:%02u.%02u]", min, sec, cs);
        lrc += stamp;
        lrc += "silver line ";
        lrc += std::to_string(i);
        lrc += '\n';
    }
    return lrc;
}

}  // namespace sppoti::bench
