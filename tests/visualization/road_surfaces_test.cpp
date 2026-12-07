// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "visualization/road_surfaces.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <vector>

#include <glm/gtc/constants.hpp>
#include <gtest/gtest.h>

namespace vecosim::visualization {

namespace {

constexpr float kLaneLength = 100.0F;
constexpr float kLaneWidth = 3.5F;

void AddBoundary(osi3::GroundTruth& ground_truth, const std::uint64_t id, const float y, const bool reversed = false, const float from = 0.0F, const float to = kLaneLength) {
    osi3::LaneBoundary* boundary = ground_truth.add_lane_boundary();
    boundary->mutable_id()->set_value(id);
    constexpr int kPoints = 11;
    for (int i = 0; i < kPoints; ++i) {
        const float x = from + ((to - from) * static_cast<float>(reversed ? kPoints - 1 - i : i) / (kPoints - 1));
        osi3::Vector3d* position = boundary->add_boundary_line()->mutable_position();
        position->set_x(x);
        position->set_y(y);
        position->set_z(0.0);
    }
}

osi3::Lane* AddLane(osi3::GroundTruth& ground_truth, const std::uint64_t id, std::initializer_list<std::uint64_t> left, std::initializer_list<std::uint64_t> right) {
    osi3::Lane* lane = ground_truth.add_lane();
    lane->mutable_id()->set_value(id);
    for (const std::uint64_t boundary : left) {
        lane->mutable_classification()->add_left_lane_boundary_id()->set_value(boundary);
    }
    for (const std::uint64_t boundary : right) {
        lane->mutable_classification()->add_right_lane_boundary_id()->set_value(boundary);
    }
    return lane;
}

void SetWaterFilm(osi3::Lane& lane, const double water_film_mm) { lane.mutable_classification()->mutable_road_condition()->set_surface_water_film(water_film_mm); }

/// Two lanes side by side between y = 0, 3.5 and 7 m along x from 0 to 100 m.
osi3::GroundTruth TwoLanes(const double right_water_film, const double left_water_film) {
    osi3::GroundTruth ground_truth;
    AddBoundary(ground_truth, 10, 0.0F);
    AddBoundary(ground_truth, 11, kLaneWidth);
    AddBoundary(ground_truth, 12, 2.0F * kLaneWidth);
    SetWaterFilm(*AddLane(ground_truth, 1, {11}, {10}), right_water_film);
    SetWaterFilm(*AddLane(ground_truth, 2, {12}, {11}), left_water_film);
    return ground_truth;
}

float Area(const std::vector<render::FlatVertex>& triangles) {
    float area = 0.0F;
    for (std::size_t i = 0; i + 2 < triangles.size(); i += 3) {
        const glm::vec3 a = triangles[i + 1].position - triangles[i].position;
        const glm::vec3 b = triangles[i + 2].position - triangles[i].position;
        area += 0.5F * std::abs((a.x * b.y) - (a.y * b.x));
    }
    return area;
}

osi3::MovingObject* AddVehicle(osi3::GroundTruth& ground_truth, const std::uint64_t id, const double speed, const double yaw = 0.0) {
    osi3::MovingObject* vehicle = ground_truth.add_moving_object();
    vehicle->mutable_id()->set_value(id);
    vehicle->set_type(osi3::MovingObject_Type_TYPE_VEHICLE);
    osi3::BaseMoving* base = vehicle->mutable_base();
    base->mutable_position()->set_x(10.0);
    base->mutable_position()->set_y(1.75);
    base->mutable_position()->set_z(0.75);
    base->mutable_dimension()->set_length(4.5);
    base->mutable_dimension()->set_width(1.8);
    base->mutable_dimension()->set_height(1.5);
    base->mutable_orientation()->set_yaw(yaw);
    base->mutable_velocity()->set_x(speed * std::cos(yaw));
    base->mutable_velocity()->set_y(speed * std::sin(yaw));
    return vehicle;
}

void AddWheel(osi3::MovingObject& vehicle, const double x, const double y) {
    osi3::Vector3d* position = vehicle.mutable_vehicle_attributes()->add_wheel_data()->mutable_position();
    position->set_x(x);
    position->set_y(y);
    position->set_z(-0.4);
}

}  // namespace

TEST(WetnessMapColorTest, EncodesTheWetnessSoThatWetterIsLarger) {
    EXPECT_EQ(WetnessMapColor(weather::RoadWetnessFromWaterFilm(0.0)), glm::vec3(0.0F));
    EXPECT_EQ(WetnessMapColor(weather::RoadWetnessFromWaterFilm(0.1)), glm::vec3(1.0F, 0.0F, 0.0F));
    const glm::vec3 wet = WetnessMapColor(weather::RoadWetnessFromWaterFilm(1.0));
    EXPECT_NEAR(wet.g, 1.0F - weather::PuddleThreshold(0.15F), 1e-6F);
    EXPECT_GT(wet.g, 0.0F);
    EXPECT_EQ(WetnessMapColor(weather::RoadWetnessFromWaterFilm(10.0)), glm::vec3(1.0F));
}

TEST(LaneWaterFilmsTest, ListsTheLanesThatStateAWaterFilm) {
    osi3::GroundTruth ground_truth = TwoLanes(1.0, 0.0);
    AddLane(ground_truth, 3, {}, {});  // no road condition
    const std::map<std::uint64_t, double> films = LaneWaterFilms(ground_truth);
    ASSERT_EQ(films.size(), 2U);
    EXPECT_EQ(films.at(1), 1.0);
    EXPECT_EQ(films.at(2), 0.0);
}

TEST(LaneWetnessTrianglesTest, DryLanesAreLeftOut) { EXPECT_TRUE(LaneWetnessTriangles(TwoLanes(0.0, 0.0)).empty()); }

TEST(LaneWetnessTrianglesTest, OneWetLaneCoversOnlyItsOwnSurface) {
    const std::vector<render::FlatVertex> triangles = LaneWetnessTriangles(TwoLanes(1.0, 0.0));
    ASSERT_FALSE(triangles.empty());
    EXPECT_EQ(triangles.size() % 3, 0U);
    EXPECT_NEAR(Area(triangles), kLaneLength * kLaneWidth, 0.01F);
    const glm::vec3 color = WetnessMapColor(weather::RoadWetnessFromWaterFilm(1.0));
    for (const auto& vertex : triangles) {
        EXPECT_GE(vertex.position.y, -1e-4F);
        EXPECT_LE(vertex.position.y, kLaneWidth + 1e-4F);
        EXPECT_EQ(vertex.position.z, 0.0F);
        EXPECT_EQ(vertex.color, color);
    }
}

TEST(LaneWetnessTrianglesTest, TwoWetLanesCoverBoth) { EXPECT_NEAR(Area(LaneWetnessTriangles(TwoLanes(0.1, 10.0))), 2.0F * kLaneLength * kLaneWidth, 0.02F); }

TEST(LaneWetnessTrianglesTest, BoundariesInOppositeDirectionsSpanTheSameSurface) {
    osi3::GroundTruth ground_truth;
    AddBoundary(ground_truth, 10, 0.0F);
    AddBoundary(ground_truth, 11, kLaneWidth, true);
    SetWaterFilm(*AddLane(ground_truth, 1, {11}, {10}), 1.0);
    EXPECT_NEAR(Area(LaneWetnessTriangles(ground_truth)), kLaneLength * kLaneWidth, 0.01F);
}

TEST(LaneWetnessTrianglesTest, ASideOfSeveralBoundariesIsJoinedInOrder) {
    osi3::GroundTruth ground_truth;
    AddBoundary(ground_truth, 10, 0.0F);
    AddBoundary(ground_truth, 11, kLaneWidth, false, 0.0F, 40.0F);
    AddBoundary(ground_truth, 12, kLaneWidth, true, 40.0F, kLaneLength);  // the second piece runs backwards
    SetWaterFilm(*AddLane(ground_truth, 1, {11, 12}, {10}), 1.0);
    EXPECT_NEAR(Area(LaneWetnessTriangles(ground_truth)), kLaneLength * kLaneWidth, 0.01F);
}

TEST(LaneWetnessTrianglesTest, ABoundaryThatEndsEarlierIsExtendedToTheEndsOfTheLane) {
    // e.g. a dashed center line that stops before the road ends: the lane's surface still reaches its end
    osi3::GroundTruth ground_truth;
    AddBoundary(ground_truth, 10, 0.0F);
    AddBoundary(ground_truth, 11, kLaneWidth, false, 10.0F, 80.0F);
    SetWaterFilm(*AddLane(ground_truth, 1, {11}, {10}), 1.0);
    EXPECT_NEAR(Area(LaneWetnessTriangles(ground_truth)), kLaneLength * kLaneWidth, 0.01F);
}

TEST(LaneWetnessTrianglesTest, ALaneWithoutBoundariesIsDrawnAroundItsCenterline) {
    osi3::GroundTruth ground_truth;
    osi3::Lane* lane = AddLane(ground_truth, 1, {}, {});
    SetWaterFilm(*lane, 1.0);
    for (int i = 0; i <= 10; ++i) {
        osi3::Vector3d* point = lane->mutable_classification()->add_centerline();
        point->set_x(10.0 * i);
        point->set_y(5.0);
    }
    const std::vector<render::FlatVertex> triangles = LaneWetnessTriangles(ground_truth);
    EXPECT_NEAR(Area(triangles), kLaneLength * 2.0F * kDefaultLaneHalfWidth, 0.01F);
    for (const auto& vertex : triangles) {
        EXPECT_NEAR(std::abs(vertex.position.y - 5.0F), kDefaultLaneHalfWidth, 1e-4F);
    }
}

TEST(LaneWetnessTrianglesTest, MissingBoundariesAndNonFinitePointsAreSkipped) {
    osi3::GroundTruth ground_truth;
    AddBoundary(ground_truth, 10, 0.0F);
    SetWaterFilm(*AddLane(ground_truth, 1, {99}, {10}), 1.0);  // unknown left boundary, no centerline
    EXPECT_TRUE(LaneWetnessTriangles(ground_truth).empty());
    osi3::LaneBoundary* broken = ground_truth.add_lane_boundary();
    broken->mutable_id()->set_value(11);
    for (const double x : {0.0, std::nan(""), 100.0}) {
        osi3::Vector3d* position = broken->add_boundary_line()->mutable_position();
        position->set_x(x);
        position->set_y(kLaneWidth);
    }
    SetWaterFilm(*AddLane(ground_truth, 2, {11}, {10}), 1.0);
    const std::vector<render::FlatVertex> triangles = LaneWetnessTriangles(ground_truth);
    EXPECT_TRUE(std::all_of(triangles.begin(), triangles.end(), [](const render::FlatVertex& vertex) { return std::isfinite(vertex.position.x); }));
    EXPECT_NEAR(Area(triangles), kLaneLength * kLaneWidth, 0.01F);
}

TEST(SprayVehiclesTest, TakesTheVehiclesWithTheirVelocityAndTheWaterFilmOfTheirLane) {
    osi3::GroundTruth ground_truth = TwoLanes(1.0, 0.0);
    osi3::MovingObject* vehicle = AddVehicle(ground_truth, 5, 20.0);
    vehicle->mutable_moving_object_classification()->add_assigned_lane_id()->set_value(1);
    osi3::MovingObject* other = AddVehicle(ground_truth, 6, 15.0);
    other->mutable_moving_object_classification()->add_assigned_lane_id()->set_value(2);
    osi3::MovingObject* pedestrian = ground_truth.add_moving_object();
    pedestrian->set_type(osi3::MovingObject_Type_TYPE_PEDESTRIAN);

    const std::vector<weather::SprayVehicle> vehicles = SprayVehiclesOf(ground_truth, LaneWaterFilms(ground_truth));
    ASSERT_EQ(vehicles.size(), 2U);
    EXPECT_EQ(vehicles[0].id, 5U);
    EXPECT_EQ(vehicles[0].velocity, glm::vec3(20.0F, 0.0F, 0.0F));
    EXPECT_EQ(vehicles[0].water_film_mm, 1.0);
    EXPECT_EQ(vehicles[1].water_film_mm, 0.0);
}

TEST(SprayVehiclesTest, AVehicleWithoutLaneGetsTheLargestWaterFilm) {
    osi3::GroundTruth ground_truth = TwoLanes(1.0, 10.0);
    AddVehicle(ground_truth, 5, 20.0);
    const std::vector<weather::SprayVehicle> vehicles = SprayVehiclesOf(ground_truth, LaneWaterFilms(ground_truth));
    ASSERT_EQ(vehicles.size(), 1U);
    EXPECT_EQ(vehicles[0].water_film_mm, 10.0);
}

TEST(SprayVehiclesTest, TheWheelDataTouchTheRoadAndTurnWithTheVehicle) {
    osi3::GroundTruth ground_truth;
    osi3::MovingObject* vehicle = AddVehicle(ground_truth, 5, 20.0, glm::half_pi<double>());
    AddWheel(*vehicle, -1.3, 0.8);
    AddWheel(*vehicle, -1.3, -0.8);
    const std::vector<weather::SprayVehicle> vehicles = SprayVehiclesOf(ground_truth, {});
    ASSERT_EQ(vehicles.size(), 1U);
    ASSERT_EQ(vehicles[0].wheels.size(), 2U);
    // facing +y: behind is -y, the vehicle's left is -x
    EXPECT_NEAR(vehicles[0].wheels[0].contact.x, 10.0F - 0.8F, 1e-4F);
    EXPECT_NEAR(vehicles[0].wheels[0].contact.y, 1.75F - 1.3F, 1e-4F);
    EXPECT_NEAR(vehicles[0].wheels[0].contact.z, 0.0F, 1e-4F);
    EXPECT_EQ(vehicles[0].wheels[0].side, 1.0F);
    EXPECT_EQ(vehicles[0].wheels[1].side, -1.0F);
}

TEST(SprayVehiclesTest, WithoutWheelDataFourWheelsAreAssumed) {
    osi3::GroundTruth ground_truth;
    AddVehicle(ground_truth, 5, 20.0);
    const std::vector<weather::SprayVehicle> vehicles = SprayVehiclesOf(ground_truth, {});
    ASSERT_EQ(vehicles.size(), 1U);
    ASSERT_EQ(vehicles[0].wheels.size(), 4U);
    for (const auto& wheel : vehicles[0].wheels) {
        EXPECT_NEAR(std::abs(wheel.contact.x - 10.0F), 0.3F * 4.5F, 1e-4F);
        EXPECT_NEAR(std::abs(wheel.contact.y - 1.75F), 0.4F * 1.8F, 1e-4F);
        EXPECT_NEAR(wheel.contact.z, 0.0F, 1e-4F);
        EXPECT_EQ(wheel.side, wheel.contact.y > 1.75F ? 1.0F : -1.0F);
        EXPECT_EQ(wheel.share, wheel.contact.x > 10.0F ? 0.35F : 1.0F);  // the front wheels throw up less
    }
}

}  // namespace vecosim::visualization
