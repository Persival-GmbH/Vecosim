// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "weather/road_wetness.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace vecosim::weather {

namespace {

/// Water films of the OpenSCENARIO road conditions, as esmini writes them into OSI, in mm.
constexpr double kMoistWaterFilmMm = 0.1;
constexpr double kWetWaterFilmMm = 1.0;
constexpr double kFloodedWaterFilmMm = 10.0;
/// Share of a wet road (1 mm) under puddles.
constexpr double kWetPuddleShare = 0.15;

/// The two octaves of the puddle noise: cell sizes in meters, weights, and a cell offset that decorrelates the second.
constexpr double kCoarseCellMeters = 2.0;
constexpr double kFineCellMeters = 0.5;
constexpr float kCoarseWeight = 0.65F;
constexpr float kFineWeight = 0.35F;
constexpr std::int32_t kFineOffsetX = 1013;
constexpr std::int32_t kFineOffsetY = 7919;

/// Quantiles of the puddle noise in the table, and the grid it is sampled on (about 300 m by 300 m, 150 by 150 coarse
/// cells; the spacing is no multiple of the cells, so the samples do not alias with them).
constexpr std::size_t kQuantileSteps = 256;
constexpr int kTableSamplesPerSide = 512;
constexpr double kTableSpacingMeters = 0.61;

/// The constants of the integer hash (lowbias32 by Chris Wellons), the same as in utils/road_wetness.glsl.
constexpr std::uint32_t kHashX = 0x8da6b343U;
constexpr std::uint32_t kHashY = 0xd8163841U;
constexpr std::uint32_t kMix1 = 0x7feb352dU;
constexpr std::uint32_t kMix2 = 0x846ca68bU;
constexpr int kShift1 = 16;
constexpr int kShift2 = 15;
constexpr int kMantissaShift = 8;
constexpr float kInverse24Bit = 1.0F / 16777216.0F;  // 2^-24: the upper 24 bits as a fraction

/// Value noise of one octave: bilinear interpolation of the cell hashes with a smooth fade, in [0, 1).
float ValueNoise(const double x, const double y, const double cell_meters, const std::int32_t offset_x, const std::int32_t offset_y) {
    const double cell_x = std::floor(x / cell_meters);
    const double cell_y = std::floor(y / cell_meters);
    const auto fraction_x = static_cast<float>((x / cell_meters) - cell_x);
    const auto fraction_y = static_cast<float>((y / cell_meters) - cell_y);
    const float fade_x = fraction_x * fraction_x * (3.0F - (2.0F * fraction_x));
    const float fade_y = fraction_y * fraction_y * (3.0F - (2.0F * fraction_y));
    const auto ix = static_cast<std::int32_t>(cell_x) + offset_x;
    const auto iy = static_cast<std::int32_t>(cell_y) + offset_y;
    const float bottom = PuddleCellHash(ix, iy) + (fade_x * (PuddleCellHash(ix + 1, iy) - PuddleCellHash(ix, iy)));
    const float top = PuddleCellHash(ix, iy + 1) + (fade_x * (PuddleCellHash(ix + 1, iy + 1) - PuddleCellHash(ix, iy + 1)));
    return bottom + (fade_y * (top - bottom));
}

/// The quantiles of the puddle noise: entry k is the value below which k / kQuantileSteps of the ground lies.
const std::array<float, kQuantileSteps + 1>& NoiseQuantiles() {
    static const std::array<float, kQuantileSteps + 1> kQuantiles = [] {
        std::vector<float> samples;
        samples.reserve(static_cast<std::size_t>(kTableSamplesPerSide) * kTableSamplesPerSide);
        for (int i = 0; i < kTableSamplesPerSide; ++i) {
            for (int j = 0; j < kTableSamplesPerSide; ++j) {
                samples.push_back(PuddleNoise(i * kTableSpacingMeters, j * kTableSpacingMeters));
            }
        }
        std::sort(samples.begin(), samples.end());
        std::array<float, kQuantileSteps + 1> table {};
        for (std::size_t k = 0; k <= kQuantileSteps; ++k) {
            table.at(k) = samples.at(std::min(samples.size() - 1, k * (samples.size() - 1) / kQuantileSteps));
        }
        return table;
    }();
    return kQuantiles;
}

}  // namespace

RoadWetness RoadWetnessFromWaterFilm(const double water_film_mm) {
    if (!std::isfinite(water_film_mm) || water_film_mm <= 0.0) {
        return {};
    }
    RoadWetness wetness;
    wetness.film = static_cast<float>(std::min(1.0, water_film_mm / kMoistWaterFilmMm));
    if (water_film_mm >= kFloodedWaterFilmMm) {
        wetness.puddle_share = 1.0F;
        wetness.standing_water = 1.0F;
    } else if (water_film_mm > kWetWaterFilmMm) {
        // log10 runs from 0 at 1 mm to 1 at 10 mm
        const double flooding = std::log10(water_film_mm / kWetWaterFilmMm);
        wetness.puddle_share = static_cast<float>(kWetPuddleShare + ((1.0 - kWetPuddleShare) * flooding));
        wetness.standing_water = static_cast<float>(flooding);
    } else if (water_film_mm > kMoistWaterFilmMm) {
        wetness.puddle_share = static_cast<float>(kWetPuddleShare * (water_film_mm - kMoistWaterFilmMm) / (kWetWaterFilmMm - kMoistWaterFilmMm));
    }
    return wetness;
}

float PuddleCellHash(const std::int32_t cell_x, const std::int32_t cell_y) {
    // Unsigned arithmetic wraps around, as in GLSL.
    std::uint32_t hash = (static_cast<std::uint32_t>(cell_x) * kHashX) ^ (static_cast<std::uint32_t>(cell_y) * kHashY);
    hash ^= hash >> kShift1;
    hash *= kMix1;
    hash ^= hash >> kShift2;
    hash *= kMix2;
    hash ^= hash >> kShift1;
    return static_cast<float>(hash >> kMantissaShift) * kInverse24Bit;
}

float PuddleNoise(const double x, const double y) {
    return (kCoarseWeight * ValueNoise(x, y, kCoarseCellMeters, 0, 0)) + (kFineWeight * ValueNoise(x, y, kFineCellMeters, kFineOffsetX, kFineOffsetY));
}

float PuddleThreshold(const float puddle_share) {
    if (!(puddle_share > 0.0F)) {
        return 1.0F;
    }
    if (puddle_share >= 1.0F) {
        return 0.0F;
    }
    // A share s lies above the quantile 1 - s.
    const auto& quantiles = NoiseQuantiles();
    const float position = (1.0F - puddle_share) * static_cast<float>(kQuantileSteps);
    const auto lower = std::min(static_cast<std::size_t>(position), kQuantileSteps - 1);
    const float weight = position - static_cast<float>(lower);
    return quantiles.at(lower) + (weight * (quantiles.at(lower + 1) - quantiles.at(lower)));
}

}  // namespace vecosim::weather
