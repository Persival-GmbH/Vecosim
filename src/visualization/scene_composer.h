// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_VISUALIZATION_SCENE_COMPOSER_H_
#define VECOSIM_VISUALIZATION_SCENE_COMPOSER_H_

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "osi_groundtruth.pb.h"
#include <glm/glm.hpp>

#include "assets/asset_loader.h"
#include "render/model/model_pose.h"
#include "visualization/scene_visibility.h"

namespace vecosim::visualization {

/**
 * @brief One item of the 3D scene: a loaded model or the default box, placed in the OSI world frame.
 */
struct SceneItem {
    std::shared_ptr<const assets::ModelData> model;  ///< The model; null for the default box.
    glm::mat4 model_matrix {1.0F};                   ///< Model to world; for the default box including the scale.
    std::optional<glm::mat4> box_matrix;             ///< Default box of an object, if the model cannot be drawn; none for the environment.
    glm::vec4 box_color {1.0F};                      ///< Color of the default box, from scene::SceneStyle.
    std::shared_ptr<const render::ModelPose> pose;   ///< Wheels and skins of the model; null if nothing is animated.
    bool environment = false;                        ///< The environment (`GroundTruth.model_reference`), whose roads can get wet.
};

/**
 * @brief The 3D scene of one ground truth.
 */
struct SceneComposition {
    std::vector<SceneItem> items;    ///< Environment and objects.
    std::size_t pending_models = 0;  ///< Number of models still loading; they are shown as boxes meanwhile.
};

/// Looks up the model for a request without blocking, e.g. assets::AssetLoader::TryGet().
using ModelLookupFunction = std::function<assets::ModelLookup(const assets::ModelRequest&)>;

/**
 * @brief Composes the 3D scene of a ground truth.
 *
 * The environment (`GroundTruth.model_reference`) is placed at the world origin. Every moving and stationary object
 * gets its asset, otherwise its extruded base polygon, otherwise a box sized by its dimension; objects whose asset is
 * still loading are shown as boxes until it is ready.
 *
 * Hidden elements (see SceneVisibility: stationary environment, stationary objects, moving objects) are left out
 * without looking up their models.
 *
 * Models are animated (see ObjectModelPose()): the wheels of vehicles follow the OSI wheel data, and skinned
 * models (pedestrians) follow the OSI pedestrian bones; skins without bones, and those of stationary objects and the
 * environment, are shown in their rest pose.
 *
 * The host vehicle is the one the ground truth names (`host_vehicle_id`).
 *
 * @param ground_truth The ground truth.
 * @param base_directory Folder relative model references are resolved against, e.g. the trace folder.
 * @param lookup Model lookup, e.g. bound to an assets::AssetLoader.
 * @param visibility The elements to show.
 * @return The scene.
 */
SceneComposition ComposeScene(const osi3::GroundTruth& ground_truth, const std::filesystem::path& base_directory, const ModelLookupFunction& lookup,
                              const SceneVisibility& visibility = {});

/**
 * @brief Composes the scene of a ground truth like ComposeScene() above, but with the host vehicle given by its id, e.g.
 * osi::HostVehicleId() of the message, so that a host named only by the sensor view is colored as host.
 *
 * @param ground_truth The ground truth.
 * @param host_id Id of the host vehicle, or no value.
 * @param base_directory Folder relative model references are resolved against, e.g. the trace folder.
 * @param lookup Model lookup, e.g. bound to an assets::AssetLoader.
 * @param visibility The elements to show.
 * @return The scene.
 */
SceneComposition ComposeScene(const osi3::GroundTruth& ground_truth, std::optional<std::uint64_t> host_id, const std::filesystem::path& base_directory,
                              const ModelLookupFunction& lookup, const SceneVisibility& visibility = {});

/**
 * @brief Pose of an object in the world.
 *
 * OSI orientation: yaw about z, then pitch about y, then roll about x.
 *
 * @param position Object position in the world.
 * @param orientation Object orientation in the world: x = roll, y = pitch, z = yaw (radians).
 * @return The transform from the object frame to the world.
 */
glm::mat4 PoseMatrix(const glm::vec3& position, const glm::vec3& orientation);

/**
 * @brief Transform of the unit box (-0.5 to 0.5 on every axis) to the bounding box of an OSI object.
 * @param base The object base (position, orientation, dimension); missing dimensions get the default box size.
 * @return The box matrix.
 */
glm::mat4 DefaultBoxMatrix(const osi3::BaseMoving& base);

/// @copydoc DefaultBoxMatrix(const osi3::BaseMoving&)
glm::mat4 DefaultBoxMatrix(const osi3::BaseStationary& base);

/**
 * @brief Places a model of an object in the world.
 *
 * Assets have their origin at the bounding box center projected to the ground, so they are lowered by half the
 * object height; extruded base polygons are centered on the object position. Both are converted from the glTF
 * frame (y up) to the OSI frame (z up).
 *
 * @param position Object position (bounding box center) in the world.
 * @param orientation Object orientation in the world: x = roll, y = pitch, z = yaw (radians).
 * @param height Object height (OSI dimension).
 * @param origin Origin convention of the model.
 * @return The model matrix.
 */
glm::mat4 ObjectModelMatrix(const glm::vec3& position, const glm::vec3& orientation, float height, assets::ModelOrigin origin);

}  // namespace vecosim::visualization

#endif  // VECOSIM_VISUALIZATION_SCENE_COMPOSER_H_
