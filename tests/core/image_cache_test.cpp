#include "core/cache/image_cache.hpp"

#include <gtest/gtest.h>
#include <jpeglib.h>

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <future>
#include <optional>
#include <string>
#include <vector>

#include "core/cache/accent_color.hpp"

namespace sppoti::core {
namespace {
namespace fs = std::filesystem;

std::vector<uint8_t> make_test_png(RgbColor c, RgbColor b) {
    auto be32 = [](std::vector<uint8_t>& o, uint32_t v) {
        o.insert(o.end(), {uint8_t(v >> 24), uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v)});
    };
    auto chunk = [&](std::vector<uint8_t>& o, const char t[4], std::vector<uint8_t> d) {
        be32(o, uint32_t(d.size()));
        size_t pos = o.size();
        o.insert(o.end(), t, t + 4), o.insert(o.end(), d.begin(), d.end());
        uint32_t crc = ~0u;
        for (size_t i = pos; i < o.size(); ++i) {
            crc ^= o[i];
            for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xedb88320u & -(crc & 1u));
        }
        be32(o, ~crc);
    };
    std::vector<uint8_t> z{0x78, 0x01, 0x01, 0x10, 0x03, 0xef, 0xfc};
    uint32_t s1 = 1, s2 = 0;
    auto push = [&](uint8_t v) { z.push_back(v), s1 = (s1 + v) % 65521u, s2 = (s2 + s1) % 65521u; };
    for (int y = 0; y < 16; ++y) {
        push(0);
        for (int x = 0; x < 16; ++x) {
            auto p = (x == 0 || y == 0 || x == 15 || y == 15) ? b : c;
            push(p.r), push(p.g), push(p.b);
        }
    }
    be32(z, (s2 << 16) | s1);
    std::vector<uint8_t> png{0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
    chunk(png, "IHDR", {0, 0, 0, 16, 0, 0, 0, 16, 8, 2, 0, 0, 0});
    chunk(png, "IDAT", std::move(z)), chunk(png, "IEND", {});
    return png;
}

std::vector<uint8_t> make_test_jpeg(RgbColor c, int width = 16, int height = 16) {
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
        row[static_cast<size_t>(x) * 3 + 0] = c.r;
        row[static_cast<size_t>(x) * 3 + 1] = c.g;
        row[static_cast<size_t>(x) * 3 + 2] = c.b;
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

class ImageCacheTest : public ::testing::Test {
protected:
    void SetUp() override {
        const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
        dir_ = fs::temp_directory_path() / ("sppoti_img_" + std::string(info->name()));
        fs::remove_all(dir_);
        fs::create_directories(dir_);
    }
    void TearDown() override {
        std::error_code ec;
        fs::remove_all(dir_, ec);
    }
    fs::path dir_;
};

TEST_F(ImageCacheTest, AC2_ConcurrentDeduplication) {
    const auto png = make_test_png({210, 45, 70}, {10, 10, 10});
    std::atomic<int> fetches{0};
    std::promise<void> started, gate;
    auto gate_f = gate.get_future().share();
    ImageCache cache(dir_, [&](std::string_view) -> std::expected<std::vector<uint8_t>, AppError> {
        if (fetches.fetch_add(1) == 0) started.set_value();
        gate_f.wait();
        return png;
    });
    std::vector<std::future<std::expected<CachedImage, AppError>>> futs;
    for (int i = 0; i < 8; ++i) futs.push_back(cache.get_async("https://img.test/a.png"));
    started.get_future().wait(), gate.set_value();
    std::optional<RgbColor> accent;
    for (auto& f : futs) {
        auto r = f.get();
        ASSERT_TRUE(r.has_value()) << r.error().message;
        EXPECT_EQ(r->bytes, png);
        if (!accent) accent = r->accent_color;
        EXPECT_EQ(r->accent_color, *accent);
    }
    EXPECT_EQ(fetches.load(), 1);
    ASSERT_TRUE(accent.has_value());
    EXPECT_NE(*accent, kDefaultAccentColor);
    EXPECT_GT(accent->r, 150);
}

TEST_F(ImageCacheTest, AC2_DiskPersistenceAndLruEviction) {
    const auto p1 = make_test_png({220, 40, 40}, {10, 10, 10}),
               p2 = make_test_png({40, 220, 40}, {10, 10, 10}),
               p3 = make_test_png({40, 40, 220}, {10, 10, 10});
    const size_t cap = p1.size() * 2 + 64;
    std::atomic<int> fetches{0};
    auto fetch = [&](std::string_view u) -> std::expected<std::vector<uint8_t>, AppError> {
        ++fetches;
        return u == "u1" ? p1 : (u == "u2" ? p2 : p3);
    };
    std::optional<RgbColor> p1_accent, p3_accent;
    {
        ImageCache c(dir_, fetch, cap);
        auto r1 = c.get_async("u1").get(), r2 = c.get_async("u2").get();
        ASSERT_TRUE(r1.has_value() && r2.has_value());
        EXPECT_NE(r1->accent_color, kDefaultAccentColor);
        EXPECT_GT(r1->accent_color.r, 150);
        EXPECT_NE(r2->accent_color, kDefaultAccentColor);
        EXPECT_GT(r2->accent_color.g, 150);
        p1_accent = r1->accent_color;

        auto r1_hit = c.get_async("u1").get(), r3 = c.get_async("u3").get();
        ASSERT_TRUE(r1_hit.has_value() && r3.has_value());
        EXPECT_EQ(r1_hit->accent_color, *p1_accent);
        EXPECT_NE(r3->accent_color, kDefaultAccentColor);
        EXPECT_GT(r3->accent_color.b, 150);
        p3_accent = r3->accent_color;

        EXPECT_LE(c.disk_usage_bytes(), cap);
        EXPECT_EQ(fetches.load(), 3);
    }
    fetches = 0;
    ImageCache reopened(dir_, fetch, cap);
    auto r1 = reopened.get_async("u1").get(), r3 = reopened.get_async("u3").get();
    ASSERT_TRUE(r1.has_value() && r3.has_value());
    EXPECT_TRUE(r1->bytes == p1 && r3->bytes == p3 && fetches.load() == 0);
    EXPECT_EQ(r1->accent_color, *p1_accent);
    EXPECT_EQ(r3->accent_color, *p3_accent);
    EXPECT_NE(r1->accent_color, kDefaultAccentColor);
    EXPECT_NE(r3->accent_color, kDefaultAccentColor);
    EXPECT_TRUE(reopened.get_async("u2").get().has_value() && fetches.load() == 1);
}

TEST_F(ImageCacheTest, AC2_MaxDiskBytesZeroDisablesDiskCache) {
    const auto png = make_test_png({200, 50, 50}, {10, 10, 10});
    std::atomic<int> fetches{0};
    auto fetch = [&](std::string_view) -> std::expected<std::vector<uint8_t>, AppError> {
        ++fetches;
        return png;
    };
    ImageCache c(dir_, fetch, 0);
    auto r = c.get_async("zero_cap").get();
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(c.disk_usage_bytes(), 0u);
    bool has_img = false;
    for (const auto& e : fs::directory_iterator(dir_)) {
        if (e.path().extension() == ".img") has_img = true;
    }
    EXPECT_FALSE(has_img);
}

TEST_F(ImageCacheTest, AC3_AccentColorExtractionAndCorruptFallback) {
    const auto vivid = make_test_png({220, 40, 60}, {12, 12, 12});
    auto accent = extract_accent_color(vivid);
    ASSERT_TRUE(accent.has_value());
    EXPECT_TRUE(accent->r > 180 && accent->g < 80 && accent->b < 100);
    EXPECT_EQ(extract_accent_color(vivid), accent);

    const auto vivid_jpg = make_test_jpeg({35, 215, 55});
    auto accent_jpg = extract_accent_color(vivid_jpg);
    ASSERT_TRUE(accent_jpg.has_value());
    EXPECT_TRUE(accent_jpg->r < 80 && accent_jpg->g > 160 && accent_jpg->b < 80);

    auto trunc_jpg = vivid_jpg;
    trunc_jpg.resize(trunc_jpg.size() / 3);
    EXPECT_FALSE(extract_accent_color(trunc_jpg).has_value());

    const std::vector<uint8_t> corrupt_jpg{0xff, 0xd8, 0xff, 0x01, 0x02, 0x03};
    EXPECT_FALSE(extract_accent_color(corrupt_jpg).has_value());

    auto r_jpg = ImageCache(dir_ / "jpg_ok",
                            [&](std::string_view) {
                                return std::expected<std::vector<uint8_t>, AppError>{vivid_jpg};
                            })
                     .get_async("cover.jpg")
                     .get();
    ASSERT_TRUE(r_jpg.has_value());
    EXPECT_EQ(r_jpg->accent_color, *accent_jpg);
    EXPECT_NE(r_jpg->accent_color, kDefaultAccentColor);

    const std::vector<uint8_t> corrupt{0x00, 0xff, 0x13, 0x37, 0x42};
    EXPECT_FALSE(extract_accent_color(corrupt).has_value());
    auto rb = ImageCache(dir_ / "bad",
                         [&](std::string_view) {
                             return std::expected<std::vector<uint8_t>, AppError>{corrupt};
                         })
                  .get_async("bad")
                  .get();
    ASSERT_TRUE(rb.has_value());
    EXPECT_TRUE(rb->bytes == corrupt && rb->accent_color == kDefaultAccentColor);

    const auto rec = dir_ / "recover";
    fs::create_directories(rec);
    std::atomic<int> fetches{0};
    auto ok_fetch = [&](std::string_view) -> std::expected<std::vector<uint8_t>, AppError> {
        ++fetches;
        return vivid;
    };
    ASSERT_TRUE(ImageCache(rec, ok_fetch).get_async("rec").get().has_value());
    bool saw_img = false;
    for (const auto& e : fs::directory_iterator(rec)) {
        if (e.path().extension() == ".img") {
            saw_img = true;
            fs::resize_file(e.path(), 3);
            auto r = ImageCache(rec, ok_fetch).get_async("rec").get();
            ASSERT_TRUE(r.has_value() && r->bytes == vivid && fetches.load() == 2);
            fs::remove(e.path());
            break;
        }
    }
    ASSERT_TRUE(saw_img);
    auto r2 = ImageCache(rec, ok_fetch).get_async("rec").get();
    ASSERT_TRUE(r2.has_value() && r2->bytes == vivid && fetches.load() == 3);
}

TEST_F(ImageCacheTest, CancelDropsQueuedWorkAndResolvesPendingFutures) {
    std::atomic<int> fetches{0};
    auto slow_fetch = [&](std::string_view) -> std::expected<std::vector<uint8_t>, AppError> {
        ++fetches;
        std::this_thread::sleep_for(std::chrono::milliseconds(80));
        return std::unexpected(AppError{-1, "slow", true});
    };
    ImageCache cache(dir_ / "cancel_test", slow_fetch, 1024 * 1024, 1024 * 1024, 1);
    auto f1 = cache.get_async("url1");
    auto f2 = cache.get_async("url2");
    auto f3 = cache.get_async("url3");

    cache.cancel();

    auto r2 = f2.get();
    auto r3 = f3.get();
    EXPECT_FALSE(r2.has_value());
    EXPECT_FALSE(r3.has_value());
    auto r4 = cache.get_async("url4").get();
    EXPECT_FALSE(r4.has_value());
    (void)f1.get();
    EXPECT_LE(fetches.load(), 1);
}

}  // namespace
}  // namespace sppoti::core
