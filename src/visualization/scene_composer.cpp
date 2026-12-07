// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "visualization/scene_composer.h"

#include <utility>

#include <glm/gtc/matrix_transform.hpp>

#include "assets/gltf_bounds.h"
#include "assets/object_geometry_choice.h"
#include "scene/scene_style.h"
#include "visualization/object_animation.h"

namespace vecosim::visualization {

namespace {

const glm::vec3 kAxisX {1.0F, 0.0F, 0.0F};
const glm::vec3 kAxisY {0.0F, 1.0F, 0.0F};
const glm::vec3 kAxisZ {0.0F, 0.0F, 1.0F};

glm::vec3 Position(const osi3::Vector3d& position) { return {static_cast<float>(position.x()), static_cast<float>(position.y()), static_cast<float>(position.z())}; }

glm::vec3 Orientation(const osi3::Orientation3d& orientation) {
    return {static_cast<float>(orientation.roll()), static_cast<float>(orientation.pitch()), static_cast<float>(orientation.yaw())};
}

template <typename Base>
glm::mat4 BoxMatrixOf(const Base& base) {
    const glm::mat4 pose = PoseMatrix(Position(base.position()), Orientation(base.orientation()));
    return glm::scale(pose, assets::DefaultBoxSize(base.dimension()));
}

const osi3::MovingObject* AsMovingObject(const osi3::MovingObject& object) { return &object; }

const osi3::MovingObject* AsMovingObject(const osi3::StationaryObject& /*object*/) { return nullptr; }

template <typename Object>
void AddObject(const Object& object, const std::filesystem::path& base_directory, const ModelLookupFunction& lookup, const glm::vec4& box_color, SceneComposition& composition) {
    const assets::ModelLookup result = lookup(assets::MakeModelRequest(object, base_directory));
    const auto& base = object.base();
    const glm::mat4 box_matrix = BoxMatrixOf(base);
    if (result.status == assets::ModelStatus::kReady && result.model) {
        const auto height = static_cast<float>(base.dimension().height());
        const glm::mat4 model_matrix = ObjectModelMatrix(Position(base.position()), Orientation(base.orientation()), height, result.model->origin);
        auto pose = ObjectModelPose(*result.model, AsMovingObject(object), ModelOriginOffset(height, result.model->origin));
        composition.items.push_back(SceneItem {result.model, model_matrix, box_matrix, box_color, std::move(pose)});
        return;
    }
    if (result.status == assets::ModelStatus::kPending) {
        ++composition.pending_models;
    }
    composition.items.push_back(SceneItem {nullptr, box_matrix, box_matrix, box_color});
}

}  // namespace

glm::mat4 PoseMatrix(const glm::vec3& position, const glm::vec3& orientation) {
    glm::mat4 pose = glm::translate(glm::mat4(1.0F), position);
    pose = glm::rotate(pose, orientation.z, kAxisZ);
    pose = glm::rotate(pose, orientation.y, kAxisY);
    return glm::rotate(pose, orientation.x, kAxisX);
}

glm::mat4 DefaultBoxMatrix(const osi3::BaseMoving& base) { return BoxMatrixOf(base); }

glm::mat4 DefaultBoxMatrix(const osi3::BaseStationary& base) { return BoxMatrixOf(base); }

glm::mat4 ObjectModelMatrix(const glm::vec3& position, const glm::vec3& orientation, const float height, const assets::ModelOrigin origin) {
    glm::mat4 model_matrix = PoseMatrix(position, orientation);
    if (origin == assets::ModelOrigin::kGroundCenter) {
        model_matrix = glm::translate(model_matrix, glm::vec3(0.0F, 0.0F, -height * 0.5F));
    }
    return model_matrix * assets::GltfToOsiMatrix();
}

SceneComposition ComposeScene(const osi3::GroundTruth& ground_truth, const std::filesystem::path& base_directory, const ModelLookupFunction& lookup,
                              const SceneVisibility& visibility) {
    const std::optional<std::uint64_t> host_id = ground_truth.has_host_vehicle_id() ? std::optional<std::uint64_t>(ground_truth.host_vehicle_id().value()) : std::nullopt;
    return ComposeScene(ground_truth, host_id, base_directory, lookup, visibility);
}

SceneComposition ComposeScene(const osi3::GroundTruth& ground_truth, const std::optional<std::uint64_t> host_id, const std::filesystem::path& base_directory,
                              const ModelLookupFunction& lookup, const SceneVisibility& visibility) {
    SceneComposition composition;
    composition.items.reserve(static_cast<std::size_t>(ground_truth.moving_object_size()) + static_cast<std::size_t>(ground_truth.stationary_object_size()) + 1);

    // The environment has no pose in OSI; it is placed at the world origin.
    if (visibility.stationary_environment && !ground_truth.model_reference().empty()) {
        const assets::ModelLookup environment = lookup(assets::ModelRequest {ground_truth.model_reference(), base_directory, {}, assets::kDefaultExtrusionHeight});
        if (environment.status == assets::ModelStatus::kReady && environment.model) {
            composition.items.push_back(SceneItem {environment.model, assets::GltfToOsiMatrix(), std::nullopt, scene::SceneStyle::kStationaryObject,
                                                   ObjectModelPose(*environment.model, nullptr, glm::vec3(0.0F)), true});
        } else if (environment.status == assets::ModelStatus::kPending) {
            ++composition.pending_models;
        }
    }

    if (visibility.moving_objects) {
        for (const auto& object : ground_truth.moving_object()) {
            const bool is_host = host_id && object.id().value() == *host_id;
            AddObject(object, base_directory, lookup, is_host ? scene::SceneStyle::kHostVehicle : scene::SceneStyle::kMovingObject, composition);
        }
    }
    if (visibility.stationary_objects) {
        for (const auto& object : ground_truth.stationary_object()) {
            AddObject(object, base_directory, lookup, scene::SceneStyle::kStationaryObject, composition);
        }
    }
    return composition;
}

}  // namespace vecosim::visualization
