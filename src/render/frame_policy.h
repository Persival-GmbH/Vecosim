// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_FRAME_POLICY_H_
#define VECOSIM_RENDER_FRAME_POLICY_H_

#include <optional>

#include <glm/glm.hpp>

#include "render/lighting/light_settings.h"

namespace vecosim::render {

/**
 * @brief Sample limits of the OpenGL implementation for multisampled render targets.
 */
struct SampleLimits {
    int max_color_texture_samples = 1;  ///< GL_MAX_COLOR_TEXTURE_SAMPLES.
    int max_depth_texture_samples = 1;  ///< GL_MAX_DEPTH_TEXTURE_SAMPLES.
};

/**
 * @brief A size in pixels.
 */
struct PixelSize {
    int width = 0;   ///< Width in pixels.
    int height = 0;  ///< Height in pixels.

    /// @return True if both sizes are equal.
    bool operator==(const PixelSize& other) const { return width == other.width && height == other.height; }

    /// @return True if the sizes differ.
    bool operator!=(const PixelSize& other) const { return !(*this == other); }
};

/// Render targets are allocated in steps of this many pixels, so that resizing a window does not reallocate per step.
inline constexpr int kRenderTargetGranularity = 256;

/// Render targets with more than this many times the pixels of a fresh allocation for the requested size are shrunk.
inline constexpr int kRenderTargetShrinkFactor = 2;

/**
 * @brief The size to allocate the offscreen render targets with, for a viewport of a requested size.
 *
 * Frames are drawn into the lower left part of the targets (viewport and blits of the requested size), so the targets
 * only have to be at least as large as the viewport. A fresh allocation is the requested size rounded up to
 * kRenderTargetGranularity (but not beyond @p max_size, unless the request itself is larger). The current allocation is
 * kept while the request fits into it and it has at most kRenderTargetShrinkFactor times the pixels of a fresh
 * allocation; dragging a window or splitter edge therefore reallocates only every few hundred pixels, and a much
 * smaller viewport (e.g. after leaving full screen) gives the memory back.
 *
 * @param allocated The size of the current targets, or no value if there are none.
 * @param requested The viewport size, at least 1x1.
 * @param max_size The largest texture edge the GPU supports (GL_MAX_TEXTURE_SIZE).
 * @return The size the targets must have; equal to @p allocated if they can be kept.
 */
PixelSize RenderTargetAllocation(const std::optional<PixelSize>& allocated, const PixelSize& requested, int max_size);

/**
 * @brief The anti-aliasing sample count actually used for a requested one.
 *
 * "Off" (0 or less) is one sample. A request above what the implementation supports for both the color and the depth
 * attachment is lowered to 8 if that is supported, else to the maximum.
 *
 * @param requested Requested samples per pixel.
 * @param limits Limits of the implementation.
 * @return The sample count, at least 1.
 */
int ClampSampleCount(int requested, const SampleLimits& limits);

/**
 * @brief The value the scene color buffer is cleared with.
 *
 * The scene is rendered in linear color and the final screen pass applies the 2.2 gamma, so the background is
 * converted to linear here and appears unchanged on screen. While a sky is shown, the sky covers the background and
 * the buffer is cleared to black.
 *
 * @param show_sky True if a sky is rendered.
 * @param background Display (gamma-encoded) background color.
 * @return The linear clear color.
 */
glm::vec4 SolidPassClearColor(bool show_sky, const glm::vec4& background);

/**
 * @brief Whether the final screen pass tone maps the frame from high dynamic range.
 *
 * Only the image-based lighting of a sky produces radiance that needs tone mapping; the ambient mode and plain
 * directional light are shown untouched, and so are the false colors, which must keep their exact hues.
 *
 * @param show_sky True if a sky is rendered.
 * @param is_ambient True in the ambient lighting mode.
 * @param false_color_enabled True while a false color mode is active.
 * @return True to tone map.
 */
bool ToneMappingEnabled(bool show_sky, bool is_ambient, bool false_color_enabled);

/**
 * @brief Whether the ground truth environmental effects (rain, haze and the sky from the cloud cover) are rendered this
 * frame.
 *
 * The effects are suppressed in the false color modes, which encode information in the color channel that the haze
 * would make unreadable, and when there is no OSI data at all, which is the only source the weather can come from.
 *
 * @param show_environmental_effects True if the user enabled the effects.
 * @param false_color_enabled True while any false color mode is active.
 * @param has_osi_content False when the scene is not built from OSI data, e.g. a standalone asset file.
 * @return True if the haze and the rain may be drawn.
 */
bool WeatherEffectsEnabled(bool show_environmental_effects, bool false_color_enabled, bool has_osi_content);

/**
 * @brief The color distant geometry fades into in the atmospheric haze.
 *
 * @param show_sky True if a sky is rendered.
 * @param background Display (gamma-encoded) background color.
 * @return The overcast grey of the sky (SceneStyle::kSkyHaze), or, without a sky, the linear background color the
 *   scene buffer is cleared with (see SolidPassClearColor()), so that the geometry fades into the background it is
 *   drawn on.
 */
glm::vec3 HazeColor(bool show_sky, const glm::vec4& background);

/**
 * @brief Whether the shadow maps are rendered this frame.
 *
 * @param quality The shadow quality selected by the user.
 * @param light_from_camera True if the light sits at the camera, which casts no visible shadows.
 * @param is_ambient True in the ambient lighting mode, which has no directional light to cast them.
 * @param false_color_enabled True while a false color mode is active, which shows no shading at all.
 * @return True if the shadow pass has to run.
 *
 * @note Deliberately a different condition from ShadowsReceived(); both must stay separate.
 */
bool ShadowPassEnabled(ShadowQuality quality, bool light_from_camera, bool is_ambient, bool false_color_enabled);

/**
 * @brief Whether meshes used by several nodes are drawn with instancing.
 *
 * The false color modes draw every node one by one: the tiles of missing OpenMATERIAL 3D materials are placed
 * with the node transforms, which the instanced program does not pass to the fragment shader.
 *
 * @param false_color_enabled True while a false color mode is active.
 * @return True to draw instanced meshes with instancing.
 */
bool InstancingEnabled(bool false_color_enabled);

/**
 * @brief Whether transparent (BLEND) primitives are drawn in the transparency pass.
 *
 * In the false color modes they are drawn opaque in the solid pass, so that their colors are not blended.
 *
 * @param false_color_enabled True while a false color mode is active.
 * @return True to run the transparency pass; false to draw BLEND primitives in the solid pass.
 */
bool TransparencyPassEnabled(bool false_color_enabled);

/**
 * @brief Whether a frame runs the transparency pass.
 *
 * Translucent boxes (e.g. the detected objects) keep their colors in the false color modes and are always
 * blended there; BLEND primitives of models only while TransparencyPassEnabled().
 *
 * @param false_color_enabled True while a false color mode is active.
 * @param has_blend_primitives True if a visible model has BLEND primitives.
 * @param has_translucent_boxes True if a visible box has a color with alpha below 1.
 * @return True to run the transparency pass.
 */
bool TransparencyPassNeeded(bool false_color_enabled, bool has_blend_primitives, bool has_translucent_boxes);

/**
 * @brief Whether the forward shaders apply shadowing to the surfaces they shade.
 *
 * Weaker than ShadowPassEnabled() by design: the shader itself skips the shadow lookup in the ambient mode.
 *
 * @param quality The shadow quality selected by the user.
 * @param light_from_camera True if the light sits at the camera.
 * @return True if the shaders have to compute shadowing.
 */
bool ShadowsReceived(ShadowQuality quality, bool light_from_camera);

/**
 * @brief Converts a display (sRGB, gamma 2.2) color into the linear color the PBR shading works with.
 * @param color Display color; alpha is kept.
 * @return The linear color.
 */
glm::vec4 DisplayToLinear(const glm::vec4& color);

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_FRAME_POLICY_H_
