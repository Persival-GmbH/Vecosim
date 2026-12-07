// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_WEATHER_ROAD_WETNESS_H_
#define VECOSIM_WEATHER_ROAD_WETNESS_H_

#include <cstdint>

namespace vecosim::weather {

/**
 * @struct RoadWetness
 * @brief How wet a road surface looks, derived from the height of the water film on it.
 *
 * ASAM OSI describes the water on a lane only by the height of its water film
 * (`Lane.Classification.RoadCondition.surface_water_film`, in mm). The visualization needs three shares instead: how
 * much the surface is covered by a thin film of water, how much of it lies under puddles, and how much water stands on
 * it as one flat, mirror-like surface. All three lie in [0, 1]; a default-constructed instance is a dry road.
 */
struct RoadWetness {
    float film = 0.0F;            ///< Coverage by a thin water film: darker and glossier. 1 from 0.1 mm on.
    float puddle_share = 0.0F;    ///< Share of the surface that lies under puddles, from 0.1 mm on.
    float standing_water = 0.0F;  ///< Water standing over the whole surface, from 1 mm on; 1 from 10 mm on.

    /// @return True if the surface is wet at all.
    [[nodiscard]] bool IsWet() const { return film > 0.0F || puddle_share > 0.0F || standing_water > 0.0F; }
};

/**
 * @brief Maps the height of the water film on a road to how wet it looks.
 *
 * The thresholds follow the road conditions of ASAM OpenSCENARIO, whose wetness levels esmini writes into OSI as water
 * films of 0 (dry), 0.1 (moist), 1 (wet with puddles), 10 (low flooded) and 50 mm (high flooded):
 * - up to 0.1 mm the film grows from nothing to a fully wet surface (moist is fully wet, but without puddles);
 * - from 0.1 to 1 mm puddles appear and cover 15 % of the surface at 1 mm (wet with puddles);
 * - from 1 to 10 mm the puddles grow together, and the standing water rises with the logarithm of the height, so that
 *   10 mm and more (flooded) is one flat surface of water.
 *
 * @param water_film_mm The height of the water film in mm. Values that are not positive or not finite are a dry road.
 * @return How wet the road looks.
 */
RoadWetness RoadWetnessFromWaterFilm(double water_film_mm);

/**
 * @brief The puddle noise: a smooth value noise of a position on the ground, in [0, 1).
 *
 * Two octaves of value noise with cells of 2 m and 0.5 m, so that puddles are a few meters long and have ragged edges.
 * Its lattice values come from an integer hash of the cell, so the noise is the same on every run and every machine.
 * The shader `utils/road_wetness.glsl` computes exactly the same function; a surface point lies under a puddle where
 * the noise exceeds PuddleThreshold() of the puddle share.
 *
 * @param x The x coordinate in the OSI world frame, in meters.
 * @param y The y coordinate in the OSI world frame, in meters.
 * @return The noise value.
 */
float PuddleNoise(double x, double y);

/**
 * @brief The noise value above which a share of the surface lies under puddles.
 *
 * The puddle noise is not uniformly distributed (sums of interpolated values cluster around the middle), so a threshold
 * of 1 - share would cover far less than the share. The threshold is the quantile of the noise instead, read from a
 * table of the noise's distribution that is sampled once over a large area.
 *
 * @param puddle_share The share of the surface under puddles; clamped to [0, 1].
 * @return The threshold: 1 or more for no puddles, 0 or less for a surface fully under water.
 */
float PuddleThreshold(float puddle_share);

/**
 * @brief Hashes an integer cell of the puddle noise to [0, 1).
 *
 * The same 32-bit integer arithmetic as in the shader, so CPU and GPU agree bit for bit.
 *
 * @param cell_x The cell index along x.
 * @param cell_y The cell index along y.
 * @return The lattice value of the cell.
 */
float PuddleCellHash(std::int32_t cell_x, std::int32_t cell_y);

}  // namespace vecosim::weather

#endif  // VECOSIM_WEATHER_ROAD_WETNESS_H_
