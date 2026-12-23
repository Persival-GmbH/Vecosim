// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/scene_renderer.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>
#include <utility>
#include <vector>

#include <glm/gtc/type_ptr.hpp>

#include "render/culling/frustum.h"
#include "render/culling/object_cull.h"
#include "render/environment_map/sky_environment.h"
#include "render/environment_map/sky_paths.h"
#include "render/forward_pass_resources.h"
#include "render/gl/gl_errors.h"
#include "render/model/gpu_box.h"
#include "render/model/joint_packing.h"
#include "render/overlay/overlay_renderer.h"
#include "render/point_cloud/point_cloud_renderer.h"
#include "render/render_targets.h"
#include "render/shader/shader_program.h"
#include "render/shadows/cascaded_shadow_map.h"
#include "render/shadows/shadow_budget.h"
#include "render/shadows/shadow_maps.h"
#include "render/texture_units.h"
#include "render/weather/atmospheric_haze.h"
#include "render/weather/road_wetness_map.h"
#include "render/weather/weather_renderer.h"

namespace vecosim::render {

namespace {

constexpr const char* kForwardVertexShader = "forward.vs.glsl";
constexpr const char* kSolidPassFragmentShader = "solid_pass.fs.glsl";
constexpr const char* kTransparentFragmentShader = "transparent.fs.glsl";
constexpr const char* kShadowFragmentShader = "shadows.fs.glsl";
constexpr const char* kSkyVertexShader = "cube_map.vs.glsl";
constexpr const char* kSkyFragmentShader = "cube_map.fs.glsl";
constexpr const char* kBrdfVertexShader = "brdf.vs.glsl";
constexpr const char* kBrdfFragmentShader = "brdf.fs.glsl";
constexpr const char* kCompositeVertexShader = "composite.vs.glsl";
constexpr const char* kCompositeFragmentShader = "composite.fs.glsl";
constexpr const char* kScreenVertexShader = "screen.vs.glsl";
constexpr const char* kScreenFragmentShader = "screen.fs.glsl";
constexpr GLint kNoSelectedMaterial = -1;

const ShaderProgram::Defines kInstancingDefines {{"USE_INSTANCING", "1"}};

/// Bounds of the unit box drawn for objects without a model.
constexpr Aabb kUnitBoxBounds {glm::vec3(-0.5F), glm::vec3(0.5F)};

void SetError(std::string* error, const std::string& message) {
    if (error != nullptr) {
        *error = message;
    }
}

void ClearTarget(const GLuint target_framebuffer, const int width, const int height, const glm::vec4& background) {
    glBindFramebuffer(GL_FRAMEBUFFER, target_framebuffer);
    glViewport(0, 0, width, height);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);
    glClearColor(background.r, background.g, background.b, background.a);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
}

}  // namespace

/// The shader programs of the renderer.
struct RenderPrograms {
    ShaderProgram forward;
    ShaderProgram forward_instanced;
    ShaderProgram transparent;
    ShaderProgram transparent_instanced;
    ShaderProgram shadow;
    ShaderProgram shadow_instanced;
    ShaderProgram sky;
    ShaderProgram brdf;
    ShaderProgram composite;
    ShaderProgram screen;
};

namespace {

/// Compiles and links all programs of the renderer; returns no value (and sets the error) if one fails.
std::optional<RenderPrograms> BuildPrograms(std::string* error) {
    auto forward = ShaderProgram::FromEmbeddedFiles(kForwardVertexShader, kSolidPassFragmentShader, error);
    if (!forward) {
        return std::nullopt;
    }
    auto forward_instanced = ShaderProgram::FromEmbeddedFiles(kForwardVertexShader, kSolidPassFragmentShader, error, kInstancingDefines);
    if (!forward_instanced) {
        return std::nullopt;
    }
    auto transparent = ShaderProgram::FromEmbeddedFiles(kForwardVertexShader, kTransparentFragmentShader, error);
    if (!transparent) {
        return std::nullopt;
    }
    auto transparent_instanced = ShaderProgram::FromEmbeddedFiles(kForwardVertexShader, kTransparentFragmentShader, error, kInstancingDefines);
    if (!transparent_instanced) {
        return std::nullopt;
    }
    auto shadow = ShaderProgram::FromEmbeddedFiles(kForwardVertexShader, kShadowFragmentShader, error);
    if (!shadow) {
        return std::nullopt;
    }
    auto shadow_instanced = ShaderProgram::FromEmbeddedFiles(kForwardVertexShader, kShadowFragmentShader, error, kInstancingDefines);
    if (!shadow_instanced) {
        return std::nullopt;
    }
    auto sky = ShaderProgram::FromEmbeddedFiles(kSkyVertexShader, kSkyFragmentShader, error);
    if (!sky) {
        return std::nullopt;
    }
    auto brdf = ShaderProgram::FromEmbeddedFiles(kBrdfVertexShader, kBrdfFragmentShader, error);
    if (!brdf) {
        return std::nullopt;
    }
    auto composite = ShaderProgram::FromEmbeddedFiles(kCompositeVertexShader, kCompositeFragmentShader, error);
    if (!composite) {
        return std::nullopt;
    }
    auto screen = ShaderProgram::FromEmbeddedFiles(kScreenVertexShader, kScreenFragmentShader, error);
    if (!screen) {
        return std::nullopt;
    }
    return RenderPrograms {std::move(*forward),     std::move(*forward_instanced),
                           std::move(*transparent), std::move(*transparent_instanced),
                           std::move(*shadow),      std::move(*shadow_instanced),
                           std::move(*sky),         std::move(*brdf),
                           std::move(*composite),   std::move(*screen)};
}

}  // namespace

