#include "core/cache/accent_color.hpp"

// clang-format off
#include <cstdio>
#include <jpeglib.h>
// clang-format on
#include <png.h>

#include <algorithm>
#include <csetjmp>
#include <cstring>
#include <vector>

namespace sppoti::core {
namespace {

bool decode_png(std::span<const uint8_t> b, std::vector<uint8_t>& rgb, std::vector<png_bytep>& rows,
                uint32_t& w, uint32_t& h) {
    if (b.size() < 8 || png_sig_cmp(b.data(), 0, 8) != 0) return false;
    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    png_infop info = png ? png_create_info_struct(png) : nullptr;
    if (!png || !info || setjmp(png_jmpbuf(png))) {
        if (png) png_destroy_read_struct(&png, info ? &info : nullptr, nullptr);
        return false;
    }
    struct Slice {
        const uint8_t* d;
        size_t n, p;
    } s{b.data(), b.size(), 0};
    png_set_read_fn(png, &s, [](png_structp p, png_bytep out, size_t len) {
        auto* sl = static_cast<Slice*>(png_get_io_ptr(p));
        if (!sl || len > sl->n - sl->p) png_error(p, "eof");
        std::memcpy(out, sl->d + sl->p, len);
        sl->p += len;
    });
    png_read_info(png, info);
    int bd = 0, ct = 0;
    png_get_IHDR(png, info, &w, &h, &bd, &ct, nullptr, nullptr, nullptr);
    if (!w || !h || w > 8192 || h > 8192) png_error(png, "dim");
    if (ct == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(png);
    if (ct == PNG_COLOR_TYPE_GRAY && bd < 8) png_set_expand_gray_1_2_4_to_8(png);
    if (png_get_valid(png, info, PNG_INFO_tRNS)) png_set_tRNS_to_alpha(png);
    if (bd == 16) png_set_strip_16(png);
    if (ct == PNG_COLOR_TYPE_GRAY || ct == PNG_COLOR_TYPE_GRAY_ALPHA) png_set_gray_to_rgb(png);
    if ((ct & PNG_COLOR_MASK_ALPHA) || png_get_valid(png, info, PNG_INFO_tRNS))
        png_set_strip_alpha(png);
    png_set_interlace_handling(png);
    png_read_update_info(png, info);
    const size_t rb = png_get_rowbytes(png, info);
    if (png_get_channels(png, info) != 3 || rb != size_t(w) * 3) png_error(png, "fmt");
    rgb.resize(size_t(h) * rb);
    rows.resize(h);
    for (uint32_t y = 0; y < h; ++y) rows[y] = rgb.data() + size_t(y) * rb;
    png_read_image(png, rows.data());
    png_destroy_read_struct(&png, &info, nullptr);
    return true;
}

bool decode_jpeg(std::span<const uint8_t> b, std::vector<uint8_t>& rgb, uint32_t& w, uint32_t& h) {
    if (b.size() < 3 || b[0] != 0xff || b[1] != 0xd8 || b[2] != 0xff) return false;
    jpeg_decompress_struct c{};
    struct Err {
        jpeg_error_mgr pub;
        jmp_buf env;
    } je{};
    c.err = jpeg_std_error(&je.pub);
    je.pub.error_exit = [](j_common_ptr p) { longjmp(reinterpret_cast<Err*>(p->err)->env, 1); };
    je.pub.emit_message = [](j_common_ptr, int) {};
    if (setjmp(je.env)) {
        jpeg_destroy_decompress(&c);
        return false;
    }
    jpeg_create_decompress(&c);
    jpeg_mem_src(&c, b.data(), static_cast<unsigned long>(b.size()));
    jpeg_read_header(&c, TRUE);
    if (!c.image_width || !c.image_height || c.image_width > 8192 || c.image_height > 8192)
        longjmp(je.env, 1);
    c.out_color_space = JCS_RGB;
    jpeg_start_decompress(&c);
    w = c.output_width, h = c.output_height;
    if (!w || !h || w > 8192 || h > 8192 || c.output_components != 3) longjmp(je.env, 1);
    rgb.resize(size_t(w) * h * 3);
    while (c.output_scanline < h) {
        JSAMPROW row = rgb.data() + size_t(c.output_scanline) * w * 3;
        jpeg_read_scanlines(&c, &row, 1);
    }
    jpeg_finish_decompress(&c);
    jpeg_destroy_decompress(&c);
    return true;
}

}  // namespace

std::optional<RgbColor> extract_accent_color(std::span<const uint8_t> image_bytes) {
    std::vector<uint8_t> rgb;
    std::vector<png_bytep> rows;
    uint32_t w = 0, h = 0;
    if (!decode_png(image_bytes, rgb, rows, w, h) && !decode_jpeg(image_bytes, rgb, w, h))
        return std::nullopt;
    const size_t n_px = size_t(w) * h;
    if (!n_px || rgb.size() < n_px * 3) return std::nullopt;
    struct Bin {
        double w{0};
        uint64_t r{0}, g{0}, b{0}, n{0};
    };
    std::vector<Bin> bins(4096);
    uint64_t ar = 0, ag = 0, ab = 0, an = 0;
    for (size_t i = 0, step = std::max<size_t>(1, n_px / 4096); i < n_px; i += step) {
        const uint8_t r = rgb[i * 3], g = rgb[i * 3 + 1], b = rgb[i * 3 + 2];
        ar += r, ag += g, ab += b, ++an;
        const uint8_t mx = std::max({r, g, b}), mn = std::min({r, g, b});
        const float luma = (0.2126f * r + 0.7152f * g + 0.0722f * b) / 255.0f;
        const float sat = mx ? float(mx - mn) / float(mx) : 0.0f;
        if (mx < 35 || mn > 225 || luma < 0.08f || luma > 0.90f || sat < 0.20f) continue;
        auto& bk = bins[((r >> 4) << 8) | ((g >> 4) << 4) | (b >> 4)];
        bk.w += 1.0 + 2.0 * sat, bk.r += r, bk.g += g, bk.b += b, ++bk.n;
    }
    const Bin* best = nullptr;
    for (const auto& bk : bins)
        if (bk.n && (!best || bk.w > best->w)) best = &bk;
    if (best)
        return RgbColor{uint8_t(best->r / best->n), uint8_t(best->g / best->n),
                        uint8_t(best->b / best->n)};
    if (!an) return kDefaultAccentColor;
    const uint8_t mr = uint8_t(ar / an), mg = uint8_t(ag / an), mb = uint8_t(ab / an);
    return (0.2126f * mr + 0.7152f * mg + 0.0722f * mb) / 255.0f < 0.15f ? kDefaultAccentColor
                                                                         : RgbColor{mr, mg, mb};
}

}  // namespace sppoti::core
