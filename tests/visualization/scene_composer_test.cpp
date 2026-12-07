// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "visualization/scene_composer.h"

#include <map>
#include <string>

#include <glm/gtc/constants.hpp>
#include <gtest/gtest.h>

#include "scene/scene_style.h"

namespace vecosim::visualization {
namespace {

constexpr float kTolerance = 1e-4F;

glm::vec3 Transform(const glm::mat4& matrix, const glm::vec3& point) {
    const glm::vec4 transformed = matrix * glm::vec4(point, 1.0F);
    return {transformed.x, transformed.y, transformed.z};
}

void ExpectNear(const glm::vec3& actual, const glm::vec3& expected) {
    EXPECT_NEAR(actual.x, expected.x, kTolerance);
    EXPECT_NEAR(actual.y, expected.y, kTolerance);
    EXPECT_NEAR(actual.z, expected.z, kTolerance);
}

std::shared_ptr<const assets::ModelData> Model(const assets::ModelOrigin origin) {
    auto model = std::make_shared<assets::ModelData>();
    model->origin = origin;
    return model;
}

// Fake lookup: answers by model reference; unknown references have no model.
class FakeLookup {
   public:
    void Set(const std::string& reference, const assets::ModelLookup& lookup) { results_[reference] = lookup; }

    assets::ModelLookup operator()(const assets::ModelRequest& request) const {
        const auto it = results_.find(request.model_reference);
        return it == results_.end() ? assets::ModelLookup {assets::ModelStatus::kNone, nullptr} : it->second;
    }