/// All programs and fixed resources of the renderer, created by Initialize().
struct SceneRenderer::Resources {
    RenderPrograms programs;
    ForwardPassResources pass_resources;
    GpuBox box;
    SkyBox sky_box;
    std::unique_ptr<RenderTargets> targets;
    std::map<SkyType, std::unique_ptr<SkyEnvironment>> skies;  ///< The cached skies of the SkyLoadState.
    UniqueTexture brdf_lut;
    std::unique_ptr<ShadowMaps> shadow_maps;
    std::unique_ptr<OverlayRenderer> overlays;
    std::unique_ptr<WeatherRenderer> weather;
    std::unique_ptr<PointCloudRenderer> point_clouds;
    std::unique_ptr<RoadWetnessMap> road_wetness;

    Resources(RenderPrograms render_programs, std::unique_ptr<OverlayRenderer> overlay_renderer, std::unique_ptr<WeatherRenderer> weather_renderer,
              std::unique_ptr<PointCloudRenderer> point_cloud_renderer, std::unique_ptr<RoadWetnessMap> road_wetness_map)
        : programs(std::move(render_programs)),
          overlays(std::move(overlay_renderer)),
          weather(std::move(weather_renderer)),
          point_clouds(std::move(point_cloud_renderer)),
          road_wetness(std::move(road_wetness_map)) {}
};

/// Values the forward programs (solid and transparent) share in one frame.
struct SceneRenderer::FrameShading {
    glm::mat4 view_matrix {1.0F};
    glm::mat4 projection_matrix {1.0F};
    glm::vec3 camera_position {0.0F};
    SunLight light;
    glm::vec3 shadow_light_direction {0.0F, 0.0F, 1.0F};
    PixelSize frame_size;                 ///< Size of the frame inside the (possibly larger) render targets.
    const SkyEnvironment* sky = nullptr;  ///< The shown sky, or nullptr.
    bool image_based_lighting = false;
    bool shadows = false;
    int cascade_count = 0;
    float scene_scale = 100.0F;
    bool is_ambient = false;
    bool tone_mapping = false;                          ///< The final screen pass tone maps the frame.
    FalseColorMode false_color = FalseColorMode::kOff;  ///< False color mode of the forward programs.
    AtmosphericHaze haze;                               ///< Haze of the environmental effects; clear air if none is shown.
    bool road_wetness = false;                          ///< The road wetness map of this frame is drawn and bound.
    std::array<glm::vec4, 2> road_wetness_levels {};    ///< Placement of the levels of the wetness map (RoadWetnessMapLevel::ShaderParameters()).
};

/// The animation state of an item in one frame.
struct SceneRenderer::ItemPose {
    std::vector<glm::mat4> animated_node_matrices;  ///< See GpuModel::PoseAnimatedNodes().
    DrawPose draw;                                  ///< Refers to animated_node_matrices.
};

/// An item that passed the culling test, with its frustum in model (or unit box) coordinates.
struct SceneRenderer::VisibleItem {
    const DrawItem* item = nullptr;
    std::optional<Frustum> frustum;  ///< No value if culling is off.
    const DrawPose* pose = nullptr;  ///< Animation state of the item, or nullptr.
};

SceneRenderer::SceneRenderer() = default;

SceneRenderer::~SceneRenderer() = default;

bool SceneRenderer::Initialize(std::string* error) {
    Release();
    // glad leaves its function pointers null until gladLoadGLLoader() succeeded for a current context.
    if (glGetString == nullptr || glGetIntegerv == nullptr) {
        SetError(error, "OpenGL functions are not loaded; call gladLoadGLLoader() with the context current first");
        return false;
    }
    if (GLAD_GL_VERSION_4_5 == 0) {
        const auto* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));  // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast): GL string
        SetError(error, std::string("an OpenGL 4.5 Core context is required, the current context provides ") + (version != nullptr ? version : "an unknown version"));
        return false;
    }
    auto programs = BuildPrograms(error);
    if (!programs) {
        return false;
    }

    glGetIntegerv(GL_MAX_COLOR_TEXTURE_SAMPLES, &limits_.max_color_texture_samples);
    glGetIntegerv(GL_MAX_DEPTH_TEXTURE_SAMPLES, &limits_.max_depth_texture_samples);
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_texture_size_);
    memory_query_ = SelectGpuMemoryQuery(ContextExtensions());

    auto overlays = OverlayRenderer::Create(error);
    if (overlays == nullptr) {
        return false;
    }
    auto weather = WeatherRenderer::Create(error);
    if (weather == nullptr) {
        return false;
    }
    auto point_clouds = PointCloudRenderer::Create(error);
    if (point_clouds == nullptr) {
        return false;
    }
    auto road_wetness = RoadWetnessMap::Create(error);
    if (road_wetness == nullptr) {
        return false;
    }

    TakeGlErrors();  // only report errors of the resource creation below
    resources_ = std::make_unique<Resources>(std::move(*programs), std::move(overlays), std::move(weather), std::move(point_clouds), std::move(road_wetness));
    if (const auto gl_errors = TakeGlErrors(); !gl_errors.empty()) {
        SetError(error, "creating the fixed render resources failed with OpenGL error " + GlErrorNames(gl_errors));
        resources_.reset();
        return false;
    }

    // Sampler units are program state, so they are assigned once.
    for (const ShaderProgram* program : {&resources_->programs.forward, &resources_->programs.forward_instanced, &resources_->programs.transparent,
                                         &resources_->programs.transparent_instanced, &resources_->programs.shadow, &resources_->programs.shadow_instanced}) {
        program->UseProgram();
        ForwardPassResources::AssignSamplerUnits(program->Uniforms());
    }
    resources_->programs.screen.UseProgram();
    glUniform1i(resources_->programs.screen.UniformLocation("screen"), TextureUnit::kScreenColor);
    glUniform1i(resources_->programs.screen.UniformLocation("material_id_texture"), TextureUnit::kScreenMaterialId);
    glUseProgram(0);
    // Lower mip levels of the pre-filtered sky map are small; without seamless filtering their face edges show.
    glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
    // A new context may support what failed on the previous one.
    failed_targets_.reset();
    requested_targets_.reset();
    failed_shadow_quality_.reset();
    budget_warned_qualities_.clear();
    return true;
}

