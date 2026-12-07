// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "weather/road_spray.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

#include <gtest/gtest.h>

namespace vecosim::weather {

namespace {

constexpr float kKmPerHourToMetersPerSecond = 1.0F / 3.6F;
constexpr double kFrameSeconds = 0.05;
constexpr std::uint64_t kVehicleId = 7;

/// A car driving along +x at a speed, with its rear wheels at x - 1.4 m and its front wheels at x + 1.4 m.
SprayVehicle Car(const double time, const float speed_m_per_s, const double water_film_mm, const std::uint64_t id = kVehicleId, const float y = 0.0F) {
    const float x = static_cast<float>(time) * speed_m_per_s;
    SprayVehicle car;
    car.id = id;
    car.velocity = glm::vec3(speed_m_per_s, 0.0F, 0.0F);
    car.water_film_mm = water_film_mm;
    for (const float along : {-1.4F, 1.4F}) {
        car.wheels.push_back(SprayWheel {glm::vec3(x + along, y + 0.8F, 0.0F), 1.0F});
        car.wheels.push_back(SprayWheel {glm::vec3(x + along, y - 0.8F, 0.0F), -1.0F});
    }
    return car;
}

/// Drives a car from time 0 to the end time and returns the spray.
RoadSpray Drive(const double end_time, const float speed_m_per_s, const double water_film_mm, const RoadSpraySettings& settings = {}) {
    RoadSpray spray(settings);
    for (int frame = 0; frame * kFrameSeconds <= end_time + 1e-9; ++frame) {
        const double time = frame * kFrameSeconds;
        spray.Update(time, {Car(time, speed_m_per_s, water_film_mm)});
    }
    return spray;
}

std::vector<SprayParticle> ParticlesAt(const RoadSpray& spray, const double time, const glm::vec3& wind = glm::vec3(0.0F)) {
    return spray.Particles(time, glm::vec3(0.0F, -30.0F, 5.0F), wind);
}

float MeanY(const std::vector<SprayParticle>& particles) {
    float sum = 0.0F;
    for (const auto& particle : particles) {
        sum += particle.position.y;
    }
    return particles.empty() ? 0.0F : sum / static_cast<float>(particles.size());
}

}  // namespace

TEST(SprayIntensityTest, ADryRoadOrASlowVehicleMakesNoSpray) {
    EXPECT_EQ(SprayIntensity(0.0, 30.0F), 0.0F);
    EXPECT_EQ(SprayIntensity(-1.0, 30.0F), 0.0F);
    EXPECT_EQ(SprayIntensity(std::nan(""), 30.0F), 0.0F);
    EXPECT_EQ(SprayIntensity(1.0, 0.0F), 0.0F);
    EXPECT_EQ(SprayIntensity(1.0, 20.0F * kKmPerHourToMetersPerSecond), 0.0F);
}

TEST(SprayIntensityTest, GrowsWithTheWaterFilmAndTheSpeed) {
    EXPECT_GT(SprayIntensity(1.0, 60.0F * kKmPerHourToMetersPerSecond), SprayIntensity(0.1, 60.0F * kKmPerHourToMetersPerSecond));
    EXPECT_GT(SprayIntensity(1.0, 80.0F * kKmPerHourToMetersPerSecond), SprayIntensity(1.0, 40.0F * kKmPerHourToMetersPerSecond));
    EXPECT_NEAR(SprayIntensity(1000.0, 200.0F * kKmPerHourToMetersPerSecond), 1.0F, 1e-6F);
    EXPECT_LE(SprayIntensity(50.0, 300.0F), 1.0F);
}

TEST(RoadSprayTest, NothingIsThrownUpWithoutVehicles) {
    RoadSpray spray;
    spray.Update(0.0, {});
    spray.Update(1.0, {});
    EXPECT_TRUE(ParticlesAt(spray, 1.0).empty());
}

TEST(RoadSprayTest, AStandingCarOrADryRoadMakesNoSpray) {
    EXPECT_TRUE(ParticlesAt(Drive(2.0, 0.0F, 10.0), 2.0).empty());
    EXPECT_TRUE(ParticlesAt(Drive(2.0, 30.0F, 0.0), 2.0).empty());
}

TEST(RoadSprayTest, AFastCarOnAWetRoadLeavesSprayBehindIt) {
    constexpr float kSpeed = 25.0F;
    const RoadSpray spray = Drive(2.0, kSpeed, 1.0);
    const std::vector<SprayParticle> particles = ParticlesAt(spray, 2.0);
    ASSERT_GT(particles.size(), 100U);
    const float rear_wheels = (2.0F * kSpeed) - 1.4F;
    const float front_wheels = (2.0F * kSpeed) + 1.4F;
    const RoadSpraySettings settings;
    std::size_t behind_the_car = 0;
    for (const auto& particle : particles) {
        EXPECT_LE(particle.position.x, front_wheels + 0.3F);  // never ahead of the car
        EXPECT_GE(particle.position.z, 0.0F);                 // never under the road
        behind_the_car += particle.position.x < rear_wheels ? 1U : 0U;
        EXPECT_GT(particle.radius, 0.0F);
        EXPECT_LE(particle.radius, settings.max_radius_meters);
        EXPECT_GT(particle.opacity, 0.0F);
        EXPECT_LE(particle.opacity, 1.0F);
        EXPECT_GE(particle.seed, 0.0F);
        EXPECT_LT(particle.seed, 1.0F);
    }
    EXPECT_GT(behind_the_car, particles.size() * 3 / 4);  // most of it trails behind the car
}

TEST(RoadSprayTest, TheWakeCarriesTheSprayAboveTheCar) {
    const std::vector<SprayParticle> particles = ParticlesAt(Drive(2.0, 30.0F, 1.0), 2.0);
    const auto highest = std::max_element(particles.begin(), particles.end(), [](const SprayParticle& a, const SprayParticle& b) { return a.position.z < b.position.z; });
    ASSERT_NE(highest, particles.end());
    EXPECT_GT(highest->position.z, 1.5F);  // above the roof of a car
}

TEST(RoadSprayTest, MoreWaterAndMoreSpeedThrowUpMoreSpray) {
    const std::size_t moist = ParticlesAt(Drive(2.0, 25.0F, 0.1), 2.0).size();
    const std::size_t wet = ParticlesAt(Drive(2.0, 25.0F, 1.0), 2.0).size();
    const std::size_t slow = ParticlesAt(Drive(2.0, 12.0F, 1.0), 2.0).size();
    EXPECT_GT(wet, moist);
    EXPECT_GT(wet, slow);
}

TEST(RoadSprayTest, TheSameFrameAlwaysShowsTheSameSpray) {
    const RoadSpray first = Drive(2.0, 25.0F, 1.0);
    const RoadSpray second = Drive(2.0, 25.0F, 1.0);
    const std::vector<SprayParticle> a = ParticlesAt(first, 2.0);
    const std::vector<SprayParticle> b = ParticlesAt(second, 2.0);
    ASSERT_EQ(a.size(), b.size());
    for (std::size_t i = 0; i < a.size(); ++i) {
        EXPECT_EQ(a[i].position, b[i].position);
        EXPECT_EQ(a[i].radius, b[i].radius);
        EXPECT_EQ(a[i].opacity, b[i].opacity);
    }
    // Pausing: the same frame again changes nothing.
    RoadSpray paused = Drive(2.0, 25.0F, 1.0);
    paused.Update(2.0, {Car(2.0, 25.0F, 1.0)});
    EXPECT_EQ(ParticlesAt(paused, 2.0).size(), a.size());
}

TEST(RoadSprayTest, TheSprayHardlyDependsOnTheFrameRate) {
    RoadSpray coarse;
    for (int frame = 0; frame <= 20; ++frame) {
        const double time = frame * 0.1;
        coarse.Update(time, {Car(time, 25.0F, 1.0)});
    }
    const auto fine_count = static_cast<double>(ParticlesAt(Drive(2.0, 25.0F, 1.0), 2.0).size());
    const auto coarse_count = static_cast<double>(ParticlesAt(coarse, 2.0).size());
    EXPECT_NEAR(coarse_count / fine_count, 1.0, 0.05);
}

void ExpectSameParticles(const std::vector<SprayParticle>& a, const std::vector<SprayParticle>& b) {
    ASSERT_EQ(a.size(), b.size());
    for (std::size_t i = 0; i < a.size(); ++i) {
        EXPECT_EQ(a[i].position, b[i].position);
        EXPECT_EQ(a[i].radius, b[i].radius);
        EXPECT_EQ(a[i].opacity, b[i].opacity);
    }
}

TEST(RoadSprayTest, AVehicleSeenForTheFirstTimeAlreadyHasItsSpray) {
    RoadSpray spray;
    spray.Update(5.0, {Car(5.0, 25.0F, 1.0)});
    const std::size_t at_once = ParticlesAt(spray, 5.0).size();
    const std::size_t after_driving = ParticlesAt(Drive(5.0, 25.0F, 1.0), 5.0).size();
    EXPECT_GT(at_once, 100U);
    EXPECT_NEAR(static_cast<double>(at_once) / static_cast<double>(after_driving), 1.0, 0.05);
}

TEST(RoadSprayTest, SeekingBackShowsTheSprayAsIfStartingThere) {
    RoadSpray spray = Drive(2.0, 25.0F, 1.0);
    spray.Update(0.5, {Car(0.5, 25.0F, 1.0)});
    RoadSpray fresh;
    fresh.Update(0.5, {Car(0.5, 25.0F, 1.0)});
    ExpectSameParticles(ParticlesAt(spray, 0.5), ParticlesAt(fresh, 0.5));
}

TEST(RoadSprayTest, ALongGapShowsTheSprayAsIfStartingThere) {
    RoadSpray spray = Drive(2.0, 25.0F, 1.0);
    spray.Update(10.0, {Car(10.0, 25.0F, 1.0)});
    RoadSpray fresh;
    fresh.Update(10.0, {Car(10.0, 25.0F, 1.0)});
    ExpectSameParticles(ParticlesAt(spray, 10.0), ParticlesAt(fresh, 10.0));
}

TEST(RoadSprayTest, TheSprayOfAVehicleThatLeftFadesOut) {
    const RoadSpraySettings settings;
    RoadSpray spray = Drive(2.0, 25.0F, 1.0);
    for (int frame = 1; frame * kFrameSeconds <= settings.max_lifetime_seconds + 0.2; ++frame) {
        spray.Update(2.0 + (frame * kFrameSeconds), {});
    }
    EXPECT_TRUE(ParticlesAt(spray, 2.0 + settings.max_lifetime_seconds + 0.2).empty());
    EXPECT_EQ(spray.TrackedVehicleCount(), 0U);
}

TEST(RoadSprayTest, TheWindBlowsTheSprayAway) {
    const RoadSpray spray = Drive(2.0, 25.0F, 1.0);
    const float calm = MeanY(ParticlesAt(spray, 2.0));
    const float windy = MeanY(ParticlesAt(spray, 2.0, glm::vec3(0.0F, 8.0F, 0.0F)));
    EXPECT_GT(windy, calm + 0.5F);
}

TEST(RoadSprayTest, TooManyParticlesKeepTheNearestSortedFromFarToNear) {
    RoadSpraySettings settings;
    settings.max_particles = 200;
    RoadSpray spray(settings);
    for (int frame = 0; frame <= 40; ++frame) {
        const double time = frame * kFrameSeconds;
        spray.Update(time, {Car(time, 25.0F, 1.0, 1, 0.0F), Car(time, 25.0F, 1.0, 2, 200.0F)});
    }
    const glm::vec3 camera(50.0F, -10.0F, 2.0F);
    const std::vector<SprayParticle> particles = spray.Particles(2.0, camera, glm::vec3(0.0F));
    ASSERT_EQ(particles.size(), 200U);
    for (std::size_t i = 1; i < particles.size(); ++i) {
        EXPECT_GE(glm::distance(particles[i - 1].position, camera), glm::distance(particles[i].position, camera));
    }
    // the far car's spray (around y = 200) is dropped in favor of the near one's
    EXPECT_TRUE(std::all_of(particles.begin(), particles.end(), [](const SprayParticle& particle) { return particle.position.y < 100.0F; }));
}

}  // namespace vecosim::weather