   private:
    std::map<std::string, assets::ModelLookup> results_;
};

osi3::MovingObject* AddVehicle(osi3::GroundTruth& ground_truth, const std::uint64_t id, const std::string& reference) {
    auto* object = ground_truth.add_moving_object();
    object->mutable_id()->set_value(id);
    object->set_model_reference(reference);
    auto* base = object->mutable_base();
    base->mutable_position()->set_x(10.0);
    base->mutable_position()->set_z(0.75);
    base->mutable_dimension()->set_length(4.0);
    base->mutable_dimension()->set_width(2.0);
    base->mutable_dimension()->set_height(1.5);
    return object;
}

TEST(SceneComposerTest, UsesLoadedAssetForObject) {
    osi3::GroundTruth ground_truth;
    AddVehicle(ground_truth, 1, "car.xoma");
    FakeLookup lookup;
    const auto car = Model(assets::ModelOrigin::kGroundCenter);
    lookup.Set("car.xoma", {assets::ModelStatus::kReady, car});

    const SceneComposition scene = ComposeScene(ground_truth, "/traces", lookup);

    ASSERT_EQ(scene.items.size(), 1U);
    EXPECT_EQ(scene.items[0].model, car);
    EXPECT_EQ(scene.pending_models, 0U);
    // The box is available in case the model turns out not to be drawable.
    ASSERT_TRUE(scene.items[0].box_matrix.has_value());
    ExpectNear(Transform(*scene.items[0].box_matrix, {0.5F, 0.0F, 0.0F}), {12.0F, 0.0F, 0.75F});
    // The ground-centered model origin lies half the object height below the OSI position.
    ExpectNear(Transform(scene.items[0].model_matrix, {0.0F, 0.0F, 0.0F}), {10.0F, 0.0F, 0.0F});
}

TEST(SceneComposerTest, AnimatesTheWheelsOfVehicleModels) {
    osi3::GroundTruth ground_truth;
    auto* vehicle = AddVehicle(ground_truth, 1, "car.xoma");
    auto* wheel = vehicle->mutable_vehicle_attributes()->add_wheel_data();
    wheel->set_axle(0);
    wheel->set_index(1);
    wheel->mutable_position()->set_x(1.2);
    wheel->mutable_position()->set_y(0.7);
    wheel->mutable_position()->set_z(-0.4);
    AddVehicle(ground_truth, 2, "plain.xoma");
    auto car = std::make_shared<assets::ModelData>();
    tinygltf::Node wheel_group;
    wheel_group.name = "Grp_Wheel_0_1";
    car->gltf.nodes.push_back(wheel_group);
    car->wheel_nodes = assets::FindWheelNodes(car->gltf);
    FakeLookup lookup;
    lookup.Set("car.xoma", {assets::ModelStatus::kReady, car});
    lookup.Set("plain.xoma", {assets::ModelStatus::kReady, Model(assets::ModelOrigin::kGroundCenter)});

    const SceneComposition scene = ComposeScene(ground_truth, "/traces", lookup);

    ASSERT_EQ(scene.items.size(), 2U);
    ASSERT_NE(scene.items[0].pose, nullptr);
    ASSERT_EQ(scene.items[0].pose->node_overrides.size(), 1U);
    // The wheel position is relative to the bounding box center; the model origin lies half the height (0.75) below.
    ExpectNear(Transform(scene.items[0].model_matrix * scene.items[0].pose->node_overrides[0].matrix, {0.0F, 0.0F, 0.0F}), {11.2F, 0.7F, 0.35F});
    EXPECT_EQ(scene.items[1].pose, nullptr);
}

TEST(SceneComposerTest, ShowsBoxWhileAssetIsLoading) {
    osi3::GroundTruth ground_truth;
    AddVehicle(ground_truth, 1, "car.xoma");
    FakeLookup lookup;
    lookup.Set("car.xoma", {assets::ModelStatus::kPending, nullptr});

    const SceneComposition scene = ComposeScene(ground_truth, "/traces", lookup);

    ASSERT_EQ(scene.items.size(), 1U);
    EXPECT_EQ(scene.items[0].model, nullptr);
    EXPECT_EQ(scene.pending_models, 1U);
    // Box scaled by the dimension and centered on the position.
    ExpectNear(Transform(scene.items[0].model_matrix, {0.5F, 0.0F, 0.0F}), {12.0F, 0.0F, 0.75F});
}

TEST(SceneComposerTest, ShowsColoredBoxWithoutModel) {
    osi3::GroundTruth ground_truth;
    AddVehicle(ground_truth, 1, "");
    AddVehicle(ground_truth, 2, "");
    ground_truth.mutable_host_vehicle_id()->set_value(2);
    ground_truth.add_stationary_object();

    const SceneComposition scene = ComposeScene(ground_truth, "/traces", FakeLookup());

    ASSERT_EQ(scene.items.size(), 3U);
    EXPECT_EQ(scene.items[0].box_color, scene::SceneStyle::kMovingObject);
    EXPECT_EQ(scene.items[1].box_color, scene::SceneStyle::kHostVehicle);
    EXPECT_EQ(scene.items[2].box_color, scene::SceneStyle::kStationaryObject);
    EXPECT_EQ(scene.pending_models, 0U);
}

TEST(SceneComposerTest, ColorsTheHostGivenByItsIdEvenIfTheGroundTruthNamesNone) {
    osi3::GroundTruth ground_truth;
    AddVehicle(ground_truth, 1, "");
    AddVehicle(ground_truth, 2, "");

    const SceneComposition scene = ComposeScene(ground_truth, std::optional<std::uint64_t>(1), "/traces", FakeLookup());

    ASSERT_EQ(scene.items.size(), 2U);
    EXPECT_EQ(scene.items[0].box_color, scene::SceneStyle::kHostVehicle);
    EXPECT_EQ(scene.items[1].box_color, scene::SceneStyle::kMovingObject);
}

TEST(SceneComposerTest, PlacesEnvironmentAtWorldOrigin) {
    osi3::GroundTruth ground_truth;
    ground_truth.set_model_reference("environment.xoma");
    FakeLookup lookup;
    const auto environment = Model(assets::ModelOrigin::kGroundCenter);
    lookup.Set("environment.xoma", {assets::ModelStatus::kReady, environment});

    const SceneComposition scene = ComposeScene(ground_truth, "/traces", lookup);

    ASSERT_EQ(scene.items.size(), 1U);
    EXPECT_EQ(scene.items[0].model, environment);
    EXPECT_FALSE(scene.items[0].box_matrix.has_value());
    ExpectNear(Transform(scene.items[0].model_matrix, {0.0F, 0.0F, 0.0F}), {0.0F, 0.0F, 0.0F});
    // glTF y up becomes OSI z up.
    ExpectNear(Transform(scene.items[0].model_matrix, {0.0F, 1.0F, 0.0F}), {0.0F, 0.0F, 1.0F});
}

TEST(SceneComposerTest, CountsPendingEnvironmentWithoutDrawingIt) {
    osi3::GroundTruth ground_truth;
    ground_truth.set_model_reference("environment.xoma");
    FakeLookup lookup;
    lookup.Set("environment.xoma", {assets::ModelStatus::kPending, nullptr});

    const SceneComposition scene = ComposeScene(ground_truth, "/traces", lookup);

    EXPECT_TRUE(scene.items.empty());
    EXPECT_EQ(scene.pending_models, 1U);
}

TEST(SceneComposerTest, ConvertsGltfAxesToOsi) {
    const glm::mat4 matrix = ObjectModelMatrix({0.0F, 0.0F, 0.0F}, {0.0F, 0.0F, 0.0F}, 0.0F, assets::ModelOrigin::kBoundingBoxCenter);

    // glTF: x forward, y up, z right; OSI: x forward, y left, z up.
    ExpectNear(Transform(matrix, {1.0F, 0.0F, 0.0F}), {1.0F, 0.0F, 0.0F});
    ExpectNear(Transform(matrix, {0.0F, 1.0F, 0.0F}), {0.0F, 0.0F, 1.0F});
    ExpectNear(Transform(matrix, {0.0F, 0.0F, 1.0F}), {0.0F, -1.0F, 0.0F});
}

TEST(SceneComposerTest, RotatesByYawAndLowersGroundCenteredModels) {
    const glm::mat4 matrix = ObjectModelMatrix({5.0F, 0.0F, 1.0F}, {0.0F, 0.0F, glm::half_pi<float>()}, 2.0F, assets::ModelOrigin::kGroundCenter);

    ExpectNear(Transform(matrix, {0.0F, 0.0F, 0.0F}), {5.0F, 0.0F, 0.0F});
    // Model forward (glTF +x) points along OSI +y after a yaw of 90 degrees.
    ExpectNear(Transform(matrix, {1.0F, 0.0F, 0.0F}), {5.0F, 1.0F, 0.0F});
}

}  // namespace
}  // namespace vecosim::visualization