bool SceneRenderer::IsInitialized() const { return resources_ != nullptr; }

void SceneRenderer::Release() {
    resources_.reset();
    texture_loader_.Reset();
    // A running read holds no OpenGL resources, but its result could no longer be uploaded; it is stopped and joined.
    sky_reader_.Cancel();
    sky_state_.CancelLoad();
    sky_state_.ForgetLoaded();
    sky_load_pending_ = false;
    shown_sky_.reset();
    shadow_maps_quality_.reset();
    failed_shadow_quality_.reset();
}

void SceneRenderer::SetSettings(const RenderSettings& settings) {
    settings_ = settings;
    texture_loader_.SetUploadBudget(settings.texture_upload_budget);
}

int SceneRenderer::SampleCount() const { return resources_ != nullptr && resources_->targets != nullptr ? resources_->targets->Samples() : 0; }

void SceneRenderer::QueueTextureUpload(const GpuModel& model) { texture_loader_.Add(model.Textures()); }

bool SceneRenderer::TextureUploadsPending() const { return !texture_loader_.CheckLoadingEnd(); }

void SceneRenderer::ForgetTextureUploads() { texture_loader_.Reset(); }

void SceneRenderer::SetSkyDirectory(const std::filesystem::path& directory) {
    sky_state_.SetDirectory(directory);
    sky_directory_changed_ = true;
}

std::vector<std::string> SceneRenderer::TakeWarnings() { return std::exchange(warnings_, {}); }

bool SceneRenderer::EnsureRenderTargets(const int width, const int height, std::string* error) {
    const TargetConfiguration wanted {width, height, ClampSampleCount(settings_.requested_samples, limits_)};
    auto& targets = resources_->targets;
    const bool same_samples = targets != nullptr && requested_targets_ && requested_targets_->samples == wanted.samples;
    const std::optional<PixelSize> allocated = same_samples ? std::optional<PixelSize>(PixelSize {targets->Width(), targets->Height()}) : std::nullopt;
    const PixelSize allocation = RenderTargetAllocation(allocated, PixelSize {width, height}, max_texture_size_);
    if (allocated && allocation == *allocated) {
        requested_targets_ = wanted;
        return true;
    }
    if (failed_targets_ && *failed_targets_ == wanted) {
        SetError(error, last_target_error_);  // not retried until the size or the sample count changes
        return false;
    }
    targets.reset();
    // Not every format supports the advertised maximum (e.g. floating-point formats), so fewer samples are tried.
    std::string allocation_error;
    for (int samples = wanted.samples; samples >= 1 && targets == nullptr; samples /= 2) {
        targets = RenderTargets::Create(allocation.width, allocation.height, samples, samples == 1 ? &allocation_error : nullptr);
    }
    if (targets == nullptr && (allocation.width != width || allocation.height != height)) {
        // The allocation is rounded up for cheap resizing; without the spare pixels it may still fit.
        targets = RenderTargets::Create(width, height, 1, &allocation_error);
    }
    requested_targets_ = wanted;
    if (targets == nullptr) {
        failed_targets_ = wanted;
        last_target_error_ = allocation_error;
        SetError(error, allocation_error);
        return false;
    }
    failed_targets_.reset();
    return true;
}

void SceneRenderer::ReportSkyFailure(const SkyType sky, const std::string& reason) {
    warnings_.push_back("The sky \"" + SkyDirectoryName(sky) + "\" cannot be shown, the scene is rendered without sky lighting: " + reason +
                        ". Check that the sky assets are installed (and fetched with Git LFS in a source checkout).");
    sky_state_.MarkFailed(sky);
}

void SceneRenderer::StartSkyLoad(const SkyType sky) {
    if (sky_state_.Directory().empty()) {
        warnings_.emplace_back("The sky cannot be shown because no sky directory is set; the scene is rendered without sky lighting.");
        sky_state_.MarkFailed(sky);
        return;
    }
    std::string error;
    if (resources_->brdf_lut.Get() == 0) {
        resources_->brdf_lut = GenerateBrdfLut(resources_->programs.brdf, [this] { resources_->pass_resources.DrawScreenQuad(); }, &error);
        if (resources_->brdf_lut.Get() == 0) {
            warnings_.push_back("The sky lighting is disabled: generating the BRDF lookup table failed: " + error);
            sky_state_.MarkFailed(sky);
            return;
        }
    }
    if (!sky_reader_.Start(sky, SkyDirectory(sky_state_.Directory(), sky), &error)) {
        ReportSkyFailure(sky, error);
        return;
    }
    sky_state_.BeginLoad(sky);
}

