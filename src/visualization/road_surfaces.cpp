// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "visualization/road_surfaces.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <unordered_map>

namespace vecosim::visualization {

namespace {

using Polyline = std::vector<glm::vec2>;

/// Wheels assumed without OSI wheel data: along the vehicle as a share of its length, across as a share of its width.
constexpr float kAssumedAxleShare = 0.3F;
constexpr float kAssumedTrackShare = 0.4F;
/// Share of the spray the front wheels throw up: the body and the rear wheels catch much of theirs.
constexpr float kFrontWheelSprayShare = 0.35F;

bool IsFinite(const glm::vec2& point) { return std::isfinite(point.x) && std::isfinite(point.y); }

Polyline ToPolyline(const google::protobuf::RepeatedPtrField<osi3::Vector3d>& points) {
    Polyline line;
    line.reserve(static_cast<std::size_t>(points.size()));
    for (const auto& point : points) {
        const glm::vec2 position(static_cast<float>(point.x()), static_cast<float>(point.y()));
        if (IsFinite(position)) {
            line.push_back(position);
        }
    }
    return line;
}

/// Joins the boundaries of one side of a lane in their order; each piece is turned around if its far end lies nearer to
/// where the line so far ends. Empty if a boundary is unknown or has fewer than two points.
Polyline JoinBoundaries(const google::protobuf::RepeatedPtrField<osi3::Identifier>& ids, const std::unordered_map<std::uint64_t, Polyline>& boundaries) {
    Polyline joined;
    for (const auto& id : ids) {
        const auto found = boundaries.find(id.value());
        if (found == boundaries.end() || found->second.size() < 2) {
            return {};
        }
        Polyline piece = found->second;
        if (!joined.empty()) {
            const glm::vec2 end = joined.back();
            if (glm::distance(piece.back(), end) < glm::distance(piece.front(), end)) {
                std::reverse(piece.begin(), piece.end());
            }
        } else if (ids.size() > 1) {
            // Orient the first piece so that it ends where the second one starts.
            const auto next = boundaries.find(ids.Get(1).value());
            if (next != boundaries.end() && !next->second.empty()) {
                const float to_front = std::min(glm::distance(piece.front(), next->second.front()), glm::distance(piece.front(), next->second.back()));
                const float to_back = std::min(glm::distance(piece.back(), next->second.front()), glm::distance(piece.back(), next->second.back()));
                if (to_front < to_back) {
                    std::reverse(piece.begin(), piece.end());
                }
            }
        }
        joined.insert(joined.end(), piece.begin(), piece.end());
    }
    return joined;
}

/// The two sides of a lane drawn around its centerline with the default half width.
std::pair<Polyline, Polyline> CenterlineSides(const Polyline& centerline) {
    Polyline left;
    Polyline right;
    for (std::size_t i = 0; i < centerline.size(); ++i) {
        const glm::vec2 before = centerline[i == 0 ? 0 : i - 1];
        const glm::vec2 after = centerline[std::min(i + 1, centerline.size() - 1)];
        const glm::vec2 direction = after - before;
        const float length = glm::length(direction);
        if (length <= 0.0F) {
            continue;  // repeated point
        }
        const glm::vec2 normal = glm::vec2(-direction.y, direction.x) / length;
        left.push_back(centerline[i] + (normal * kDefaultLaneHalfWidth));
        right.push_back(centerline[i] - (normal * kDefaultLaneHalfWidth));
    }
    return {left, right};
}

/// Extends a line along its last segment up to across from a point, if the point lies beyond its end.
void ExtendBackTo(Polyline& line, const glm::vec2& target) {
    const glm::vec2 last = line.back() - line[line.size() - 2];
    const float length = glm::length(last);
    if (length <= 0.0F) {
        return;
    }
    const glm::vec2 direction = last / length;
    const float beyond = glm::dot(target - line.back(), direction);
    if (beyond > 0.0F) {
        line.push_back(line.back() + (direction * beyond));
    }
}

/// Lets both sides of a lane start and end across from each other: a boundary that ends before the other, such as a
/// dashed center line that stops before the road ends, is extended, so the lane's surface reaches its ends.
void MatchEnds(Polyline& left, Polyline& right) {
    for (int end = 0; end < 2; ++end) {
        ExtendBackTo(left, right.back());
        ExtendBackTo(right, left.back());
        std::reverse(left.begin(), left.end());
        std::reverse(right.begin(), right.end());
    }
}

/// Triangulates the strip between two lines that run in the same direction: each step advances along the line whose
/// next diagonal is shorter, which handles lines with different numbers of points.
void AppendStrip(const Polyline& left, const Polyline& right, const glm::vec3& color, std::vector<render::FlatVertex>& triangles) {
    const auto vertex = [&color](const glm::vec2& point) { return render::FlatVertex {glm::vec3(point, 0.0F), color}; };
    std::size_t i = 0;
    std::size_t j = 0;
    while (i + 1 < left.size() || j + 1 < right.size()) {
        const bool advance_left = j + 1 >= right.size() || (i + 1 < left.size() && glm::distance(left[i + 1], right[j]) <= glm::distance(left[i], right[j + 1]));
        if (advance_left) {
            triangles.insert(triangles.end(), {vertex(left[i]), vertex(left[i + 1]), vertex(right[j])});
            ++i;
        } else {
            triangles.insert(triangles.end(), {vertex(left[i]), vertex(right[j + 1]), vertex(right[j])});
            ++j;
        }
    }
}

/// The two sides of a lane's surface, running in the same direction; empty if the lane has neither boundaries on both
/// sides nor a centerline.
std::pair<Polyline, Polyline> LaneSides(const osi3::Lane_Classification& classification, const std::unordered_map<std::uint64_t, Polyline>& boundaries) {
    Polyline left = JoinBoundaries(classification.left_lane_boundary_id(), boundaries);
    Polyline right = JoinBoundaries(classification.right_lane_boundary_id(), boundaries);
    if (left.size() < 2 || right.size() < 2) {
        const Polyline centerline = ToPolyline(classification.centerline());
        if (centerline.size() < 2) {
            return {};
        }
        return CenterlineSides(centerline);
    }
    const float same = glm::distance(left.front(), right.front()) + glm::distance(left.back(), right.back());
    const float opposite = glm::distance(left.front(), right.back()) + glm::distance(left.back(), right.front());
    if (opposite < same) {
        std::reverse(right.begin(), right.end());
    }
    MatchEnds(left, right);
    return {left, right};
}

/// Rotates a vector of the vehicle frame by the yaw into the world frame.
glm::vec2 Rotate(const glm::vec2& vector, const double yaw) {
    const auto cosine = static_cast<float>(std::cos(yaw));
    const auto sine = static_cast<float>(std::sin(yaw));
    return {(cosine * vector.x) - (sine * vector.y), (sine * vector.x) + (cosine * vector.y)};
}

/// The wheels of a vehicle in its own frame (x forward, y left, relative to the bounding box center).
std::vector<glm::vec2> VehicleFrameWheels(const osi3::MovingObject& vehicle) {
    std::vector<glm::vec2> wheels;
    for (const auto& wheel : vehicle.vehicle_attributes().wheel_data()) {
        const glm::vec2 position(static_cast<float>(wheel.position().x()), static_cast<float>(wheel.position().y()));
        if (wheel.has_position() && IsFinite(position)) {
            wheels.push_back(position);
        }
    }
    if (!wheels.empty()) {
        return wheels;
    }
    const auto along = static_cast<float>(kAssumedAxleShare * vehicle.base().dimension().length());
    const auto across = static_cast<float>(kAssumedTrackShare * vehicle.base().dimension().width());
    return {{-along, across}, {-along, -across}, {along, across}, {along, -across}};
}

double WaterFilmUnder(const osi3::MovingObject& vehicle, const std::map<std::uint64_t, double>& lane_water_films) {
    for (const auto& lane : vehicle.moving_object_classification().assigned_lane_id()) {
        const auto found = lane_water_films.find(lane.value());
        if (found != lane_water_films.end()) {
            return found->second;
        }
    }
    double largest = 0.0;
    for (const auto& [id, water_film] : lane_water_films) {
        if (std::isfinite(water_film)) {
            largest = std::max(largest, water_film);
        }
    }
    return largest;
}

}  // namespace

glm::vec3 WetnessMapColor(const weather::RoadWetness& wetness) {
    return {wetness.film, 1.0F - std::min(1.0F, weather::PuddleThreshold(wetness.puddle_share)), wetness.standing_water};
}

std::map<std::uint64_t, double> LaneWaterFilms(const osi3::GroundTruth& ground_truth) {
    std::map<std::uint64_t, double> films;
    for (const auto& lane : ground_truth.lane()) {
        if (lane.classification().has_road_condition() && lane.classification().road_condition().has_surface_water_film()) {
            films[lane.id().value()] = lane.classification().road_condition().surface_water_film();
        }
    }
    return films;
}

std::vector<render::FlatVertex> LaneWetnessTriangles(const osi3::GroundTruth& ground_truth) {
    std::vector<render::FlatVertex> triangles;
    std::unordered_map<std::uint64_t, Polyline> boundaries;
    for (const auto& lane : ground_truth.lane()) {
        const auto& classification = lane.classification();
        const weather::RoadWetness wetness = weather::RoadWetnessFromWaterFilm(classification.road_condition().surface_water_film());
        if (!wetness.IsWet()) {
            continue;
        }
        if (boundaries.empty()) {
            for (const auto& boundary : ground_truth.lane_boundary()) {
                Polyline line;
                for (const auto& point : boundary.boundary_line()) {
                    const glm::vec2 position(static_cast<float>(point.position().x()), static_cast<float>(point.position().y()));
                    if (IsFinite(position)) {
                        line.push_back(position);
                    }
                }
                boundaries.emplace(boundary.id().value(), std::move(line));
            }
        }
        const auto [left, right] = LaneSides(classification, boundaries);
        if (left.size() >= 2 && right.size() >= 2) {
            AppendStrip(left, right, WetnessMapColor(wetness), triangles);
        }
    }
    return triangles;
}

std::vector<weather::SprayVehicle> SprayVehiclesOf(const osi3::GroundTruth& ground_truth, const std::map<std::uint64_t, double>& lane_water_films) {
    std::vector<weather::SprayVehicle> vehicles;
    for (const auto& object : ground_truth.moving_object()) {
        if (object.type() != osi3::MovingObject_Type_TYPE_VEHICLE) {
            continue;
        }
        const osi3::BaseMoving& base = object.base();
        const glm::vec3 center(static_cast<float>(base.position().x()), static_cast<float>(base.position().y()), static_cast<float>(base.position().z()));
        const glm::vec3 velocity(static_cast<float>(base.velocity().x()), static_cast<float>(base.velocity().y()), static_cast<float>(base.velocity().z()));
        if (!std::isfinite(center.x) || !std::isfinite(center.y) || !std::isfinite(center.z) || !std::isfinite(velocity.x) || !std::isfinite(velocity.y)) {
            continue;
        }
        weather::SprayVehicle vehicle;
        vehicle.id = object.id().value();
        vehicle.velocity = velocity;
        vehicle.water_film_mm = WaterFilmUnder(object, lane_water_films);
        const float ground = center.z - (0.5F * static_cast<float>(base.dimension().height()));
        for (const glm::vec2& wheel : VehicleFrameWheels(object)) {
            const glm::vec2 offset = Rotate(wheel, base.orientation().yaw());
            const float share = wheel.x > 0.0F ? kFrontWheelSprayShare : 1.0F;
            vehicle.wheels.push_back(weather::SprayWheel {glm::vec3(center.x + offset.x, center.y + offset.y, ground), wheel.y < 0.0F ? -1.0F : 1.0F, share});
        }
        vehicles.push_back(std::move(vehicle));
    }
    return vehicles;
}

}  // namespace vecosim::visualization
