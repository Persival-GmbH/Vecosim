// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_VISUALIZATION_RENDER_MAPPING_H_
#define VECOSIM_VISUALIZATION_RENDER_MAPPING_H_

#include <cstdint>
#include <optional>

#include "osi_groundtruth.pb.h"
#include <glm/glm.hpp>

#include "assets/asset_loader.h"
#include "render/false_color.h"
#include "render/lighting/light_settings.h"
#include "render/point_cloud/point_cloud_geometry.h"
#include "report/report.h"
#include "visualization/lighting_options.h"
#include "visualization/point_cloud_style.h"
#include "visualization/render_options.h"
#include "visualization/sensor_point_clouds.h"
#include "weather/weather_conditions.h"
#include "weather/weather_parameters.h"

namespace vecosim::visualization {

/**
 * @brief Maps the user's lighting choices to the light settings of the render library.
 *
 * "Sky" turns on image-based lighting with the sky as background, lit by the sun baked into the sky; "Light from View
 * Point" lights from the camera; "Directional light" lights from the sun angles. Neither of the latter shows a sky.
 * The ambient coloring uses neutral light without the camera light.
 *
 * While the environmental effects are enabled, the cloud cover of the ground truth selects the sky instead of the
 * settings (see DeriveEffectiveSkyType()); the sun baked into that sky then lights the scene.
 *
 * @param lighting Options of the left viewport menu.
 * @param render Options of the settings window.
 * @param sky_available False if the sky assets are missing; the sky is then neither shown nor used for lighting.
 * @param cloud_cover Cloud cover of the current ground truth, or no value if it does not describe one.
 * @param environmental_effects True if the user enabled the environmental effects.
 * @return The light settings of the frame.
 */
render::LightSettings ToLightSettings(const LightingOptions& lighting, const RenderOptions& render, bool sky_available,
                                      const std::optional<weather::CloudCover>& cloud_cover = std::nullopt, bool environmental_effects = false);

/**
 * @brief Whether a scene coloring is a false color mode, which encodes information in the colors.
 *
 * The environmental effects are suppressed in these modes, see render::WeatherEffectsEnabled().
 *
 * @param coloring The scene coloring.
 * @return True for a false color mode; neither the default nor the ambient coloring is one.
 */
bool IsFalseColor(SceneColoring coloring);

/**
 * @param coloring The scene coloring.
 * @return The false color mode of the render library; kOff for the default and the ambient coloring.
 */
render::FalseColorMode ToFalseColorMode(SceneColoring coloring);

/**
 * @param coloring The scene coloring.
 * @return True for the colorings by OpenMATERIAL 3D material ("OpenMATERIAL 3D existence" and "OpenMATERIAL 3D ID").
 */
bool IsOpenMaterialColoring(SceneColoring coloring);

/**
 * @brief The false color data of a model.
 *
 * The id offset comes from the asset file path, so that the meshes and materials of different assets get different
 * colors; generated models (extruded base polygons) share the offset of an empty path. The OpenMATERIAL 3D information
 * follows ModelData::open_materials.
 *
 * @param model The loaded model.
 * @return The data for render::GpuModel::SetFalseColors().
 */
render::ModelFalseColors FalseColorsOf(const assets::ModelData& model);

/**
 * @brief The notice that missing or corrupted OpenMATERIAL 3D materials are shown as tiles.
 * @return An information report.
 */
report::Report MissingOpenMaterialNotice();

/**
 * @brief Whether the notice of MissingOpenMaterialNotice() is due.
 * @param coloring The scene coloring.
 * @param notice_enabled True if the user did not switch the notice off.
 * @param already_reported True if it was reported in this session.
 * @param scene_has_incomplete_assets True if a drawn asset has missing or corrupted OpenMATERIAL 3D materials.
 * @return True to report it now.
 */
bool MissingOpenMaterialNoticeDue(SceneColoring coloring, bool notice_enabled, bool already_reported, bool scene_has_incomplete_assets);

/**
 * @brief The weather of a ground truth.
 * @param ground_truth The ground truth of the frame.
 * @return Its environmental conditions as a physical weather description; clear, windless weather without them.
 */
weather::WeatherConditions WeatherConditionsOf(const osi3::GroundTruth& ground_truth);

/**
 * @brief The environmental effects to render for a frame.
 *
 * @param conditions The weather of the frame.
 * @param show_environmental_effects True if the user enabled the effects.
 * @param coloring The scene coloring; false color modes suppress the effects.
 * @param has_osi_content False when the scene is not built from OSI data.
 * @return The render parameters; neither haze nor rain if the effects are suppressed.
 */
weather::WeatherParameters ToWeatherParameters(const weather::WeatherConditions& conditions, bool show_environmental_effects, SceneColoring coloring, bool has_osi_content);

/**
 * @brief The animation time of the environmental effects.
 * @param frame_time_nanoseconds Time of the frame relative to the first frame of the trace (see playback::Timeline).
 * @return The time in seconds.
 */
double WeatherAnimationSeconds(std::int64_t frame_time_nanoseconds);

/**
 * @brief The background color of the frame, used where no sky is shown.
 * @param render Options of the settings window.
 * @return Opaque display color.
 */
glm::vec4 BackgroundColor(const RenderOptions& render);

/**
 * @param shape A point shape of the left menu.
 * @return The point sprite of the render library.
 */
render::PointSprite ToPointSprite(PointShape shape);

/**
 * @brief Maps a sensor point cloud and its style to a point cloud of the render library.
 *
 * Sensor ID draws the style's solid color, Object ID the distinct color of each point's object, every other channel
 * its values through the colormap with EffectiveRange() of the message's values and the style's range. A channel the
 * cloud has no values for is drawn in the solid color. The cloud shares the points and values of the point cloud.
 *
 * @param cloud The point cloud of the message.
 * @param style Its style; the visibility is not looked at.
 * @return The cloud to draw.
 */
render::PointCloudDrawItem ToPointCloudDrawItem(const SensorPointCloud& cloud, const PointCloudStyle& style);

}  // namespace vecosim::visualization

#endif  // VECOSIM_VISUALIZATION_RENDER_MAPPING_H_