void SceneRenderer::CollectSkyImages(const SkyType selected_sky) {
    std::optional<SkyImageReader::Result> result = sky_reader_.TakeResult();
    if (!result) {
        return;
    }
    // A result of a previous sky directory, or of a canceled read, is dropped.
    if (!sky_state_.FinishLoad() || result->canceled) {
        return;
    }
    if (!result->images) {
        ReportSkyFailure(result->sky, result->error);
        return;
    }
    if (result->sky != selected_sky) {
        // Another sky was selected meanwhile: its read starts now instead of spending a GL upload (and a cache slot)
        // on a sky that is no longer wanted; this one is read again if it is selected again.
        return;
    }
    std::string error;
    auto sky = SkyEnvironment::Upload(*result->images, SkyDirectory(sky_state_.Directory(), result->sky), &error);
    if (sky == nullptr) {
        ReportSkyFailure(result->sky, error);
        return;
    }
    if (const std::optional<SkyType> evicted = sky_state_.MarkLoaded(result->sky)) {
        resources_->skies.erase(*evicted);
    }
    resources_->skies[result->sky] = std::move(sky);
}

std::optional<SkyType> SceneRenderer::PrepareSky(const LightSettings& light) {
    if (sky_directory_changed_) {
        resources_->skies.clear();  // the SkyLoadState forgot them in SetSkyDirectory()
        sky_directory_changed_ = false;
    }
    CollectSkyImages(light.sky);
    if (!light.image_based_lighting) {
        return std::nullopt;
    }
    if (sky_state_.NeedsLoad(light.sky) && !sky_state_.IsLoading()) {
        StartSkyLoad(light.sky);
    }
    sky_load_pending_ = sky_state_.IsAwaited(light.sky);
    const std::optional<SkyType> shown = sky_state_.SkyToShow(light.sky, shown_sky_);
    if (!shown || resources_->skies.count(*shown) == 0) {
        return std::nullopt;
    }
    sky_state_.MarkShown(*shown);
    return shown;
}

void SceneRenderer::ReleaseShadowMaps(const ShadowQuality quality) {
    resources_->shadow_maps.reset();
    shadow_maps_quality_.reset();
    if (quality == ShadowQuality::kOff) {
        failed_shadow_quality_.reset();  // switching shadows off and on again retries a failed quality
    }
}

bool SceneRenderer::PrepareShadowMaps(const ShadowQuality quality) {
    auto& maps = resources_->shadow_maps;
    if (quality == ShadowQuality::kOff) {
        ReleaseShadowMaps(quality);
        return false;
    }
    if (maps != nullptr && shadow_maps_quality_ == quality) {
        return true;
    }
    if (failed_shadow_quality_ == quality) {
        return false;
    }
    ReleaseShadowMaps(quality);  // free the previous quality's memory before allocating the next
    const bool budgeted = quality == ShadowQuality::kHigh || quality == ShadowQuality::kUltra;
    const std::optional<std::int64_t> available = budgeted ? QueryAvailableGpuMemory(memory_query_) : std::nullopt;
    const ShadowQuality allocated = ShadowQualityWithinBudget(quality, available);
    if (allocated != quality && budget_warned_qualities_.insert(quality).second) {
        constexpr std::int64_t kMebibyte = std::int64_t {1024} * 1024;
        warnings_.push_back("The shadow quality " + ShadowQualityName(quality) + " needs about " + std::to_string(ShadowMapBytes(quality) / kMebibyte) +
                            " MB of GPU memory, more than half of the " + std::to_string(available.value_or(0) / kMebibyte) + " MB available; " + ShadowQualityName(allocated) +
                            " is used instead. Close other GPU applications or choose a lower shadow quality.");
    }
    std::string error;
    maps = ShadowMaps::Create(CascadeSettingsFor(allocated), &error);
    if (maps == nullptr) {
        failed_shadow_quality_ = quality;
        warnings_.push_back("Shadows are disabled: " + error);
        return false;
    }
    shadow_maps_quality_ = quality;
    failed_shadow_quality_.reset();
    return true;
}

bool SceneRenderer::PrepareTransparencyTargets() {
    RenderTargets& targets = *resources_->targets;
    if (targets.TransparencyFailed()) {
        return false;
    }
    std::string error;
    if (!targets.EnsureTransparencyTargets(&error)) {
        warnings_.push_back("Transparent parts of models are not shown: " + error);
        return false;
    }
    return true;
}

std::vector<SceneRenderer::ItemPose> SceneRenderer::PreparePoses(const std::vector<DrawItem>& items) {
    std::vector<ItemPose> poses(items.size());
    std::vector<JointRequest> requests(items.size());
    for (std::size_t i = 0; i < items.size(); ++i) {
        const DrawItem& item = items[i];
        if (item.model == nullptr || item.pose == nullptr) {
            continue;
        }
        if (item.model->HasAnimatedNodes() && !item.pose->node_overrides.empty()) {
            poses[i].animated_node_matrices = item.model->PoseAnimatedNodes(*item.pose);
        }
        requests[i] = JointRequest {&item.pose->joint_matrices, item.model->JointCount()};
    }
    const PackedJointMatrices packed = PackJointMatrices(requests);
    resources_->pass_resources.SetJointMatrices(packed.matrices);
    // The pointers are set once the vector is complete, so that they stay valid.
    for (std::size_t i = 0; i < poses.size(); ++i) {
        poses[i].draw.joint_offset = packed.offsets[i];
        if (!poses[i].animated_node_matrices.empty()) {
            poses[i].draw.animated_node_matrices = &poses[i].animated_node_matrices;
        }
    }
    return poses;
}

