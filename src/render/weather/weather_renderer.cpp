// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/weather/weather_renderer.h"

#include <cstddef>
#include <utility>
#include <vector>

#include <glm/gtc/type_ptr.hpp>

#include "render/texture_units.h"
#include "scene/scene_style.h"

namespace vecosim::render {

namespace {

constexpr const char* kHazeVertexShader = "atmospheric_haze.vs.glsl";
constexpr const char* kHazeFragmentShader = "atmospheric_haze.fs.glsl";
constexpr const char* kRainVertexShader = "rain_streak.vs.glsl";
constexpr const char* kRainFragmentShader = "rain_streak.fs.glsl";
constexpr const char* kSprayVertexShader = "road_spray.vs.glsl";
constexpr const char* kSprayFragmentShader = "road_spray.fs.glsl";
/// Shader storage binding of the spray particles (bindings 0 and 1 belong to the forward programs' shadows).
constexpr GLuint kSprayParticleBinding = 2;
/// The spray buffer holds two vec4 per particle: position and radius, then opacity and the seed of its shape.
constexpr std::size_t kVec4PerParticle = 2;

/// Minimum on-screen width of a streak in pixels. Raindrops are sub-pixel at any useful distance, so without this the
/// rain would alias into a sparse flicker instead of reading as falling water.
constexpr float kMinStreakPixelWidth = 1.3F;

/// Distance over which streaks fade in in front of the camera, so none ever fills the screen.
constexpr float kNearFadeMeters = 1.5F;

/// Fraction of the box radius at which streaks start fading out, so none pops at the box boundary.
constexpr float kFarFadeStartFraction = 0.75F;

constexpr GLsizei kFullScreenTriangleVertices = 3;
constexpr GLsizei kStreakVertices = 4;

}  // namespace

WeatherRenderer::WeatherRenderer(ShaderProgram haze_program, ShaderProgram rain_program, ShaderProgram spray_program, UniqueVertexArray vertex_array)
    : haze_program_(std::move(haze_program)),
      rain_program_(std::move(rain_program)),
      vertex_array_(std::move(vertex_array)),
      spray_program_(std::move(spray_program)),
      spray_buffer_(CreateBuffer()) {
    const ShaderProgram& spray = spray_program_;
    spray_uniforms_.view_matrix = spray.UniformLocation("view_matrix");
    spray_uniforms_.proj_matrix = spray.UniformLocation("proj_matrix");
    spray_uniforms_.camera_world_position = spray.UniformLocation("camera_world_position");
    spray_uniforms_.spray_display_color = spray.UniformLocation("spray_display_color");
    spray_uniforms_.enable_tone_mapping = spray.UniformLocation("enable_tone_mapping");
    spray_uniforms_.extinction_per_meter = spray.UniformLocation("extinction_per_meter");
    spray_uniforms_.scale_height_meters = spray.UniformLocation("scale_height_meters");
    spray_uniforms_.depth_from_ndc = spray.UniformLocation("depth_from_ndc");
    const ShaderProgram& haze = haze_program_;
    haze_uniforms_.inverse_view_projection = haze.UniformLocation("inverse_view_projection");
    haze_uniforms_.camera_world_position = haze.UniformLocation("camera_world_position");
    haze_uniforms_.haze_display_color = haze.UniformLocation("haze_display_color");
    haze_uniforms_.enable_tone_mapping = haze.UniformLocation("enable_tone_mapping");
    haze_uniforms_.extinction_per_meter = haze.UniformLocation("extinction_per_meter");
    haze_uniforms_.scale_height_meters = haze.UniformLocation("scale_height_meters");
    haze_uniforms_.background_distance_meters = haze.UniformLocation("background_distance_meters");

    const ShaderProgram& rain = rain_program_;
    rain_uniforms_.view_matrix = rain.UniformLocation("view_matrix");
    rain_uniforms_.proj_matrix = rain.UniformLocation("proj_matrix");
    rain_uniforms_.camera_world_position = rain.UniformLocation("camera_world_position");
    rain_uniforms_.box_half_extent = rain.UniformLocation("box_half_extent");
    rain_uniforms_.drift = rain.UniformLocation("drift");
    rain_uniforms_.fall_velocity = rain.UniformLocation("fall_velocity");
    rain_uniforms_.streak_length = rain.UniformLocation("streak_length");
    rain_uniforms_.streak_width = rain.UniformLocation("streak_width");
    rain_uniforms_.min_pixel_width = rain.UniformLocation("min_pixel_width");
    rain_uniforms_.tan_half_fov = rain.UniformLocation("tan_half_fov");
    rain_uniforms_.viewport_height = rain.UniformLocation("viewport_height");
    rain_uniforms_.streak_display_color = rain.UniformLocation("streak_display_color");
    rain_uniforms_.enable_tone_mapping = rain.UniformLocation("enable_tone_mapping");
    rain_uniforms_.streak_alpha = rain.UniformLocation("streak_alpha");
    rain_uniforms_.extinction_per_meter = rain.UniformLocation("extinction_per_meter");
    rain_uniforms_.scale_height_meters = rain.UniformLocation("scale_height_meters");
    rain_uniforms_.near_fade_meters = rain.UniformLocation("near_fade_meters");
    rain_uniforms_.far_fade_start_meters = rain.UniformLocation("far_fade_start_meters");
    rain_uniforms_.far_fade_end_meters = rain.UniformLocation("far_fade_end_meters");
}

std::unique_ptr<WeatherRenderer> WeatherRenderer::Create(std::string* error) {
    auto haze = ShaderProgram::FromEmbeddedFiles(kHazeVertexShader, kHazeFragmentShader, error);
    if (!haze) {
        return nullptr;
    }
    auto rain = ShaderProgram::FromEmbeddedFiles(kRainVertexShader, kRainFragmentShader, error);
    if (!rain) {
        return nullptr;
    }
    auto spray = ShaderProgram::FromEmbeddedFiles(kSprayVertexShader, kSprayFragmentShader, error);
    if (!spray) {
        return nullptr;
    }
    for (const ShaderProgram* program : {&*haze, &*rain, &*spray}) {
        program->UseProgram();
        glUniform1i(program->UniformLocation("scene_depth"), TextureUnit::kWeatherSceneDepth);
    }
    glUseProgram(0);
    // NOLINTNEXTLINE(cppcoreguidelines-owning-memory): private constructor
    return std::unique_ptr<WeatherRenderer>(new WeatherRenderer(std::move(*haze), std::move(*rain), std::move(*spray), CreateVertexArray()));
}

void WeatherRenderer::Draw(const WeatherDrawInput& input) const {
    const bool haze = input.haze.extinction_per_meter > 0.0F;
    const bool rain = RainVisible(*input.parameters);
    const bool spray = input.spray != nullptr && !input.spray->empty();
    if (!haze && !rain && !spray) {
        return;
    }
    // The solid pass leaves the polygon offset disabled; it would push the screen aligned haze triangle and the rain
    // billboards away from the camera.
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDisable(GL_CULL_FACE);  // the billboards are generated from gl_VertexID with arbitrary winding
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);  // premultiplied source
    input.scene_depth->Bind(static_cast<GLuint>(TextureUnit::kWeatherSceneDepth));
    glBindVertexArray(vertex_array_.Get());

