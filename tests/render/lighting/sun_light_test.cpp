// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/lighting/sun_light.h"

#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/trigonometric.hpp>
#include <gtest/gtest.h>

namespace vecosim::render {
namespace {

constexpr float kTolerance = 1e-5F;
constexpr std::optional<SkyType> kNoSky = std::nullopt;

/// A request that lights the scene from the given angles in degrees.
SunLightRequest ManualLightRequest(const float azimuth_degrees, const float elevation_degrees) {
    SunLightRequest request;
    request.azimuth_degrees = azimuth_degrees;
    request.elevation_degrees = elevation_degrees;
    return request;
}

/// Light settings with the directional light from the given angles and no sky.
LightSettings ManualLightSettings(const float azimuth_degrees, const float elevation_degrees) {
    LightSettings settings;
    settings.sun = ManualLightRequest(azimuth_degrees, elevation_degrees);
    settings.image_based_lighting = false;
    return settings;
}

std::vector<float> Azimuths() { return {0.0F, 20.0F, 45.0F, 90.0F, 135.0F, 180.0F}; }

std::vector<float> Elevations() { return {0.0F, 10.0F, 45.0F, 80.0F, 90.0F, 120.0F, 180.0F}; }

std::vector<SkyType> AllSkies() { return {SkyType::kClear, SkyType::kPartiallyCloudy, SkyType::kFullyClouded}; }

void ExpectVectorNear(const glm::vec3& actual, const glm::vec3& expected, const std::string& what) {
    EXPECT_NEAR(actual.x, expected.x, kTolerance) << what << " (x)";
    EXPECT_NEAR(actual.y, expected.y, kTolerance) << what << " (y)";
    EXPECT_NEAR(actual.z, expected.z, kTolerance) << what << " (z)";
}

TEST(SunLightDirectionTest, IsUnitLengthForEveryAngle) {
    for (const float azimuth : Azimuths()) {
        for (const float elevation : Elevations()) {
            EXPECT_NEAR(glm::length(SunDirection(ManualLightRequest(azimuth, elevation), kNoSky)), 1.0F, kTolerance) << "azimuth " << azimuth << ", elevation " << elevation;
        }
    }
}

TEST(SunLightDirectionTest, IsUnitLengthForEverySky) {
    for (const SkyType sky : AllSkies()) {
        EXPECT_NEAR(glm::length(SunDirection(ManualLightRequest(0.0F, 0.0F), sky)), 1.0F, kTolerance) << "sky " << static_cast<int>(sky);
    }
}

// The slider values are degrees and converted exactly once: an elevation of 90 degrees is straight overhead.
TEST(SunLightDirectionTest, TreatsTheElevationAsDegrees) {
    const auto straight_up = SunDirection(ManualLightRequest(0.0F, 90.0F), kNoSky);

    ExpectVectorNear(straight_up, {0.0F, 0.0F, 1.0F}, "An elevation of 90 degrees must point straight up (+z)");
}

TEST(SunLightDirectionTest, ZeroAndHundredEightyDegreesElevationLieInTheHorizontalPlane) {
    for (const float azimuth : Azimuths()) {
        EXPECT_NEAR(SunDirection(ManualLightRequest(azimuth, 0.0F), kNoSky).z, 0.0F, kTolerance) << "azimuth " << azimuth;
        EXPECT_NEAR(SunDirection(ManualLightRequest(azimuth, 180.0F), kNoSky).z, 0.0F, kTolerance) << "azimuth " << azimuth;
    }
}

// Elevations above 90 degrees move the sun across the sky to the opposite side.
TEST(SunLightDirectionTest, ElevationsBeyondTheZenithMirrorTheHorizontalDirection) {
    const auto rising = SunDirection(ManualLightRequest(90.0F, 30.0F), kNoSky);
    const auto setting = SunDirection(ManualLightRequest(90.0F, 150.0F), kNoSky);

    EXPECT_NEAR(rising.z, setting.z, kTolerance);
    EXPECT_NEAR(rising.x, -setting.x, kTolerance);
}

TEST(SunLightDirectionTest, AzimuthRotatesAroundTheWorldUpAxis) {
    // (sin(phi) cos(theta), cos(theta) cos(phi), sin(theta)) in the OSI frame (x forward, y left, z up).
    const float elevation = 30.0F;
    const float expected_height = std::sin(glm::radians(elevation));
    const float expected_horizontal = std::cos(glm::radians(elevation));

    ExpectVectorNear(SunDirection(ManualLightRequest(0.0F, elevation), kNoSky), {0.0F, expected_horizontal, expected_height}, "azimuth 0 (left)");
    ExpectVectorNear(SunDirection(ManualLightRequest(90.0F, elevation), kNoSky), {expected_horizontal, 0.0F, expected_height}, "azimuth 90 (forward)");
    ExpectVectorNear(SunDirection(ManualLightRequest(180.0F, elevation), kNoSky), {0.0F, -expected_horizontal, expected_height}, "azimuth 180 (right)");

    for (const float azimuth : Azimuths()) {
        EXPECT_NEAR(SunDirection(ManualLightRequest(azimuth, elevation), kNoSky).z, expected_height, kTolerance) << "The azimuth must not change the height of the light";
    }
}

TEST(SunLightDirectionTest, AnglesMatchTheDirectionFromAngles) {
    ExpectVectorNear(SunDirection(ManualLightRequest(33.0F, 66.0F), kNoSky), SunDirectionFromAngles(66.0F, 33.0F), "same formula");
}

TEST(SunLightDirectionTest, AVisibleSkyOverridesTheManualAngles) {
    ExpectVectorNear(SunDirection(ManualLightRequest(70.0F, 30.0F), SkyType::kPartiallyCloudy), BakedSkySunDirection(SkyType::kPartiallyCloudy),
                     "A rendered sky bakes its own sun direction");
}

TEST(SunLightBakedSkyTest, MatchesTheSunOfEachSkyEnvironmentMap) {
    // Measured in the y-up frame of the environment maps as (x, y_up, z) and stored in OSI axes as (x, -z, y_up).
    ExpectVectorNear(BakedSkySunDirection(SkyType::kClear), {-0.516231F, -0.705057F, 0.48621F}, "clear sky");
    ExpectVectorNear(BakedSkySunDirection(SkyType::kPartiallyCloudy), {-0.430682F, -0.590114F, 0.682846F}, "partially cloudy sky");
    ExpectVectorNear(BakedSkySunDirection(SkyType::kFullyClouded), {-0.566721F, -0.791713F, 0.228072F}, "fully clouded sky");
}

TEST(SunLightBakedSkyTest, EverySunIsAboveTheHorizon) {
    for (const SkyType sky : AllSkies()) {
        EXPECT_GT(BakedSkySunDirection(sky).z, 0.0F) << "sky " << static_cast<int>(sky);
    }
}

TEST(SunLightBakedSkyTest, GivesADistinctDirectionPerSky) {
    const auto clear = BakedSkySunDirection(SkyType::kClear);
    const auto partly = BakedSkySunDirection(SkyType::kPartiallyCloudy);
    const auto clouded = BakedSkySunDirection(SkyType::kFullyClouded);

    EXPECT_GT(glm::length(clear - partly), 0.1F);
    EXPECT_GT(glm::length(partly - clouded), 0.1F);
    EXPECT_GT(glm::length(clear - clouded), 0.1F);
}

TEST(SunLightCameraDirectionTest, PointsFromTheSceneBackAtTheViewer) {
    ExpectVectorNear(CameraLightDirection({0.0F, 0.0F, 5.0F}, {0.0F, 0.0F, 0.0F}), {0.0F, 0.0F, 1.0F}, "camera straight above the target");
    ExpectVectorNear(CameraLightDirection({-10.0F, 0.0F, 0.0F}, {0.0F, 0.0F, 0.0F}), {-1.0F, 0.0F, 0.0F}, "camera behind the target");
}

TEST(SunLightCameraDirectionTest, FallsBackToLightFromAboveWithoutViewDirection) {
    const glm::vec3 direction = CameraLightDirection({2.0F, 3.0F, 4.0F}, {2.0F, 3.0F, 4.0F});

    EXPECT_FALSE(glm::any(glm::isnan(direction)));
    ExpectVectorNear(direction, {0.0F, 0.0F, 1.0F}, "eye at the target");
}

TEST(SunLightCameraDirectionTest, IsUnitLength) { EXPECT_NEAR(glm::length(CameraLightDirection({3.0F, -4.0F, 12.0F}, {1.0F, 1.0F, 1.0F})), 1.0F, kTolerance); }

// Pins the equivalence with the formula this function replaces, which inverted the view matrix.
TEST(SunLightCameraDirectionTest, EqualsTheViewSpaceBackwardAxisTransformedBackToWorldSpace) {
    const glm::vec3 eye {12.0F, 34.0F, -7.0F};
    const glm::vec3 center {-2.0F, 3.0F, 4.0F};
    const glm::vec3 up {0.0F, 0.0F, 1.0F};

    const auto from_inverse_view = glm::vec3(glm::inverse(glm::lookAt(eye, center, up)) * glm::vec4(0.0F, 0.0F, 1.0F, 0.0F));

    ExpectVectorNear(CameraLightDirection(eye, center), from_inverse_view, "The camera light must match the inverted view matrix");
}

TEST(SunLightIntensityTest, IsTheLightColorScaledByTheFactor) {
    SunLightRequest request = ManualLightRequest(0.0F, 0.0F);
    request.light_color = {0.5F, 0.25F, 1.0F};
    request.intensity_factor = 4.0F;

    ExpectVectorNear(SunIntensity(request), {2.0F, 1.0F, 4.0F}, "The color must be scaled per channel");
}

TEST(SunLightIntensityTest, KeepsTheLightColorInsteadOfBroadcastingTheFactor) {
    SunLightRequest request = ManualLightRequest(0.0F, 0.0F);
    request.light_color = {1.0F, 0.0F, 0.0F};
    request.intensity_factor = 2.0F;

    const auto intensity = SunIntensity(request);

    EXPECT_NEAR(intensity.r, 2.0F, kTolerance);
    EXPECT_NEAR(intensity.g, 0.0F, kTolerance) << "A red light must not leak into the green channel";
    EXPECT_NEAR(intensity.b, 0.0F, kTolerance) << "A red light must not leak into the blue channel";
}

TEST(SunLightIntensityTest, IsNeutralInTheAmbientMode) {
    SunLightRequest request = ManualLightRequest(0.0F, 0.0F);
    request.light_color = {1.0F, 0.0F, 0.0F};
    request.intensity_factor = 100.0F;
    request.is_ambient = true;

    ExpectVectorNear(SunIntensity(request), {5.0F, 5.0F, 5.0F}, "The ambient mode ignores the color and the factor");
}

TEST(SunLightIntensityTest, DefaultsAreAWhiteLightOfIntensityFiveAt45Degrees) {
    const SunLightRequest request;

    ExpectVectorNear(SunIntensity(request), {5.0F, 5.0F, 5.0F}, "default intensity");
    EXPECT_FLOAT_EQ(request.elevation_degrees, 45.0F);
    EXPECT_FLOAT_EQ(request.azimuth_degrees, 0.0F);
    EXPECT_NEAR(SunDirection(request, kNoSky).z, std::sin(glm::radians(45.0F)), kTolerance);
}

TEST(SunLightSettingsTest, DefaultsShowTheClearSkyWithLowShadows) {
    const LightSettings settings;

    EXPECT_FALSE(settings.light_from_camera);
    EXPECT_TRUE(settings.image_based_lighting);
    EXPECT_EQ(settings.sky, SkyType::kClear);
    EXPECT_EQ(settings.shadows, ShadowQuality::kLow);
}

TEST(SunLightComputeTest, CombinesTheDirectionAndTheIntensityOfTheFrame) {
    LightSettings settings = ManualLightSettings(0.0F, 90.0F);
    settings.sun.intensity_factor = 3.0F;

    const auto light = ComputeSunLight(settings, kNoSky, {5.0F, 0.0F, 0.0F}, {0.0F, 0.0F, 0.0F});

    ExpectVectorNear(light.direction, {0.0F, 0.0F, 1.0F}, "direction");
    ExpectVectorNear(light.intensity, {3.0F, 3.0F, 3.0F}, "intensity");
}

TEST(SunLightComputeTest, TheShownSkyDecidesTheSunDirection) {
    const LightSettings settings = ManualLightSettings(90.0F, 10.0F);

    ExpectVectorNear(ComputeSunLight(settings, SkyType::kFullyClouded, {}, {1.0F, 0.0F, 0.0F}).direction, BakedSkySunDirection(SkyType::kFullyClouded), "shown sky");
    ExpectVectorNear(ComputeSunLight(settings, kNoSky, {}, {1.0F, 0.0F, 0.0F}).direction, SunDirectionFromAngles(10.0F, 90.0F), "no sky shown (e.g. failed to load)");
}

TEST(SunLightComputeTest, TheCameraLightOverridesTheSunDirectionButNotTheIntensity) {
    LightSettings settings = ManualLightSettings(0.0F, 90.0F);
    settings.light_from_camera = true;
    settings.sun.light_color = {0.5F, 0.5F, 0.5F};
    settings.sun.intensity_factor = 2.0F;

    const auto light = ComputeSunLight(settings, kNoSky, {5.0F, 0.0F, 0.0F}, {0.0F, 0.0F, 0.0F});

    ExpectVectorNear(light.direction, {1.0F, 0.0F, 0.0F}, "The camera light points back at the viewer");
    ExpectVectorNear(light.intensity, {1.0F, 1.0F, 1.0F}, "intensity");
}

TEST(SunLightComputeTest, TheCameraLightAlsoOverridesAVisibleSky) {
    LightSettings settings = ManualLightSettings(0.0F, 0.0F);
    settings.light_from_camera = true;

    const auto light = ComputeSunLight(settings, SkyType::kClear, {5.0F, 0.0F, 0.0F}, {0.0F, 0.0F, 0.0F});

    ExpectVectorNear(light.direction, {1.0F, 0.0F, 0.0F}, "The camera light wins over the baked sky sun");
}

}  // namespace
}  // namespace vecosim::render