std::vector<SceneRenderer::VisibleItem> SceneRenderer::CollectVisibleItems(const std::vector<DrawItem>& items, const glm::mat4& clip_from_world, const bool shadow_casters,
                                                                           const std::vector<ItemPose>* poses) const {
    std::vector<VisibleItem> visible;
    visible.reserve(items.size());
    for (std::size_t i = 0; i < items.size(); ++i) {
        const DrawItem& item = items[i];
        const DrawPose* pose = poses != nullptr && i < poses->size() ? &(*poses)[i].draw : nullptr;
        if (!settings_.frustum_culling) {
            visible.push_back({&item, std::nullopt, pose});
            continue;
        }
        const glm::mat4 clip_from_model = clip_from_world * item.model_matrix;
        Frustum frustum = shadow_casters ? Frustum::ForShadowCasters(clip_from_model) : Frustum(clip_from_model);
        const std::optional<Aabb> bounds = item.model != nullptr ? item.model->Bounds() : std::optional<Aabb>(kUnitBoxBounds);
        if (IsCulled(frustum, bounds, true)) {
            continue;
        }
        visible.push_back({&item, frustum, pose});
    }
    return visible;
}

void SceneRenderer::DrawItems(const std::vector<VisibleItem>& items, const AlphaPass pass, const bool instanced, const ProgramUniforms& uniforms,
                              const FalseColorMode false_color) const {
    const FallbackTextures fallbacks = resources_->pass_resources.MaterialFallbacks();
    for (const auto& visible : items) {
        const DrawItem& item = *visible.item;
        const Frustum* frustum = visible.frustum ? &*visible.frustum : nullptr;
        if (item.model == nullptr) {
            if (!instanced && pass == BoxAlphaPass(item.color)) {
                glUniform1i(uniforms.road_surface, 0);
                resources_->box.Draw(uniforms, item.model_matrix, item.color, fallbacks, false_color, item.unlit);
            }
        } else if (instanced) {
            if (item.model->HasInstancedMeshes()) {
                glUniform1i(uniforms.road_surface, item.road_surface ? 1 : 0);
                item.model->DrawInstanced(uniforms, item.model_matrix, fallbacks, pass, frustum);
            }
        } else {
            glUniform1i(uniforms.road_surface, item.road_surface ? 1 : 0);
            item.model->Draw(uniforms, item.model_matrix, fallbacks, pass, frustum, visible.pose, false_color);
        }
    }
}

RenderResult SceneRenderer::Render(const FrameInput& input, const GLuint target_framebuffer, std::string* error) {
    if (resources_ == nullptr) {
        SetError(error, "the scene renderer is not initialized");
        return RenderResult::kFailed;
    }
    if (target_framebuffer == 0) {
        SetError(error, "the scene renderer needs a target framebuffer object; framebuffer 0 is never drawn to");
        return RenderResult::kFailed;
    }
    sky_load_pending_ = false;  // set again by PrepareSky() for a drawn frame
    if (input.viewport_width < 1 || input.viewport_height < 1) {
        return RenderResult::kSkipped;  // nothing visible, e.g. a minimized window
    }
    texture_loader_.Next();

    if (!EnsureRenderTargets(input.viewport_width, input.viewport_height, error)) {
        ClearTarget(target_framebuffer, input.viewport_width, input.viewport_height, input.background);
        return RenderResult::kFailed;
    }
    shown_sky_ = PrepareSky(input.light);
    const std::vector<ItemPose> poses = PreparePoses(input.items);
    const bool is_ambient = input.light.sun.is_ambient;
    const bool false_color = input.false_color != FalseColorMode::kOff;
    const glm::vec3 sun_direction = SunDirection(input.light.sun, shown_sky_);
    bool shadow_pass = false;
    if (ShadowPassEnabled(input.light.shadows, input.light.light_from_camera, is_ambient, false_color)) {
        shadow_pass = PrepareShadowMaps(input.light.shadows);
    } else {
        ReleaseShadowMaps(input.light.shadows);  // the shadow maps can take gigabytes; they are not held while unused
    }
    if (shadow_pass) {
        ShadowPass(input, sun_direction, poses);
    }

    FrameShading shading;
    shading.view_matrix = input.view_matrix;
    shading.projection_matrix = input.projection_matrix;
    shading.camera_position = input.camera_position;
    shading.light = ComputeSunLight(input.light, shown_sky_, input.camera_position, input.camera_target);
    shading.shadow_light_direction = sun_direction;
    shading.frame_size = PixelSize {input.viewport_width, input.viewport_height};
    shading.sky = shown_sky_ ? resources_->skies.at(*shown_sky_).get() : nullptr;
    shading.image_based_lighting = shading.sky != nullptr;
    shading.shadows = shadow_pass && ShadowsReceived(input.light.shadows, input.light.light_from_camera);
    shading.cascade_count = shadow_pass ? resources_->shadow_maps->Settings().cascade_count : 0;
    shading.scene_scale = input.scene_scale;
    shading.is_ambient = is_ambient;
    shading.tone_mapping = ToneMappingEnabled(shown_sky_.has_value(), is_ambient, false_color);
    shading.false_color = input.false_color;
    shading.haze = HazeOf(input.weather, HazeColor(shown_sky_.has_value(), input.background), shading.tone_mapping);
    // The wet lanes are drawn into the wetness map around the camera before the solid pass samples it.
    shading.road_wetness = !false_color && input.road_wetness != nullptr && !input.road_wetness->empty();
    if (shading.road_wetness) {
        resources_->road_wetness->Update(input.road_wetness, glm::vec2(input.camera_position));
        for (std::size_t level = 0; level < shading.road_wetness_levels.size(); ++level) {
            shading.road_wetness_levels.at(level) = resources_->road_wetness->Levels().at(level).ShaderParameters();
        }
    }

    const std::vector<VisibleItem> visible = CollectVisibleItems(input.items, input.projection_matrix * input.view_matrix, false, &poses);
    SolidPass(input, shading, visible);
    resources_->targets->Resolve(input.viewport_width, input.viewport_height);
    WeatherPass(input, shading);
    const bool has_blend_primitives =
        std::any_of(visible.begin(), visible.end(), [](const VisibleItem& item) { return item.item->model != nullptr && item.item->model->HasBlendPrimitives(); });
    const bool has_translucent_boxes =
        std::any_of(visible.begin(), visible.end(), [](const VisibleItem& item) { return item.item->model == nullptr && BoxAlphaPass(item.item->color) == AlphaPass::kBlend; });
    if (TransparencyPassNeeded(false_color, has_blend_primitives, has_translucent_boxes) && PrepareTransparencyTargets()) {
        TransparentPass(shading, visible, TransparencyPassEnabled(false_color));
        CompositePass(shading.frame_size);
    }
    const bool has_point_clouds = !input.point_clouds.empty();
    if (has_point_clouds && !input.point_clouds_on_top) {
        PointCloudPass(input, shading, true);
    }
    if (!input.top_items.empty()) {
        TopItemsPass(input, shading);
    }
    if (has_point_clouds && input.point_clouds_on_top) {
        PointCloudPass(input, shading, false);
    }
    DrawToTarget(input, target_framebuffer, shading.tone_mapping);
    return RenderResult::kRendered;
}

