// SPDX-License-Identifier: Apache-2.0
#include "nexforge/core/image.hpp"

#include <doctest/doctest.h>

#include <cstddef>
#include <string>

namespace {

using Bytes = std::vector<std::uint8_t>;

std::uint32_t read_be32(const Bytes& data, std::size_t at) {
    return (std::uint32_t{data[at]} << 24U) | (std::uint32_t{data[at + 1]} << 16U) |
           (std::uint32_t{data[at + 2]} << 8U) | data[at + 3];
}

/// Returns the data of the first chunk of this type.
Bytes find_chunk(const Bytes& png, const std::string& type) {
    std::size_t at = 8;
    while (at + 8 <= png.size()) {
        const std::size_t size = read_be32(png, at);
        const auto begin = png.begin() + static_cast<std::ptrdiff_t>(at + 8);
        if (std::string(begin - 4, begin) == type) {
            return {begin, begin + static_cast<std::ptrdiff_t>(size)};
        }
        at += size + 12;
    }
    return {};
}

/// Undoes a zlib stream of stored blocks.
Bytes unstore(const Bytes& stream) {
    Bytes out;
    std::size_t at = 2;
    bool last = false;
    while (!last) {
        last = stream[at] == 1;
        const std::size_t size = stream[at + 1] | (std::size_t{stream[at + 2]} << 8U);
        const std::size_t inverse = stream[at + 3] | (std::size_t{stream[at + 4]} << 8U);
        REQUIRE((size ^ inverse) == 0xFFFFU);
        const auto begin = stream.begin() + static_cast<std::ptrdiff_t>(at + 5);
        out.insert(out.end(), begin, begin + static_cast<std::ptrdiff_t>(size));
        at += 5 + size;
    }
    CHECK(at + 4 == stream.size()); // Only the checksum remains.
    return out;
}

nf::Image gradient(std::uint32_t width, std::uint32_t height) {
    nf::Image image{width, height, {}};
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            image.pixels.insert(image.pixels.end(),
                                {static_cast<std::uint8_t>(x), static_cast<std::uint8_t>(y),
                                 static_cast<std::uint8_t>(x ^ y), 255});
        }
    }
    return image;
}

} // namespace

TEST_CASE("PNG output holds the original pixels") {
    // Large enough to need several 64 KiB deflate blocks.
    const nf::Image image = gradient(300, 200);
    const auto png = nf::encode_png(image);
    REQUIRE(png.ok());

    const Bytes header = find_chunk(png.value(), "IHDR");
    REQUIRE(header.size() == 13);
    CHECK(read_be32(header, 0) == 300);
    CHECK(read_be32(header, 4) == 200);

    const Bytes scanlines = unstore(find_chunk(png.value(), "IDAT"));
    REQUIRE(scanlines.size() == (300 * 4 + 1) * 200);
    Bytes pixels;
    for (std::size_t row = 0; row < scanlines.size(); row += 300 * 4 + 1) {
        const auto begin = scanlines.begin() + static_cast<std::ptrdiff_t>(row);
        CHECK(*begin == 0);
        pixels.insert(pixels.end(), begin + 1, begin + 1 + 300 * 4);
    }
    CHECK(pixels == image.pixels);
}

TEST_CASE("PNG ends with the standard IEND chunk and its known checksum") {
    const auto png = nf::encode_png(gradient(1, 1));
    REQUIRE(png.ok());
    const Bytes expected{0, 0, 0, 0, 'I', 'E', 'N', 'D', 0xAE, 0x42, 0x60, 0x82};
    CHECK(Bytes(png.value().end() - 12, png.value().end()) == expected);
}

TEST_CASE("Invalid images are rejected") {
    CHECK_FALSE(nf::encode_png({}).ok());
    CHECK_FALSE(nf::encode_png({2, 2, Bytes(15)}).ok());
    CHECK_FALSE(nf::encode_png({100000, 1, {}}).ok());
}

TEST_CASE("Writing to a folder that does not exist fails") {
    const auto status = nf::write_png("no_such_folder/image.png", gradient(1, 1));
    REQUIRE_FALSE(status.ok());
    CHECK(status.error().code == nf::ErrorCode::Io);
}