    if (haze) {
        DrawHaze(input);
    }
    // The spray lies near the road, in front of the haze of the background and behind most of the falling rain.
    if (spray) {
        DrawSpray(input);
    }
    if (rain) {
        DrawRain(input);
    }

    glBindVertexArray(0);
    glUseProgram(0);
    input.scene_depth->Unbind();
    glActiveTexture(GL_TEXTURE0);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void WeatherRenderer::DrawHaze(const WeatherDrawInput& input) const {
    haze_program_.UseProgram();
    const glm::mat4 inverse_view_projection = glm::inverse(input.projection_matrix * input.view_matrix);
    glUniformMatrix4fv(haze_uniforms_.inverse_view_projection, 1, GL_FALSE, glm::value_ptr(inverse_view_projection));
    glUniform3fv(haze_uniforms_.camera_world_position, 1, glm::value_ptr(input.camera_position));
    glUniform3fv(haze_uniforms_.haze_display_color, 1, glm::value_ptr(input.haze.display_color));
    glUniform1i(haze_uniforms_.enable_tone_mapping, input.haze.tone_mapping ? 1 : 0);
    glUniform1f(haze_uniforms_.extinction_per_meter, input.haze.extinction_per_meter);
    glUniform1f(haze_uniforms_.scale_height_meters, input.haze.scale_height_meters);
    glUniform1f(haze_uniforms_.background_distance_meters, kBackgroundHazeDistanceMeters);
    glDrawArrays(GL_TRIANGLES, 0, kFullScreenTriangleVertices);
}

void WeatherRenderer::DrawRain(const WeatherDrawInput& input) const {
    const weather::WeatherParameters& parameters = *input.parameters;
    rain_program_.UseProgram();
    glUniformMatrix4fv(rain_uniforms_.view_matrix, 1, GL_FALSE, glm::value_ptr(input.view_matrix));
    glUniformMatrix4fv(rain_uniforms_.proj_matrix, 1, GL_FALSE, glm::value_ptr(input.projection_matrix));
    glUniform3fv(rain_uniforms_.camera_world_position, 1, glm::value_ptr(input.camera_position));

    const glm::vec3 drift = weather::WrappedRainDrift(parameters.fall_velocity, parameters.box_half_extent, input.animation_seconds);
    glUniform3fv(rain_uniforms_.box_half_extent, 1, glm::value_ptr(parameters.box_half_extent));
    glUniform3fv(rain_uniforms_.drift, 1, glm::value_ptr(drift));
    glUniform3fv(rain_uniforms_.fall_velocity, 1, glm::value_ptr(parameters.fall_velocity));

    glUniform1f(rain_uniforms_.streak_length, parameters.streak_length_meters);
    glUniform1f(rain_uniforms_.streak_width, parameters.streak_width_meters);
    glUniform1f(rain_uniforms_.min_pixel_width, kMinStreakPixelWidth);
    // Derived from the projection matrix rather than from a field of view setting, so it stays correct for any
    // perspective projection.
    glUniform1f(rain_uniforms_.tan_half_fov, 1.0F / input.projection_matrix[1][1]);
    glUniform1f(rain_uniforms_.viewport_height, static_cast<float>(input.viewport_height));

    glUniform3fv(rain_uniforms_.streak_display_color, 1, glm::value_ptr(scene::SceneStyle::kRainStreak));
    glUniform1i(rain_uniforms_.enable_tone_mapping, input.haze.tone_mapping ? 1 : 0);
    glUniform1f(rain_uniforms_.streak_alpha, parameters.streak_alpha);
    // The streaks are seen through the same atmosphere as the scene.
    glUniform1f(rain_uniforms_.extinction_per_meter, parameters.extinction_per_meter);
    glUniform1f(rain_uniforms_.scale_height_meters, parameters.haze_scale_height_meters);

    const float box_radius = parameters.box_half_extent.x;
    glUniform1f(rain_uniforms_.near_fade_meters, kNearFadeMeters);
    glUniform1f(rain_uniforms_.far_fade_start_meters, box_radius * kFarFadeStartFraction);
    glUniform1f(rain_uniforms_.far_fade_end_meters, box_radius);

    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, kStreakVertices, parameters.particle_count);
}