void SceneRenderer::ShadowPass(const FrameInput& input, const glm::vec3& sun_direction, const std::vector<ItemPose>& poses) const {
    const ShadowMaps& maps = *resources_->shadow_maps;
    const std::vector<glm::mat4> light_space_matrices = CalculateLightSpaceMatrices(maps.Settings(), input.view_matrix, input.projection_matrix, sun_direction);
    resources_->pass_resources.BindFrameResources();
    glDisable(GL_BLEND);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_SCISSOR_TEST);
    maps.Render(light_space_matrices, [&](int /*cascade*/, const glm::mat4& light_space_matrix) {
        const std::vector<VisibleItem> casters = CollectVisibleItems(input.items, light_space_matrix, true, &poses);
        for (const bool instanced : {false, true}) {
            const ShaderProgram& program = instanced ? resources_->programs.shadow_instanced : resources_->programs.shadow;
            program.UseProgram();
            glUniform1i(program.Uniforms().shadow_pass, 1);
            glUniformMatrix4fv(program.Uniforms().light_space_matrix, 1, GL_FALSE, glm::value_ptr(light_space_matrix));
            DrawItems(casters, AlphaPass::kOpaque, instanced, program.Uniforms());
        }
    });
    glDisable(GL_CULL_FACE);
    glFrontFace(GL_CCW);
}

void SceneRenderer::BindFrameResources(const FrameShading& shading) const {
    resources_->pass_resources.BindFrameResources();
    if (shading.sky != nullptr) {
        const std::array<std::pair<GLint, GLuint>, 2> cube_maps {
            {{TextureUnit::kIrradianceMap, shading.sky->IrradianceMap()}, {TextureUnit::kPrefilterMap, shading.sky->PrefilterMap()}}};
        for (const auto& [unit, texture] : cube_maps) {
            glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(unit));
            glBindTexture(GL_TEXTURE_CUBE_MAP, texture);
        }
        glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(TextureUnit::kBrdfLut));
        glBindTexture(GL_TEXTURE_2D, resources_->brdf_lut.Get());
    }
    if (shading.shadows) {
        resources_->shadow_maps->BindForSampling(TextureUnit::kShadowMap);
    }
    if (shading.road_wetness) {
        glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(TextureUnit::kRoadWetness));
        glBindTexture(GL_TEXTURE_2D_ARRAY, resources_->road_wetness->Texture());
    }
}

void SceneRenderer::ApplyShading(const ProgramUniforms& uniforms, const FrameShading& shading) {
    glUniformMatrix4fv(uniforms.view_matrix, 1, GL_FALSE, glm::value_ptr(shading.view_matrix));
    glUniformMatrix4fv(uniforms.proj_matrix, 1, GL_FALSE, glm::value_ptr(shading.projection_matrix));
    glUniform3fv(uniforms.camera_world_position, 1, glm::value_ptr(shading.camera_position));
    glUniform1i(uniforms.use_ibl, shading.image_based_lighting ? 1 : 0);
    glUniform1i(uniforms.sky_files_are_ready, shading.image_based_lighting ? 1 : 0);
    glUniform1i(uniforms.shadow_pass, 0);
    glUniform1i(uniforms.shadow_is_enabled, shading.shadows ? 1 : 0);
    glUniform1i(uniforms.cascade_count, shading.cascade_count);
    glUniform1f(uniforms.scene_scale, shading.scene_scale);
    glUniform3fv(uniforms.shadow_light_direction, 1, glm::value_ptr(shading.shadow_light_direction));
    glUniform1i(uniforms.use_depth_offset, 0);
    glUniform3fv(uniforms.u_light_direction_location, 1, glm::value_ptr(shading.light.direction));
    glUniform3fv(uniforms.u_light_intensity_location, 1, glm::value_ptr(shading.light.intensity));
    glUniform1i(uniforms.u_apply_occlusion, 1);
    glUniform1i(uniforms.is_ambient, shading.is_ambient ? 1 : 0);
    SetAtmosphericHazeUniforms(uniforms, shading.haze);
    ApplyFalseColorMode(uniforms, shading.false_color);
    glUniform1i(uniforms.road_wetness_enabled, shading.road_wetness ? 1 : 0);
    glUniform1i(uniforms.road_surface, 0);
    glUniform4fv(uniforms.road_wetness_levels, static_cast<GLsizei>(shading.road_wetness_levels.size()), glm::value_ptr(shading.road_wetness_levels.front()));
}

