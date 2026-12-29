// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "nexforge/core/result.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

namespace nf {

/// 8-bit RGBA image, sRGB-encoded, rows top to bottom with no padding.
struct Image {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> pixels;

    [[nodiscard]] std::array<std::uint8_t, 4> at(std::uint32_t x, std::uint32_t y) const;
};

/// What a surface shows beyond the edge of a picture.
enum class Wrap { Clamp, Repeat, Mirror };

/// Images larger than this in either direction are refused.
inline constexpr std::uint32_t max_image_size = 16384;

/// Reads a PNG or JPEG file. Safe for files from strangers: damaged ones are errors.
[[nodiscard]] Result<Image> decode_image(std::span<const std::uint8_t> file);

/// Encodes a PNG. The data is stored without compression, which keeps this
/// small and dependency-free. It is meant for screenshots and tests.
[[nodiscard]] Result<std::vector<std::uint8_t>> encode_png(const Image& image);

[[nodiscard]] Status write_png(const std::filesystem::path& path, const Image& image);

} // namespace nf
