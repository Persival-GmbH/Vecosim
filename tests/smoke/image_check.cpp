// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// Render smoke test helper: fails if an image is blank, i.e. (almost) all pixels have the background color
// of its top-left corner. Catches silent failures such as a NaN in the view matrix, where nothing is rasterized,
// no OpenGL call fails and nothing is logged.

#include <cstdlib>
#include <iostream>

#include <QImage>

namespace {

constexpr int kColorTolerance = 16;
constexpr double kMinimumContentShare = 0.001;

bool DiffersFrom(const QRgb pixel, const QRgb background) {
    return std::abs(qRed(pixel) - qRed(background)) > kColorTolerance || std::abs(qGreen(pixel) - qGreen(background)) > kColorTolerance ||
           std::abs(qBlue(pixel) - qBlue(background)) > kColorTolerance;
}

}  // namespace

int main(int argc, char* argv[]) {
    if (argc != 2) {
        std::cerr << "Usage: image_check <image>\n";
        return EXIT_FAILURE;
    }
    const QImage image(QString::fromLocal8Bit(argv[1]));
    if (image.isNull()) {
        std::cerr << "Cannot load image " << argv[1] << '\n';
        return EXIT_FAILURE;
    }
    const QRgb background = image.pixel(0, 0);
    long long content_pixels = 0;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            content_pixels += DiffersFrom(image.pixel(x, y), background) ? 1 : 0;
        }
    }
    const double share = static_cast<double>(content_pixels) / (static_cast<double>(image.width()) * image.height());
    std::cout << "Content pixels: " << content_pixels << " (" << share * 100.0 << " %)\n";
    if (share < kMinimumContentShare) {
        std::cerr << "The rendered image is blank.\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