void SceneRenderer::SolidPass(const FrameInput& input, const FrameShading& shading, const std::vector<VisibleItem>& visible) const {
    const auto& targets = *resources_->targets;
    targets.SceneFrameBuffer().Bind(FrameBuffer::BindingTarget::kFrameBufferTarget);
    FrameBuffer::SetDrawBuffers({GL_COLOR_ATTACHMENT0});
    glViewport(0, 0, shading.frame_size.width, shading.frame_size.height);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_SCISSOR_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.0F, 1.0F);
    const glm::vec4 clear_color = SolidPassClearColor(shading.image_based_lighting, input.background);
    glClearBufferfv(GL_COLOR, 0, glm::value_ptr(clear_color));
    glClear(GL_DEPTH_BUFFER_BIT);

    BindFrameResources(shading);
    for (const bool instanced : {false, true}) {
        if (instanced && !InstancingEnabled(shading.false_color != FalseColorMode::kOff)) {
            continue;  // the single path draws the instanced nodes too
        }
        const ShaderProgram& program = instanced ? resources_->programs.forward_instanced : resources_->programs.forward;
        program.UseProgram();
        ApplyShading(program.Uniforms(), shading);
        DrawItems(visible, AlphaPass::kOpaque, instanced, program.Uniforms(), shading.false_color);
    }
    // Lane boundaries lie on the road surface; the polygon offset of the opaque objects keeps them in front of it.
    glDisable(GL_POLYGON_OFFSET_FILL);
    DrawOverlays(input);
    if (shading.sky != nullptr) {
        resources_->sky_box.Draw(resources_->programs.sky, shading.view_matrix, shading.projection_matrix, shading.sky->PrefilterMap(), TextureUnit::kSkyEnvironment);
    }
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDisable(GL_CULL_FACE);
    glFrontFace(GL_CCW);
}

void SceneRenderer::WeatherPass(const FrameInput& input, const FrameShading& shading) const {
    const bool spray = !input.spray.empty() && shading.false_color == FalseColorMode::kOff;
    if (shading.haze.extinction_per_meter <= 0.0F && !RainVisible(input.weather) && !spray) {
        return;
    }
    // Over the resolved opaque scene and before the transparency, so that the composite still blends transparent
    // surfaces over the rain; transparent surfaces apply the haze themselves (see transparent.fs.glsl).
    const auto& targets = *resources_->targets;
    targets.ResolveFrameBuffer().Bind(FrameBuffer::BindingTarget::kFrameBufferTarget);
    FrameBuffer::SetDrawBuffers({GL_COLOR_ATTACHMENT0});
    glViewport(0, 0, shading.frame_size.width, shading.frame_size.height);
    WeatherDrawInput weather;
    weather.parameters = &input.weather;
    weather.animation_seconds = input.weather_animation_seconds;
    weather.view_matrix = shading.view_matrix;
    weather.projection_matrix = shading.projection_matrix;
    weather.camera_position = shading.camera_position;
    weather.viewport_height = shading.frame_size.height;
    weather.haze = shading.haze;
    weather.scene_depth = &targets.SceneDepth();
    weather.spray = spray ? &input.spray : nullptr;
    resources_->weather->Draw(weather);
}

void SceneRenderer::TransparentPass(const FrameShading& shading, const std::vector<VisibleItem>& visible, const bool draw_models) const {
    const auto& targets = *resources_->targets;
    targets.TransparentFrameBuffer().Bind(FrameBuffer::BindingTarget::kFrameBufferTarget);
    FrameBuffer::SetDrawBuffers({GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1});
    glViewport(0, 0, shading.frame_size.width, shading.frame_size.height);
    constexpr std::array<float, 4> kNoAccumulation {0.0F, 0.0F, 0.0F, 0.0F};
    constexpr std::array<float, 4> kFullyRevealed {1.0F, 1.0F, 1.0F, 1.0F};
    glClearBufferfv(GL_COLOR, 0, kNoAccumulation.data());
    glClearBufferfv(GL_COLOR, 1, kFullyRevealed.data());
    // Depth-tested against the opaque scene, but transparent surfaces do not occlude each other.
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_FALSE);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.0F, 1.0F);
    glEnable(GL_BLEND);
    glBlendFunci(0, GL_ONE, GL_ONE);
    glBlendFunci(1, GL_ZERO, GL_ONE_MINUS_SRC_COLOR);
    glBlendEquation(GL_FUNC_ADD);

    // Transparent surfaces receive no shadows; the shadow bindings stay valid for the shader's validation.
    FrameShading transparent_shading = shading;
    transparent_shading.shadows = false;
    transparent_shading.false_color = FalseColorMode::kOff;  // not drawn in false color modes
    BindFrameResources(transparent_shading);
    // In the false color modes the BLEND primitives of the models were drawn opaque; only the translucent boxes remain.
    std::vector<VisibleItem> boxes;
    if (!draw_models) {
        std::copy_if(visible.begin(), visible.end(), std::back_inserter(boxes), [](const VisibleItem& item) { return item.item->model == nullptr; });
    }
    const std::vector<VisibleItem>& items = draw_models ? visible : boxes;
    for (const bool instanced : {false, true}) {
        if (instanced && !draw_models) {
            continue;  // boxes are not instanced
        }
        const ShaderProgram& program = instanced ? resources_->programs.transparent_instanced : resources_->programs.transparent;
        program.UseProgram();
        ApplyShading(program.Uniforms(), transparent_shading);
        DrawItems(items, AlphaPass::kBlend, instanced, program.Uniforms());
    }
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDisable(GL_CULL_FACE);
    glFrontFace(GL_CCW);
}

