// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_VISUALIZATION_SCENE_VISIBILITY_H_
#define VECOSIM_VISUALIZATION_SCENE_VISIBILITY_H_

namespace vecosim::visualization {

/**
 * @brief Which ground truth elements the 3D view shows.
 *
 * Chosen in the "Ground truth" section of the left viewport menu, except the bounding boxes, which are switched in
 * its "Rendering" part. OpenGL-free, so the Qt layer can use it.
 */
struct SceneVisibility {
    bool stationary_environment = true;  ///< The environment model (`GroundTruth.model_reference`).
    bool lanes = false;                  ///< Lane centerlines.
    bool lane_boundaries = false;        ///< Lane boundaries (road markings).
    bool stationary_objects = true;      ///< Stationary objects.
    bool moving_objects = true;          ///< Moving objects.
    bool coordinate_systems = true;      ///< Origins of the world, the host vehicle and its sensors, with their names.
    bool short_information = false;      ///< ID and speed above every moving object; only while moving objects are shown.
    bool bounding_boxes = false;         ///< Wireframes of the bounding boxes of the shown moving and stationary objects.
    bool environmental_effects = true;   ///< Rain, haze and the sky from the cloud cover of the OSI environmental conditions.

    /// Equality, e.g. to skip redundant updates.
    bool operator==(const SceneVisibility& other) const {
        return stationary_environment == other.stationary_environment && lanes == other.lanes && lane_boundaries == other.lane_boundaries &&
               stationary_objects == other.stationary_objects && moving_objects == other.moving_objects && coordinate_systems == other.coordinate_systems &&
               short_information == other.short_information && bounding_boxes == other.bounding_boxes && environmental_effects == other.environmental_effects;
    }

    /// Inequality.
    bool operator!=(const SceneVisibility& other) const { return !(*this == other); }
};

/**
 * @brief The ground truth elements the 3D view draws, given whether the ground-truth source's stream is shown.
 *
 * Hiding the stream of the ground-truth source in the Streams section hides everything drawn from its ground truth: the
 * environment, lanes, lane boundaries, stationary and moving objects with their bounding boxes and short information,
 * the coordinate systems and the environmental effects. The ground truth itself stays the ground-truth source, so the
 * sensors of the other streams stay placed on its host vehicle.
 * @param chosen The elements chosen in the "Ground truth" section.
 * @param ground_truth_visible Whether the ground-truth source's stream is shown.
 * @return The chosen elements if the stream is shown, otherwise none.
 */
inline SceneVisibility DrawnVisibility(const SceneVisibility& chosen, const bool ground_truth_visible) {
    if (ground_truth_visible) {
        return chosen;
    }
    SceneVisibility none;
    none.stationary_environment = false;
    none.lanes = false;
    none.lane_boundaries = false;
    none.stationary_objects = false;
    none.moving_objects = false;
    none.coordinate_systems = false;
    none.short_information = false;
    none.bounding_boxes = false;
    none.environmental_effects = false;
    return none;
}

}  // namespace vecosim::visualization

#endif  // VECOSIM_VISUALIZATION_SCENE_VISIBILITY_H_
