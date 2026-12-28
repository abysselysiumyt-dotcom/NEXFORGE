// SPDX-License-Identifier: Apache-2.0
#include "nexforge/core/image.hpp"

#include "nexforge/core/log.hpp"

#include <algorithm>
#include <cstddef>
#include <fstream>
#include <span>
#include <string_view>

namespace nf {
namespace {

using Bytes = std::vector<std::uint8_t>;

constexpr std::array<std::uint32_t, 256> make_crc_table() {
    std::array<std::uint32_t, 256> table{};
    for (std::uint32_t n = 0; n < 256; ++n) {
        std::uint32_t c = n;
        for (int bit = 0; bit < 8; ++bit) {
            c = (c & 1U) != 0 ? 0xEDB88320U ^ (c >> 1U) : c >> 1U;
        }
        table[n] = c;
    }
    return table;
}

std::uint32_t crc32(std::span<const std::uint8_t> data) {
    static constexpr auto table = make_crc_table();
    std::uint32_t crc = 0xFFFFFFFFU;
    for (const std::uint8_t byte : data) {
        crc = table[(crc ^ byte) & 0xFFU] ^ (crc >> 8U);
    }
    return ~crc;
}

std::uint32_t adler32(std::span<const std::uint8_t> data) {
    std::uint32_t a = 1;
    std::uint32_t b = 0;
    for (const std::uint8_t byte : data) {
        a = (a + byte) % 65521U;
        b = (b + a) % 65521U;
    }
    return (b << 16U) | a;
}

void append_be32(Bytes &out, std::uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8) {
        out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void append_chunk(Bytes &out, std::string_view type, std::span<const std::uint8_t> data) {
    append_be32(out, static_cast<std::uint32_t>(data.size()));
    const std::size_t checked_from = out.size();
    out.insert(out.end(), type.begin(), type.end());
    out.insert(out.end(), data.begin(), data.end());
    append_be32(out, crc32(std::span(out).subspan(checked_from)));
}

/// Wraps data in a zlib stream made of uncompressed deflate blocks.
Bytes zlib_store(std::span<const std::uint8_t> data) {
    constexpr std::size_t max_block = 65535;
    Bytes out{0x78, 0x01};
    out.reserve(data.size() + (data.size() / max_block + 1) * 5 + 6);
    std::size_t offset = 0;
    do {
        const std::size_t size = std::min(max_block, data.size() - offset);
        const bool last = offset + size == data.size();
        out.push_back(last ? 1 : 0);
        out.push_back(static_cast<std::uint8_t>(size & 0xFFU));
        out.push_back(static_cast<std::uint8_t>(size >> 8U));
        out.push_back(static_cast<std::uint8_t>(~size & 0xFFU));
        out.push_back(static_cast<std::uint8_t>((~size >> 8U) & 0xFFU));
        const auto block = data.subspan(offset, size);
        out.insert(out.end(), block.begin(), block.end());
        offset += size;
    } while (offset < data.size());
    append_be32(out, adler32(data));
    return out;
}

} // namespace

std::array<std::uint8_t, 4> Image::at(std::uint32_t x, std::uint32_t y) const {
    NF_VERIFY(x < width && y < height, "pixel is outside the image");
    const std::size_t i = (static_cast<std::size_t>(y) * width + x) * 4;
    return {pixels[i], pixels[i + 1], pixels[i + 2], pixels[i + 3]};
}

Result<Bytes> encode_png(const Image &image) {
    // Also keeps the IDAT chunk below the format's 2 GiB limit.
    constexpr std::uint32_t max_size = 16384;
    if (image.width == 0 || image.height == 0 || image.width > max_size ||
        image.height > max_size) {
        return make_error(ErrorCode::InvalidArgument, "Cannot encode a {}x{} image as PNG",
                          image.width, image.height);
    }
    const std::size_t row_size = static_cast<std::size_t>(image.width) * 4;
    if (image.pixels.size() != row_size * image.height) {
        return make_error(ErrorCode::InvalidArgument,
                          "A {}x{} image needs {} bytes of pixels but has {}", image.width,
                          image.height, row_size * image.height, image.pixels.size());
    }

    Bytes scanlines;
    scanlines.reserve((row_size + 1) * image.height);
    for (std::size_t y = 0; y < image.height; ++y) {
        scanlines.push_back(0); // Filter type: none.
        const auto row = std::span(image.pixels).subspan(y * row_size, row_size);
        scanlines.insert(scanlines.end(), row.begin(), row.end());
    }

    Bytes header;
    append_be32(header, image.width);
    append_be32(header, image.height);
    // 8 bits per channel, RGBA, default compression and filtering, no interlace.
    header.insert(header.end(), {8, 6, 0, 0, 0});

    Bytes png{0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    append_chunk(png, "IHDR", header);
    append_chunk(png, "sRGB", Bytes{0});
    append_chunk(png, "IDAT", zlib_store(scanlines));
    append_chunk(png, "IEND", {});
    return png;
}

Status write_png(const std::filesystem::path &path, const Image &image) {
    const auto png = encode_png(image);
    if (!png) {
        return png.error();
    }
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char *>(png.value().data()),
               static_cast<std::streamsize>(png.value().size()));
    file.close();
    if (!file) {
        return make_error(ErrorCode::Io, "Cannot write '{}'", display_path(path));
    }
    return {};
}

} // namespace nf
