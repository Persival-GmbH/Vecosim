// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_VISUALIZATION_ROAD_SURFACES_H_
#define VECOSIM_VISUALIZATION_ROAD_SURFACES_H_

#include <cstdint>
#include <map>
#include <vector>

#include "osi_groundtruth.pb.h"
#include <glm/glm.hpp>

#include "render/overlay/overlay_geometry.h"
#include "weather/road_spray.h"
#include "weather/road_wetness.h"

namespace vecosim::visualization {

/// Half width of a lane drawn from its centerline alone, in meters (a lane of 3.5 m).
inline constexpr float kDefaultLaneHalfWidth = 1.75F;

/**
 * @brief Encodes the wetness of a road surface as the color of the wetness map.
 *
 * The map is drawn with maximum blending, so where lanes overlap the wetter one wins; every channel therefore grows with
 * the wetness: red is the film, green is one minus the puddle threshold (weather::PuddleThreshold(), so that more
 * puddles are a larger value), blue is the standing water. A dry surface is black, like the cleared map.
 *
 * @param wetness The wetness of the surface.
 * @return The color, each channel in [0, 1].
 */
glm::vec3 WetnessMapColor(const weather::RoadWetness& wetness);

/**
 * @brief The water films of the lanes of a ground truth, by lane id.
 *
 * Only lanes that state a water film (`classification.road_condition.surface_water_film`) are listed.
 *
 * @param ground_truth The ground truth.
 * @return The water film of each lane in mm.
 */
std::map<std::uint64_t, double> LaneWaterFilms(const osi3::GroundTruth& ground_truth);

/**
 * @brief The surfaces of the wet lanes, as triangles for the wetness map.
 *
 * A lane's surface spans from its left to its right lane boundaries (each side may consist of several boundaries in
 * order); a lane without boundaries on both sides is drawn from its centerline with kDefaultLaneHalfWidth to either side.
 * Dry lanes are left out, since the map is cleared to dry. The color of every vertex is WetnessMapColor() of the lane's
 * water film; the height is irrelevant for the top-down map and set to 0.
 *
 * @param ground_truth The ground truth.
 * @return The triangles, three vertices each; empty if no lane is wet.
 */
std::vector<render::FlatVertex> LaneWetnessTriangles(const osi3::GroundTruth& ground_truth);

/**
 * @brief The vehicles of a ground truth that can throw up spray, with the water film under them.
 *
 * Every moving object of type vehicle, including the host vehicle. The wheels are the OSI wheel data
 * (`vehicle_attributes.wheel_data`, positions relative to the bounding box center); without them, four wheels at 30 %
 * of the length before and behind the center and 40 % of the width to either side. Each wheel touches the road at the
 * bottom of the bounding box; wheels before the center throw up 35 % of the spray of the rear wheels. The water film is that of the first assigned lane that states one
 * (`moving_object_classification.assigned_lane_id`); otherwise the largest water film of all lanes, so that a trace
 * without lane assignments still shows spray on a wet road.
 *
 * @param ground_truth The ground truth.
 * @param lane_water_films The water films of the lanes (LaneWaterFilms()).
 * @return The vehicles.
 */
std::vector<weather::SprayVehicle> SprayVehiclesOf(const osi3::GroundTruth& ground_truth, const std::map<std::uint64_t, double>& lane_water_films);

}  // namespace vecosim::visualization

#endif  // VECOSIM_VISUALIZATION_ROAD_SURFACES_H_
