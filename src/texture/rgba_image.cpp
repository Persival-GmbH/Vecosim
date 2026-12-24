// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "texture/rgba_image.h"

#include <algorithm>
#include <limits>

namespace vecosim::texture {

namespace {

constexpr std::uint8_t kOpaque = 255;

// Number of pixels, or no value if the size is invalid or the byte count of the RGBA image would overflow.
std::optional<std::size_t> PixelCount(const int width, const int height) {
    if (width <= 0 || height <= 0) {
        return std::nullopt;
    }
    const auto columns = static_cast<std::size_t>(width);
    const auto rows = static_cast<std::size_t>(height);
    if (columns > std::numeric_limits<std::size_t>::max() / kRgbaBytes / rows) {
        return std::nullopt;
    }
    return columns * rows;
}

}  // namespace

std::optional<RgbaImage> ExpandToRgba(const std::vector<std::uint8_t>& pixels, const int width, const int height, const int components) {
    const auto count = PixelCount(width, height);
    if (!count || components < 1 || components > 4 || pixels.size() < *count * static_cast<std::size_t>(components)) {
        return std::nullopt;
    }
    RgbaImage image {width, height, {}};
    if (components == 4) {
        image.pixels.assign(pixels.begin(), pixels.begin() + static_cast<std::ptrdiff_t>(*count * kRgbaBytes));
        return image;
    }
    image.pixels.resize(*count * kRgbaBytes);
    const auto stride = static_cast<std::size_t>(components);
    for (std::size_t i = 0; i < *count; ++i) {
        const std::uint8_t* source = &pixels[i * stride];
        std::uint8_t* target = &image.pixels[i * kRgbaBytes];
        if (components == 3) {
            target[0] = source[0];
            target[1] = source[1];
            target[2] = source[2];
            target[3] = kOpaque;
        } else {  // gray, or gray and alpha
            target[0] = source[0];
            target[1] = source[0];
            target[2] = source[0];
            target[3] = components == 2 ? source[1] : kOpaque;
        }
    }
    return image;
}

RgbaImage Downsample(const RgbaImage& image) {
    RgbaImage result {std::max(1, image.width / 2), std::max(1, image.height / 2), {}};
    result.pixels.resize(static_cast<std::size_t>(result.width) * static_cast<std::size_t>(result.height) * kRgbaBytes);
    const auto source_width = static_cast<std::size_t>(image.width);
    const auto last_column = static_cast<std::size_t>(image.width - 1);
    const auto last_row = static_cast<std::size_t>(image.height - 1);
    std::size_t target = 0;
    for (std::size_t y = 0; y < static_cast<std::size_t>(result.height); ++y) {
        const std::size_t row0 = std::min(2 * y, last_row) * source_width;
        const std::size_t row1 = std::min(2 * y + 1, last_row) * source_width;
        for (std::size_t x = 0; x < static_cast<std::size_t>(result.width); ++x) {
            const std::size_t column0 = std::min(2 * x, last_column);
            const std::size_t column1 = std::min(2 * x + 1, last_column);
            for (std::size_t channel = 0; channel < kRgbaBytes; ++channel) {
                const unsigned sum = image.pixels[(row0 + column0) * kRgbaBytes + channel] + image.pixels[(row0 + column1) * kRgbaBytes + channel] +
                                     image.pixels[(row1 + column0) * kRgbaBytes + channel] + image.pixels[(row1 + column1) * kRgbaBytes + channel];
                result.pixels[target++] = static_cast<std::uint8_t>((sum + 2U) / 4U);
            }
        }
    }
    return result;
}

bool IsOpaque(const RgbaImage& image) {
    for (std::size_t i = 3; i < image.pixels.size(); i += kRgbaBytes) {
        if (image.pixels[i] != kOpaque) {
            return false;
        }
    }
    return true;
}

int MipLevelCount(const int width, const int height) {
    int extent = std::max({width, height, 1});
    int levels = 1;
    while (extent > 1) {
        extent /= 2;
        ++levels;
    }
    return levels;
}

}  // namespace vecosim::texture
