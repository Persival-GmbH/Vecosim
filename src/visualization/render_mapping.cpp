// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "visualization/render_mapping.h"

#include "render/frame_policy.h"
#include "visualization/sky_selection.h"

namespace vecosim::visualization {

namespace {

render::SkyType ToSkyType(const Sky sky) {
    switch (sky) {
        case Sky::kPartiallyCloudy:
            return render::SkyType::kPartiallyCloudy;
        case Sky::kFullyClouded:
            return render::SkyType::kFullyClouded;
        case Sky::kClear:
        default:
            return render::SkyType::kClear;
    }
}

render::ShadowQuality ToShadowQuality(const ShadowQuality quality) {
    switch (quality) {
        case ShadowQuality::kOff:
            return render::ShadowQuality::kOff;
        case ShadowQuality::kMedium:
            return render::ShadowQuality::kMedium;
        case ShadowQuality::kHigh:
            return render::ShadowQuality::kHigh;
        case ShadowQuality::kUltra:
            return render::ShadowQuality::kUltra;
        case ShadowQuality::kLow:
        default:
            return render::ShadowQuality::kLow;
    }
}

}  // namespace

render::LightSettings ToLightSettings(const LightingOptions& lighting, const RenderOptions& render, const bool sky_available, const std::optional<weather::CloudCover>& cloud_cover,
                                      const bool environmental_effects) {
    const bool is_ambient = lighting.scene_coloring == SceneColoring::kAmbient;
    render::LightSettings settings;
    settings.light_from_camera = lighting.mode == LightingMode::kLightFromViewPoint && !is_ambient;
    settings.image_based_lighting = lighting.mode == LightingMode::kSky && sky_available;
    settings.sky = DeriveEffectiveSkyType(ToSkyType(render.sky), cloud_cover, environmental_effects);
    settings.shadows = ToShadowQuality(render.shadows);
    settings.sun.elevation_degrees = lighting.sun_elevation_degrees;
    settings.sun.azimuth_degrees = lighting.sun_azimuth_degrees;
    settings.sun.light_color = render.light_color;
    settings.sun.intensity_factor = render.light_intensity;
    settings.sun.is_ambient = is_ambient;
    return settings;
}

glm::vec4 BackgroundColor(const RenderOptions& render) { return {render.background_color, 1.0F}; }

bool IsFalseColor(const SceneColoring coloring) { return ToFalseColorMode(coloring) != render::FalseColorMode::kOff; }

render::FalseColorMode ToFalseColorMode(const SceneColoring coloring) {
    switch (coloring) {
        case SceneColoring::kPrimitiveId:
            return render::FalseColorMode::kPrimitiveId;
        case SceneColoring::kGeometryId:
            return render::FalseColorMode::kGeometryId;
        case SceneColoring::kMaterialId:
            return render::FalseColorMode::kMaterialId;
        case SceneColoring::kOpenMaterialExistence:
            return render::FalseColorMode::kOpenMaterialExistence;
        case SceneColoring::kOpenMaterialId:
            return render::FalseColorMode::kOpenMaterialId;
        case SceneColoring::kDefault:
        case SceneColoring::kAmbient:
        default:
            return render::FalseColorMode::kOff;
    }
}

bool IsOpenMaterialColoring(const SceneColoring coloring) { return coloring == SceneColoring::kOpenMaterialExistence || coloring == SceneColoring::kOpenMaterialId; }

render::ModelFalseColors FalseColorsOf(const assets::ModelData& model) {
    render::ModelFalseColors colors;
    colors.id_offset = render::FalseColorIdOffset(model.asset_file.u8string());
    colors.materials.reserve(model.open_materials.materials.size());
    for (const auto& material : model.open_materials.materials) {
        colors.materials.push_back(render::MaterialFalseColor {static_cast<int>(material.existence), material.id_color});
    }
    return colors;
}

report::Report MissingOpenMaterialNotice() {
    return report::Report {report::Severity::kInfo, "3D view",
                           "Assets with missing OpenMATERIAL 3D materials are shown with red and black tiles, those with invalid or corrupted material files with "
                           "orange and black tiles.",
                           "Map every material of the 3D models to a valid OpenMATERIAL 3D material file in the material mapping (.xomm) of the asset."};
}

bool MissingOpenMaterialNoticeDue(const SceneColoring coloring, const bool notice_enabled, const bool already_reported, const bool scene_has_incomplete_assets) {
    return IsOpenMaterialColoring(coloring) && notice_enabled && !already_reported && scene_has_incomplete_assets;
}

weather::WeatherConditions WeatherConditionsOf(const osi3::GroundTruth& ground_truth) {
    return ground_truth.has_environmental_conditions() ? weather::WeatherConditionsFromOsi(ground_truth.environmental_conditions()) : weather::WeatherConditions {};
}

weather::WeatherParameters ToWeatherParameters(const weather::WeatherConditions& conditions, const bool show_environmental_effects, const SceneColoring coloring,
                                               const bool has_osi_content) {
    if (!render::WeatherEffectsEnabled(show_environmental_effects, IsFalseColor(coloring), has_osi_content)) {
        return {};
    }
    return weather::MakeWeatherParameters(conditions);
}

double WeatherAnimationSeconds(const std::int64_t frame_time_nanoseconds) {
    constexpr double kNanosecondsPerSecond = 1e9;
    return static_cast<double>(frame_time_nanoseconds) / kNanosecondsPerSecond;
}

render::PointSprite ToPointSprite(const PointShape shape) {
    switch (shape) {
        case PointShape::kRing:
            return render::PointSprite::kRing;
        case PointShape::kRose:
            return render::PointSprite::kRose;
        case PointShape::kSquare:
            return render::PointSprite::kSquare;
        case PointShape::kStar:
            return render::PointSprite::kStar;
        case PointShape::kCircle:
        default:
            return render::PointSprite::kCircle;
    }
}

render::PointCloudDrawItem ToPointCloudDrawItem(const SensorPointCloud& cloud, const PointCloudStyle& style) {
    render::PointCloudDrawItem item;
    item.positions = cloud.positions;
    item.model_matrix = cloud.sensor_to_world;
    item.solid_color = style.color;
    item.size_pixels = style.size_pixels;
    item.shape = ToPointSprite(style.shape);
    const auto values = cloud.values.find(style.channel);
    if (style.channel == PointChannel::kSensorId || values == cloud.values.end()) {
        return item;  // solid
    }
    item.values = values->second;
    if (style.channel == PointChannel::kObjectId) {
        item.coloring = render::PointColoring::kDistinctColors;
        return item;
    }
    const auto extent = cloud.extents.find(style.channel);
    const ColormapMapping mapping = MapToColormap(EffectiveRange(extent != cloud.extents.end() ? extent->second : ChannelExtent {}, style.RangeOf(style.channel)));
    item.coloring = render::PointColoring::kColormap;
    item.colormap_scale = mapping.scale;
    item.colormap_offset = mapping.offset;
    return item;
}

}  // namespace vecosim::visualization
