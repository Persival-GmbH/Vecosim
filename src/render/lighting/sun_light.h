// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_LIGHTING_SUN_LIGHT_H_
#define VECOSIM_RENDER_LIGHTING_SUN_LIGHT_H_

#include <optional>

#include <glm/vec3.hpp>

#include "render/lighting/light_settings.h"

namespace vecosim::render {

/**
 * @brief The resolved directional light of one frame.
 *
 * The forward fragment shaders shade in world space: they derive the view vector from `camera_world_position -
 * position` and use `u_light_direction` directly as the light vector of the same space. The direction is therefore a
 * world-space vector in the OSI frame (x forward, y left, z up) the scene is rendered in.
 */
struct SunLight {
    glm::vec3 direction {0.0F, 0.0F, 1.0F};  ///< Unit vector from the surface toward the light, in world space.
    glm::vec3 intensity {5.0F};              ///< Radiance per color channel.
};

/**
 * @brief The sun direction baked into the given sky environment map.
 *
 * Every sky is a captured HDRI with the sun at a fixed place, so the scene has to be lit from that very direction for
 * the highlights and the shadows to agree with the visible sky.
 *
 * @param sky_type The sky that is actually being rendered.
 * @return The unit-length, world-space (OSI frame) direction toward the baked sun.
 */
glm::vec3 BakedSkySunDirection(SkyType sky_type);

/**
 * @brief The world-space direction toward a light given by elevation and azimuth, see SunLightRequest.
 * @param elevation_degrees Elevation in degrees.
 * @param azimuth_degrees Azimuth in degrees.
 * @return A unit-length direction in the OSI frame.
 */
glm::vec3 SunDirectionFromAngles(float elevation_degrees, float azimuth_degrees);

/**
 * @brief The world-space direction toward the sun.
 *
 * While a sky is shown, its baked sun direction wins. Otherwise the direction follows the elevation and azimuth.
 *
 * @param sun The directional light settings.
 * @param shown_sky The sky rendered in this frame, or no value if none is rendered.
 * @return A unit-length, world-space direction pointing toward the light.
 */
glm::vec3 SunDirection(const SunLightRequest& sun, std::optional<SkyType> shown_sky);

/**
 * @brief The world-space light direction of a headlight that sits at the camera.
 * @param camera_eye The position of the camera.
 * @param camera_center The point the camera looks at.
 * @return A unit-length direction pointing from the scene back toward the camera.
 */
glm::vec3 CameraLightDirection(const glm::vec3& camera_eye, const glm::vec3& camera_center);

/**
 * @brief The radiance of the light.
 * @param sun The directional light settings.
 * @return The per-channel intensity; a fixed neutral value in the ambient mode.
 */
glm::vec3 SunIntensity(const SunLightRequest& sun);

/**
 * @brief Resolves the complete light of one frame.
 * @param settings The light settings of the frame.
 * @param shown_sky The sky rendered in this frame, or no value if none is rendered (not requested or not loaded).
 * @param camera_eye The position of the camera, only used when light_from_camera is set.
 * @param camera_center The point the camera looks at, only used when light_from_camera is set.
 * @return The direction and the intensity to light the frame with.
 */
SunLight ComputeSunLight(const LightSettings& settings, std::optional<SkyType> shown_sky, const glm::vec3& camera_eye, const glm::vec3& camera_center);

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_LIGHTING_SUN_LIGHT_H_