void WeatherRenderer::DrawSpray(const WeatherDrawInput& input) const {
    const std::vector<weather::SprayParticle>& particles = *input.spray;
    spray_data_.clear();
    spray_data_.reserve(particles.size() * kVec4PerParticle);
    for (const auto& particle : particles) {
        spray_data_.emplace_back(particle.position, particle.radius);
        spray_data_.emplace_back(particle.opacity, particle.seed, 0.0F, 0.0F);
    }
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, spray_buffer_.Get());
    // A new data store every frame, so the driver need not wait for the previous frame's draw.
    glBufferData(GL_SHADER_STORAGE_BUFFER, static_cast<GLsizeiptr>(spray_data_.size() * sizeof(glm::vec4)), spray_data_.data(), GL_STREAM_DRAW);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, kSprayParticleBinding, spray_buffer_.Get());

    spray_program_.UseProgram();
    glUniformMatrix4fv(spray_uniforms_.view_matrix, 1, GL_FALSE, glm::value_ptr(input.view_matrix));
    glUniformMatrix4fv(spray_uniforms_.proj_matrix, 1, GL_FALSE, glm::value_ptr(input.projection_matrix));
    glUniform3fv(spray_uniforms_.camera_world_position, 1, glm::value_ptr(input.camera_position));
    glUniform3fv(spray_uniforms_.spray_display_color, 1, glm::value_ptr(scene::SceneStyle::kRoadSpray));
    glUniform1i(spray_uniforms_.enable_tone_mapping, input.haze.tone_mapping ? 1 : 0);
    glUniform1f(spray_uniforms_.extinction_per_meter, input.haze.extinction_per_meter);
    glUniform1f(spray_uniforms_.scale_height_meters, input.haze.scale_height_meters);
    // The view distance of a depth value follows from the projection: -z_view = P[3][2] / (z_ndc + P[2][2]).
    glUniform2f(spray_uniforms_.depth_from_ndc, input.projection_matrix[2][2], input.projection_matrix[3][2]);
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, kStreakVertices, static_cast<GLsizei>(particles.size()));
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, kSprayParticleBinding, 0);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, 0);
}

}  // namespace vecosim::render
