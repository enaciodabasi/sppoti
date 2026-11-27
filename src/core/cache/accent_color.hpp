#pragma once

#include <cstdint>
#include <optional>
#include <span>

namespace sppoti::core {

struct RgbColor {
    uint8_t r{0}, g{0}, b{0};
    bool operator==(const RgbColor&) const = default;
};
inline constexpr RgbColor kDefaultAccentColor{29, 185, 84};
std::optional<RgbColor> extract_accent_color(std::span<const uint8_t> image_bytes);

}  // namespace sppoti::core
