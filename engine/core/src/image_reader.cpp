// SPDX-License-Identifier: Apache-2.0
#include "nexforge/core/image.hpp"

#include <limits>

// Only the two formats that glTF uses. The others would only add ways to be attacked.
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_MAX_DIMENSIONS 16384
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include <stb_image.h>
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace nf {

static_assert(STBI_MAX_DIMENSIONS == max_image_size);

Result<Image> decode_image(std::span<const std::uint8_t> file) {
    if (file.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        return make_error(ErrorCode::InvalidArgument, "The picture is too large");
    }
    const int size = static_cast<int>(file.size());
    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc* pixels = stbi_load_from_memory(file.data(), size, &width, &height, &channels, 4);
    if (pixels == nullptr) {
        return make_error(ErrorCode::InvalidArgument,
                          "This is not a PNG or JPEG picture that can be read ({})",
                          stbi_failure_reason());
    }
    Image image{static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), {}};
    image.pixels.assign(pixels, pixels + std::size_t{image.width} * image.height * 4);
    stbi_image_free(pixels);
    return image;
}

} // namespace nf
