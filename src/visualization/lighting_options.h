// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_VISUALIZATION_LIGHTING_OPTIONS_H_
#define VECOSIM_VISUALIZATION_LIGHTING_OPTIONS_H_

#include <cstdint>

namespace vecosim::visualization {

/// Light source of the 3D scene, chosen in the lighting section of the left viewport menu.
enum class LightingMode : std::uint8_t {
    kSky,                 ///< Image-based lighting from the sky, shown as background; the sun follows the sky.
    kLightFromViewPoint,  ///< Light from the camera; no sky, no shadows.
    kDirectionalLight     ///< Directional (sun) light set by elevation and azimuth; no sky.
};

/// How the objects of the scene are colored, in the order of the "Rendering:" choice.
enum class SceneColoring : std::uint8_t {
    kDefault,                ///< Physically based shading with the chosen light.
    kAmbient,                ///< Neutral, even light without shadows or tone mapping.
    kPrimitiveId,            ///< A color per triangle.
    kGeometryId,             ///< A color per mesh.
    kMaterialId,             ///< A color per material of the 3D model.
    kOpenMaterialExistence,  ///< Green where an OpenMATERIAL 3D material is assigned; tiles where it is missing or corrupted.
    kOpenMaterialId          ///< A color per OpenMATERIAL 3D material; tiles where it is missing or corrupted.
};

/**
 * @brief Lighting options of the left viewport menu: light source, sun position and scene coloring.
 *
 * OpenGL-free counterpart of the render library's light settings, so the Qt layer can use it. Light color, intensity,
 * sky and shadow quality are application settings, see RenderOptions.
 */
struct LightingOptions {
    LightingMode mode = LightingMode::kSky;                  ///< Light source.
    float sun_elevation_degrees = 45.0F;                     ///< Elevation of the directional light, 0 to 180 degrees.
    float sun_azimuth_degrees = 0.0F;                        ///< Azimuth of the directional light, 0 to 180 degrees (0 = left, 90 = forward).
    SceneColoring scene_coloring = SceneColoring::kDefault;  ///< Coloring of the objects.

    /// Equality, e.g. to skip redundant updates.
    bool operator==(const LightingOptions& other) const {
        return mode == other.mode && sun_elevation_degrees == other.sun_elevation_degrees && sun_azimuth_degrees == other.sun_azimuth_degrees &&
               scene_coloring == other.scene_coloring;
    }
};

}  // namespace vecosim::visualization

#endif  // VECOSIM_VISUALIZATION_LIGHTING_OPTIONS_H_
