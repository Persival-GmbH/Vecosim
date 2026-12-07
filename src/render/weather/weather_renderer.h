// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_WEATHER_WEATHER_RENDERER_H_
#define VECOSIM_RENDER_WEATHER_WEATHER_RENDERER_H_

#include <memory>
#include <string>
#include <vector>

#include <glm/glm.hpp>

#include "render/gl/texture.h"
#include "render/gl/unique_gl_name.h"
#include "render/shader/shader_program.h"
#include "render/weather/atmospheric_haze.h"
#include "weather/road_spray.h"
#include "weather/weather_parameters.h"

namespace vecosim::render {

/// Distance in meters at which the haze pass assumes the background (sky or clear color), independent of the far plane.
inline constexpr float kBackgroundHazeDistanceMeters = 15000.0F;

/**
 * @brief Everything one weather pass is drawn from. Positions and directions are in the OSI world frame.
 */
struct WeatherDrawInput {
    const weather::WeatherParameters* parameters = nullptr;      ///< Weather of the frame; must not be null.
    double animation_seconds = 0.0;                              ///< Simulation time the rain is animated with.
    glm::mat4 view_matrix {1.0F};                                ///< World to camera.
    glm::mat4 projection_matrix {1.0F};                          ///< Camera to clip space.
    glm::vec3 camera_position {0.0F};                            ///< Eye position of the camera.
    int viewport_height = 0;                                     ///< Height of the frame in pixels; keeps distant streaks from becoming sub-pixel thin.
    AtmosphericHaze haze;                                        ///< Haze of the frame, see HazeOf().
    const Texture* scene_depth = nullptr;                        ///< Multisampled depth of the opaque scene; must not be null.
    const std::vector<weather::SprayParticle>* spray = nullptr;  ///< Road spray from far to near, or nullptr for none.
};

/**
 * @brief Draws the atmospheric effects described by the OSI environmental conditions.
 *
 * Three passes: a full screen atmospheric haze that makes distant geometry and the background recede into the fog, the
 * road spray behind the vehicles as soft, camera-facing puffs, and a procedurally generated field of rain streaks that
 * follows the camera. Both use the same extinction model, so the
 * rain fades into the distance at exactly the same rate as the scene behind it. No per-particle data is kept on the
 * CPU and no buffer is uploaded per frame: every streak is derived in the vertex shader from its instance id, which
 * allows the weather to change from frame to frame at no cost.
 *
 * Requires a current OpenGL 4.5 Core context for every call, including destruction.
 */
class WeatherRenderer {
   public:
    /**
     * @brief Compiles the shaders and creates the attribute-less vertex array the passes draw with.
     * @param error Receives the compiler or linker message on failure; may be nullptr.
     * @return The renderer, or nullptr on failure.
     */
    static std::unique_ptr<WeatherRenderer> Create(std::string* error);

    /**
     * @brief Draws the haze, then the rain, into the bound framebuffer.
     *
     * Expects the single-sampled resolve framebuffer of the opaque scene to be bound, with color attachment 0 as the
     * only draw buffer and the viewport covering the frame. Both passes blend with premultiplied alpha, write no depth
     * and run without the fixed-function depth test: the haze covers every pixel including the background, and the
     * rain is depth tested in its shader against the multisampled scene depth, since the resolve framebuffer's own
     * depth attachment is not a copy of it. Polygon offset and face culling are disabled.
     *
     * OpenGL state afterwards: blending and the depth test disabled, the depth mask enabled, polygon offset and face
     * culling disabled, texture unit 0 active with no multisampled texture bound, no program or vertex array bound.
     *
     * @param input The frame.
     */
    void Draw(const WeatherDrawInput& input) const;

   private:
    /// Uniform locations of the haze program, looked up once in Create().
    struct HazeUniforms {
        GLint inverse_view_projection = -1;
        GLint camera_world_position = -1;
        GLint haze_display_color = -1;
        GLint enable_tone_mapping = -1;
        GLint extinction_per_meter = -1;
        GLint scale_height_meters = -1;
        GLint background_distance_meters = -1;
    };

    /// Uniform locations of the rain program, looked up once in Create().
    struct RainUniforms {
        GLint view_matrix = -1;
        GLint proj_matrix = -1;
        GLint camera_world_position = -1;
        GLint box_half_extent = -1;
        GLint drift = -1;
        GLint fall_velocity = -1;
        GLint streak_length = -1;
        GLint streak_width = -1;
        GLint min_pixel_width = -1;
        GLint tan_half_fov = -1;
        GLint viewport_height = -1;
        GLint streak_display_color = -1;
        GLint enable_tone_mapping = -1;
        GLint streak_alpha = -1;
        GLint extinction_per_meter = -1;
        GLint scale_height_meters = -1;
        GLint near_fade_meters = -1;
        GLint far_fade_start_meters = -1;
        GLint far_fade_end_meters = -1;
    };

    /// Uniform locations of the spray program, looked up once in Create().
    struct SprayUniforms {
        GLint view_matrix = -1;
        GLint proj_matrix = -1;
        GLint camera_world_position = -1;
        GLint spray_display_color = -1;
        GLint enable_tone_mapping = -1;
        GLint extinction_per_meter = -1;
        GLint scale_height_meters = -1;
        GLint depth_from_ndc = -1;
    };

    WeatherRenderer(ShaderProgram haze_program, ShaderProgram rain_program, ShaderProgram spray_program, UniqueVertexArray vertex_array);

    void DrawHaze(const WeatherDrawInput& input) const;
    void DrawRain(const WeatherDrawInput& input) const;
    void DrawSpray(const WeatherDrawInput& input) const;

    ShaderProgram haze_program_;                 ///< Full screen haze pass.
    ShaderProgram rain_program_;                 ///< Rain streaks.
    UniqueVertexArray vertex_array_;             ///< Attribute-less vertex array; all vertex data is generated in the shaders.
    HazeUniforms haze_uniforms_;                 ///< Uniform locations of haze_program_.
    RainUniforms rain_uniforms_;                 ///< Uniform locations of rain_program_.
    ShaderProgram spray_program_;                ///< Road spray.
    SprayUniforms spray_uniforms_;               ///< Uniform locations of spray_program_.
    UniqueBuffer spray_buffer_;                  ///< Shader storage of the spray particles, refilled every frame with spray.
    mutable std::vector<glm::vec4> spray_data_;  ///< Staging copy of the particles, kept to reuse its memory.
};

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_WEATHER_WEATHER_RENDERER_H_