void SceneRenderer::CompositePass(const PixelSize& frame_size) const {
    const auto& targets = *resources_->targets;
    targets.ResolveTransparency(frame_size.width, frame_size.height);
    targets.ResolveFrameBuffer().Bind(FrameBuffer::BindingTarget::kFrameBufferTarget);
    FrameBuffer::SetDrawBuffers({GL_COLOR_ATTACHMENT0});
    // The composite shader reads the transparency textures at gl_FragCoord, which matches the lower left corner layout.
    glViewport(0, 0, frame_size.width, frame_size.height);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    resources_->programs.composite.UseProgram();
    targets.ResolvedAccumulation().Bind(static_cast<GLuint>(TextureUnit::kCompositeAccumulation));
    targets.ResolvedRevealage().Bind(static_cast<GLuint>(TextureUnit::kCompositeRevealage));
    glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(TextureUnit::kCompositeMaterialId));
    glBindTexture(GL_TEXTURE_2D, resources_->pass_resources.IntegerTexture());
    resources_->pass_resources.DrawScreenQuad();
    glDisable(GL_BLEND);
}

void SceneRenderer::DrawOverlays(const FrameInput& input) const {
    OverlayRenderer& overlays = *resources_->overlays;
    overlays.DrawFlatMesh(input.flat_triangles, input.view_matrix, input.projection_matrix);
    overlays.DrawLines(input.lines, input.view_matrix, input.projection_matrix, input.viewport_height);
}

void SceneRenderer::TopItemsPass(const FrameInput& input, const FrameShading& shading) const {
    resources_->targets->ResolveFrameBuffer().Bind(FrameBuffer::BindingTarget::kFrameBufferTarget);
    FrameBuffer::SetDrawBuffers({GL_COLOR_ATTACHMENT0});
    glViewport(0, 0, shading.frame_size.width, shading.frame_size.height);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glClear(GL_DEPTH_BUFFER_BIT);

    std::vector<VisibleItem> items;
    items.reserve(input.top_items.size());
    for (const auto& item : input.top_items) {
        if (item.model != nullptr) {
            items.push_back({&item, std::nullopt});
        }
    }
    // The shadow map stays bound for the shader's validation; the top items receive no shadows.
    FrameShading top_shading = shading;
    top_shading.shadows = false;
    top_shading.false_color = FalseColorMode::kOff;  // e.g. the coordinate systems keep their colors
    BindFrameResources(top_shading);
    const ShaderProgram& program = resources_->programs.forward;
    program.UseProgram();
    ApplyShading(program.Uniforms(), top_shading);
    DrawItems(items, AlphaPass::kOpaque, false, program.Uniforms());
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glFrontFace(GL_CCW);
}

void SceneRenderer::PointCloudPass(const FrameInput& input, const FrameShading& shading, const bool depth_tested) const {
    const auto& targets = *resources_->targets;
    targets.ResolveFrameBuffer().Bind(FrameBuffer::BindingTarget::kFrameBufferTarget);
    FrameBuffer::SetDrawBuffers({GL_COLOR_ATTACHMENT0});
    glViewport(0, 0, shading.frame_size.width, shading.frame_size.height);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    if (depth_tested) {
        // The resolved scene has no depth of its own; the opaque scene depth is copied into it. The polygon offset of
        // the opaque objects keeps points that lie on a surface in front of it.
        targets.ResolveDepth(shading.frame_size.width, shading.frame_size.height);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LESS);
        glDepthMask(GL_TRUE);
    } else {
        glDisable(GL_DEPTH_TEST);
    }
    PointCloudFrame frame;
    frame.view_matrix = shading.view_matrix;
    frame.projection_matrix = shading.projection_matrix;
    frame.camera_position = shading.camera_position;
    frame.haze = shading.haze;
    frame.tone_mapping = shading.tone_mapping;
    frame.device_pixel_ratio = input.device_pixel_ratio;
    resources_->point_clouds->Draw(input.point_clouds, frame);
    glDisable(GL_DEPTH_TEST);
}

void SceneRenderer::DrawToTarget(const FrameInput& input, const GLuint target_framebuffer, const bool tone_mapping) const {
    const auto& program = resources_->programs.screen;
    glBindFramebuffer(GL_FRAMEBUFFER, target_framebuffer);
    glViewport(0, 0, input.viewport_width, input.viewport_height);
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);  // so that the clear also resets the depth buffer of the target
    glDisable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ZERO);
    glBlendEquation(GL_FUNC_ADD);
    glDisable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glDepthFunc(GL_LESS);
    glClearColor(0.0F, 0.0F, 0.0F, 1.0F);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

    program.UseProgram();
    glUniform1i(program.UniformLocation("enable_tone_mapping"), tone_mapping ? 1 : 0);
    glUniform1i(program.UniformLocation("selected_material_id"), kNoSelectedMaterial);
    resources_->targets->ResolvedColor().Bind(TextureUnit::kScreenColor);
    glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(TextureUnit::kScreenMaterialId));
    glBindTexture(GL_TEXTURE_2D, resources_->pass_resources.IntegerTexture());
    resources_->pass_resources.DrawScreenQuad();

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glUseProgram(0);
}

}  // namespace vecosim::render
