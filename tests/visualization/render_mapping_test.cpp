// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "visualization/render_mapping.h"

#include <gtest/gtest.h>

#include "visualization/render_options.h"
#include "visualization/warning_options.h"

namespace vecosim::visualization {
namespace {

LightingOptions WithMode(const LightingMode mode) {
    LightingOptions options;
    options.mode = mode;
    return options;
}

TEST(RenderMappingTest, SkyUsesImageBasedLighting) {
    const auto settings = ToLightSettings(WithMode(LightingMode::kSky), RenderOptions {}, true);

    EXPECT_TRUE(settings.image_based_lighting);
    EXPECT_FALSE(settings.light_from_camera);
    EXPECT_FALSE(settings.sun.is_ambient);
}

TEST(RenderMappingTest, SkyWithoutAssetsFallsBackToTheSun) {
    const auto settings = ToLightSettings(WithMode(LightingMode::kSky), RenderOptions {}, false);

    EXPECT_FALSE(settings.image_based_lighting);
    EXPECT_FALSE(settings.light_from_camera);
}

TEST(RenderMappingTest, LightFromViewPointUsesTheCameraWithoutSky) {
    const auto settings = ToLightSettings(WithMode(LightingMode::kLightFromViewPoint), RenderOptions {}, true);

    EXPECT_TRUE(settings.light_from_camera);
    EXPECT_FALSE(settings.image_based_lighting);
}

TEST(RenderMappingTest, DirectionalLightUsesTheSunAnglesWithoutSky) {
    LightingOptions lighting = WithMode(LightingMode::kDirectionalLight);
    lighting.sun_elevation_degrees = 120.0F;
    lighting.sun_azimuth_degrees = 30.0F;

    const auto settings = ToLightSettings(lighting, RenderOptions {}, true);

    EXPECT_FALSE(settings.light_from_camera);
    EXPECT_FALSE(settings.image_based_lighting);
    EXPECT_FLOAT_EQ(settings.sun.elevation_degrees, 120.0F);
    EXPECT_FLOAT_EQ(settings.sun.azimuth_degrees, 30.0F);
}

TEST(RenderMappingTest, AmbientColoringTurnsOffTheCameraLight) {
    LightingOptions lighting = WithMode(LightingMode::kLightFromViewPoint);
    lighting.scene_coloring = SceneColoring::kAmbient;

    const auto settings = ToLightSettings(lighting, RenderOptions {}, true);

    EXPECT_TRUE(settings.sun.is_ambient);
    EXPECT_FALSE(settings.light_from_camera);
}

TEST(RenderMappingTest, PassesLightColorIntensitySkyAndShadows) {
    RenderOptions render;
    render.light_color = glm::vec3(1.0F, 0.5F, 0.25F);
    render.light_intensity = 12.0F;
    render.sky = Sky::kPartiallyCloudy;
    render.shadows = ShadowQuality::kHigh;

    const auto settings = ToLightSettings(LightingOptions {}, render, true);

    EXPECT_EQ(settings.sun.light_color, render.light_color);
    EXPECT_FLOAT_EQ(settings.sun.intensity_factor, 12.0F);
    EXPECT_EQ(settings.sky, render::SkyType::kPartiallyCloudy);
    EXPECT_EQ(settings.shadows, render::ShadowQuality::kHigh);
}

TEST(RenderMappingTest, MapsEverySkyAndShadowQuality) {
    RenderOptions render;
    render.sky = Sky::kFullyClouded;
    render.shadows = ShadowQuality::kOff;
    EXPECT_EQ(ToLightSettings(LightingOptions {}, render, true).sky, render::SkyType::kFullyClouded);
    EXPECT_EQ(ToLightSettings(LightingOptions {}, render, true).shadows, render::ShadowQuality::kOff);

    render.sky = Sky::kClear;
    render.shadows = ShadowQuality::kMedium;
    EXPECT_EQ(ToLightSettings(LightingOptions {}, render, true).sky, render::SkyType::kClear);
    EXPECT_EQ(ToLightSettings(LightingOptions {}, render, true).shadows, render::ShadowQuality::kMedium);

    render.shadows = ShadowQuality::kUltra;
    EXPECT_EQ(ToLightSettings(LightingOptions {}, render, true).shadows, render::ShadowQuality::kUltra);
    render.shadows = ShadowQuality::kLow;
    EXPECT_EQ(ToLightSettings(LightingOptions {}, render, true).shadows, render::ShadowQuality::kLow);
}

TEST(RenderMappingTest, BackgroundIsOpaqueBackgroundColor) {
    RenderOptions render;
    render.background_color = glm::vec3(0.1F, 0.2F, 0.3F);

    EXPECT_EQ(BackgroundColor(render), glm::vec4(0.1F, 0.2F, 0.3F, 1.0F));
}

TEST(RenderMappingTest, CloudCoverOverridesTheSelectedSkyWhileTheEffectsAreEnabled) {
    RenderOptions render;
    render.sky = Sky::kClear;

    EXPECT_EQ(ToLightSettings(LightingOptions {}, render, true, weather::CloudCover::kOvercast, true).sky, render::SkyType::kFullyClouded);
    EXPECT_EQ(ToLightSettings(LightingOptions {}, render, true, weather::CloudCover::kOvercast, false).sky, render::SkyType::kClear);
    EXPECT_EQ(ToLightSettings(LightingOptions {}, render, true, std::nullopt, true).sky, render::SkyType::kClear);
}

TEST(RenderMappingTest, DefaultAndAmbientAreNoFalseColor) {
    EXPECT_FALSE(IsFalseColor(SceneColoring::kDefault));
    EXPECT_FALSE(IsFalseColor(SceneColoring::kAmbient));
    EXPECT_EQ(ToFalseColorMode(SceneColoring::kDefault), render::FalseColorMode::kOff);
    EXPECT_EQ(ToFalseColorMode(SceneColoring::kAmbient), render::FalseColorMode::kOff);
}

TEST(RenderMappingTest, IdColoringsAreFalseColors) {
    EXPECT_EQ(ToFalseColorMode(SceneColoring::kPrimitiveId), render::FalseColorMode::kPrimitiveId);
    EXPECT_EQ(ToFalseColorMode(SceneColoring::kGeometryId), render::FalseColorMode::kGeometryId);
    EXPECT_EQ(ToFalseColorMode(SceneColoring::kMaterialId), render::FalseColorMode::kMaterialId);
    EXPECT_EQ(ToFalseColorMode(SceneColoring::kOpenMaterialExistence), render::FalseColorMode::kOpenMaterialExistence);
    EXPECT_EQ(ToFalseColorMode(SceneColoring::kOpenMaterialId), render::FalseColorMode::kOpenMaterialId);
    for (const auto coloring :
         {SceneColoring::kPrimitiveId, SceneColoring::kGeometryId, SceneColoring::kMaterialId, SceneColoring::kOpenMaterialExistence, SceneColoring::kOpenMaterialId}) {
        EXPECT_TRUE(IsFalseColor(coloring));
    }
}

TEST(RenderMappingTest, OnlyTheOpenMaterialColoringsAreOpenMaterialColorings) {
    EXPECT_TRUE(IsOpenMaterialColoring(SceneColoring::kOpenMaterialExistence));
    EXPECT_TRUE(IsOpenMaterialColoring(SceneColoring::kOpenMaterialId));
    for (const auto coloring : {SceneColoring::kDefault, SceneColoring::kAmbient, SceneColoring::kPrimitiveId, SceneColoring::kGeometryId, SceneColoring::kMaterialId}) {
        EXPECT_FALSE(IsOpenMaterialColoring(coloring));
    }
}

TEST(RenderMappingTest, FalseColorsFollowTheAssetFileAndItsOpenMaterials) {
    assets::ModelData model;
    model.asset_file = "/models/car.xoma";
    assets::OpenMaterialAssignment valid;
    valid.existence = assets::OpenMaterialExistence::kValid;
    valid.id_color = glm::vec3(0.25F, 0.5F, 0.75F);
    assets::OpenMaterialAssignment invalid;
    invalid.existence = assets::OpenMaterialExistence::kInvalid;
    invalid.id_color = assets::kInvalidOpenMaterialIdColor;
    model.open_materials.materials = {valid, invalid, assets::OpenMaterialAssignment {}};

    const render::ModelFalseColors colors = FalseColorsOf(model);

    EXPECT_EQ(colors.id_offset, render::FalseColorIdOffset("/models/car.xoma"));
    ASSERT_EQ(colors.materials.size(), 3U);
    EXPECT_EQ(colors.materials[0].open_material_existence, 1);
    EXPECT_EQ(colors.materials[0].open_material_id_color, glm::vec3(0.25F, 0.5F, 0.75F));
    EXPECT_EQ(colors.materials[1].open_material_existence, 2);
    EXPECT_EQ(colors.materials[1].open_material_id_color, glm::vec3(0.0F, 1.0F, 0.0F));
    EXPECT_EQ(colors.materials[2].open_material_existence, 0);
    EXPECT_EQ(colors.materials[2].open_material_id_color, glm::vec3(1.0F, 0.0F, 0.0F));
}

TEST(RenderMappingTest, GeneratedModelsShareTheOffsetOfAnEmptyPath) {
    const render::ModelFalseColors colors = FalseColorsOf(assets::ModelData {});

    EXPECT_EQ(colors.id_offset, render::FalseColorIdOffset(""));
    EXPECT_TRUE(colors.materials.empty());
}

TEST(RenderMappingTest, MissingOpenMaterialNoticeIsDueOnceInOpenMaterialColorings) {
    EXPECT_TRUE(MissingOpenMaterialNoticeDue(SceneColoring::kOpenMaterialExistence, true, false, true));
    EXPECT_TRUE(MissingOpenMaterialNoticeDue(SceneColoring::kOpenMaterialId, true, false, true));
    EXPECT_FALSE(MissingOpenMaterialNoticeDue(SceneColoring::kMaterialId, true, false, true)) << "no tiles in other colorings";
    EXPECT_FALSE(MissingOpenMaterialNoticeDue(SceneColoring::kOpenMaterialId, false, false, true)) << "switched off";
    EXPECT_FALSE(MissingOpenMaterialNoticeDue(SceneColoring::kOpenMaterialId, true, true, true)) << "once per session";
    EXPECT_FALSE(MissingOpenMaterialNoticeDue(SceneColoring::kOpenMaterialId, true, false, false)) << "nothing is missing";
}

TEST(RenderMappingTest, MissingOpenMaterialNoticeExplainsTheTiles) {
    const report::Report notice = MissingOpenMaterialNotice();

    EXPECT_EQ(notice.severity, report::Severity::kInfo);
    EXPECT_NE(notice.message.find("red"), std::string::npos);
    EXPECT_NE(notice.message.find("orange"), std::string::npos);
    EXPECT_FALSE(notice.hint.empty());
}

TEST(RenderMappingTest, FalseColorsSuppressTheWeather) {
    weather::WeatherConditions conditions;
    conditions.rain_rate_mm_per_hour = 16.6;
    conditions.fog_visibility_meters = 450.0;

    const weather::WeatherParameters parameters = ToWeatherParameters(conditions, true, SceneColoring::kGeometryId, true);

    EXPECT_FALSE(parameters.rain_enabled);
    EXPECT_FALSE(parameters.haze_enabled);
}

TEST(WarningOptionsTest, MapsToTheReportFilter) {
    WarningOptions options;
    options.invalid_asset_files = false;
    options.invalid_material_files = false;

    const assets::OpenMaterialReportFilter filter = ToReportFilter(options);

    EXPECT_FALSE(filter.asset_files);
    EXPECT_TRUE(filter.material_mapping_files);
    EXPECT_FALSE(filter.material_files);
    EXPECT_TRUE(options != WarningOptions {});
    EXPECT_TRUE(WarningOptions {} == WarningOptions {});
}

TEST(RenderMappingTest, ReadsTheWeatherOfTheGroundTruth) {
    osi3::GroundTruth ground_truth;
    EXPECT_DOUBLE_EQ(WeatherConditionsOf(ground_truth).rain_rate_mm_per_hour, 0.0);
    EXPECT_FALSE(WeatherConditionsOf(ground_truth).cloud_cover.has_value());

    auto* conditions = ground_truth.mutable_environmental_conditions();
    conditions->set_precipitation(osi3::EnvironmentalConditions_Precipitation_PRECIPITATION_HEAVY);
    conditions->mutable_clouds()->set_fractional_cloud_cover(osi3::EnvironmentalConditions_CloudLayer_FractionalCloudCover_FRACTIONAL_CLOUD_COVER_FOUR_OKTAS);

    const weather::WeatherConditions weather = WeatherConditionsOf(ground_truth);
    EXPECT_DOUBLE_EQ(weather.rain_rate_mm_per_hour, 16.6);
    EXPECT_EQ(weather.cloud_cover, weather::CloudCover::kPartlyCloudy);
}

TEST(RenderMappingTest, WeatherParametersFollowTheConditionsWhileTheEffectsAreEnabled) {
    weather::WeatherConditions conditions;
    conditions.rain_rate_mm_per_hour = 16.6;
    conditions.fog_visibility_meters = 450.0;

    const weather::WeatherParameters shown = ToWeatherParameters(conditions, true, SceneColoring::kDefault, true);
    EXPECT_TRUE(shown.rain_enabled);
    EXPECT_TRUE(shown.haze_enabled);
    EXPECT_TRUE(ToWeatherParameters(conditions, true, SceneColoring::kAmbient, true).haze_enabled);
}

TEST(RenderMappingTest, WeatherParametersAreNeutralWhenTheEffectsAreSuppressed) {
    weather::WeatherConditions conditions;
    conditions.rain_rate_mm_per_hour = 16.6;
    conditions.fog_visibility_meters = 450.0;

    for (const auto& parameters : {ToWeatherParameters(conditions, false, SceneColoring::kDefault, true), ToWeatherParameters(conditions, true, SceneColoring::kDefault, false)}) {
        EXPECT_FALSE(parameters.rain_enabled);
        EXPECT_FALSE(parameters.haze_enabled);
        EXPECT_EQ(parameters.particle_count, 0);
    }
}

TEST(RenderMappingTest, WeatherAnimationRunsInSecondsOfTraceTime) {
    EXPECT_DOUBLE_EQ(WeatherAnimationSeconds(0), 0.0);
    EXPECT_DOUBLE_EQ(WeatherAnimationSeconds(2'500'000'000), 2.5);
}

TEST(RenderOptionsTest, AntiAliasingLevelsArePowersOfTwoUpToTheLimit) {
    EXPECT_EQ(AntiAliasingLevels(8), (std::vector<int> {0, 2, 4, 8}));
    EXPECT_EQ(AntiAliasingLevels(6), (std::vector<int> {0, 2, 4}));
    EXPECT_EQ(AntiAliasingLevels(1), (std::vector<int> {0}));
    EXPECT_EQ(AntiAliasingLevels(0), (std::vector<int> {0}));
}

SensorPointCloud CloudWithIntensities() {
    SensorPointCloud cloud;
    cloud.id = {PointCloudKind::kLidarDetection, 1};
    cloud.sensor_to_world = glm::mat4(2.0F);
    cloud.positions = std::make_shared<const std::vector<glm::vec3>>(std::vector<glm::vec3> {glm::vec3(1.0F), glm::vec3(2.0F)});
    cloud.values[PointChannel::kIntensity] = std::make_shared<const std::vector<float>>(std::vector<float> {10.0F, 30.0F});
    cloud.values[PointChannel::kObjectId] = std::make_shared<const std::vector<float>>(std::vector<float> {1.0F, 2.0F});
    cloud.extents[PointChannel::kIntensity].Include(10.0);
    cloud.extents[PointChannel::kIntensity].Include(30.0);
    return cloud;
}

TEST(PointCloudMappingTest, ColorsAValueChannelThroughTheColormapWithTheAutoRange) {
    const SensorPointCloud cloud = CloudWithIntensities();
    PointCloudStyle style = DefaultStyle(PointCloudKind::kLidarDetection);
    style.size_pixels = 7.0F;
    style.shape = PointShape::kStar;

    const render::PointCloudDrawItem item = ToPointCloudDrawItem(cloud, style);

    EXPECT_EQ(item.coloring, render::PointColoring::kColormap);
    EXPECT_EQ(item.positions, cloud.positions);
    EXPECT_EQ(item.values, cloud.values.at(PointChannel::kIntensity));
    EXPECT_EQ(item.model_matrix, cloud.sensor_to_world);
    EXPECT_NEAR(10.0F * item.colormap_scale + item.colormap_offset, 0.0F, 1e-6F);
    EXPECT_NEAR(30.0F * item.colormap_scale + item.colormap_offset, 1.0F, 1e-6F);
    EXPECT_FLOAT_EQ(item.size_pixels, 7.0F);
    EXPECT_EQ(item.shape, render::PointSprite::kStar);
}

TEST(PointCloudMappingTest, UsesTheUsersValueRange) {
    PointCloudStyle style = DefaultStyle(PointCloudKind::kLidarDetection);
    style.ranges[PointChannel::kIntensity] = RangeSetting {0.0, 100.0};

    const render::PointCloudDrawItem item = ToPointCloudDrawItem(CloudWithIntensities(), style);

    EXPECT_NEAR(50.0F * item.colormap_scale + item.colormap_offset, 0.5F, 1e-6F);
}

TEST(PointCloudMappingTest, SensorIdDrawsTheSolidColorAndObjectIdTheDistinctColors) {
    PointCloudStyle style = DefaultStyle(PointCloudKind::kLidarDetection);
    style.channel = PointChannel::kSensorId;
    style.color = glm::vec3(0.2F, 0.4F, 0.6F);

    const render::PointCloudDrawItem solid = ToPointCloudDrawItem(CloudWithIntensities(), style);
    style.channel = PointChannel::kObjectId;
    const render::PointCloudDrawItem distinct = ToPointCloudDrawItem(CloudWithIntensities(), style);

    EXPECT_EQ(solid.coloring, render::PointColoring::kSolid);
    EXPECT_EQ(solid.solid_color, glm::vec3(0.2F, 0.4F, 0.6F));
    EXPECT_EQ(solid.values, nullptr);
    EXPECT_EQ(distinct.coloring, render::PointColoring::kDistinctColors);
    EXPECT_NE(distinct.values, nullptr);
}

TEST(PointCloudMappingTest, AChannelWithoutValuesIsDrawnSolid) {
    PointCloudStyle style = DefaultStyle(PointCloudKind::kLidarDetection);
    style.channel = PointChannel::kReflectivity;

    EXPECT_EQ(ToPointCloudDrawItem(CloudWithIntensities(), style).coloring, render::PointColoring::kSolid);
}

TEST(PointCloudMappingTest, MapsEveryShapeToItsSprite) {
    EXPECT_EQ(ToPointSprite(PointShape::kCircle), render::PointSprite::kCircle);
    EXPECT_EQ(ToPointSprite(PointShape::kRing), render::PointSprite::kRing);
    EXPECT_EQ(ToPointSprite(PointShape::kRose), render::PointSprite::kRose);
    EXPECT_EQ(ToPointSprite(PointShape::kSquare), render::PointSprite::kSquare);
    EXPECT_EQ(ToPointSprite(PointShape::kStar), render::PointSprite::kStar);
}

}  // namespace
}  // namespace vecosim::visualization
