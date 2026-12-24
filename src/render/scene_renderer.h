// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_SCENE_RENDERER_H_
#define VECOSIM_RENDER_SCENE_RENDERER_H_

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <glad/glad.h>
#include <glm/glm.hpp>

#include "render/environment_map/sky_image_reader.h"
#include "render/environment_map/sky_load_state.h"
#include "render/false_color.h"
#include "render/frame_policy.h"
#include "render/gl/gpu_memory_info.h"
#include "render/lighting/light_settings.h"
#include "render/lighting/sun_light.h"
#include "render/model/gpu_model.h"
#include "render/model/model_pose.h"
#include "render/overlay/overlay_geometry.h"
#include "render/point_cloud/point_cloud_geometry.h"
#include "render/textures/multiple_models_textures_loader.h"
#include "scene/scene_style.h"
#include "weather/road_spray.h"
#include "weather/weather_parameters.h"

namespace vecosim::render {

/**
 * @brief One object to draw.
 */
struct DrawItem {
    /// The model to draw, or nullptr to draw the unit box (the fallback of objects without a 3D model). Not owned; must
    /// stay alive during Render().
    const GpuModel* model = nullptr;

    /// For a model: transform from glTF model to world coordinates (see GltfObjectModelMatrix()). For the box: the
    /// transform of the unit box (translation, rotation and scaling by the object dimension).
    glm::mat4 model_matrix {1.0F};

    /// RGBA base color of the box, linear for a lit box (DisplayToLinear() converts display colors), the display color
    /// for an unlit one; ignored for models. A box with alpha below 1 is translucent: it is blended in the transparency
    /// pass, keeps its color in the false color modes and casts no shadow (see BoxAlphaPass()).
    glm::vec4 color {1.0F};

    /// Moved nodes and posed skins of the model, or null to draw it as stored in the file. Ignored for the box
    /// and for top items.
    std::shared_ptr<const ModelPose> pose;
    /// Draw the box without lighting and without receiving shadows, e.g. the detected objects. Ignored for
    /// models.
    bool unlit = false;
    /// The upward-facing surfaces of the model get wet where FrameInput::road_wetness says so, e.g. the environment
    /// with the roads. Ignored for the box and for top items.
    bool road_surface = false;
};

/**
 * @brief Everything one frame is rendered from. All positions and directions are in the OSI world frame.
 */
struct FrameInput {
    glm::mat4 view_matrix {1.0F};                           ///< World to camera.
    glm::mat4 projection_matrix {1.0F};                     ///< Camera to clip space.
    glm::vec3 camera_position {0.0F};                       ///< Eye position of the camera.
    glm::vec3 camera_target {0.0F, 1.0F, 0.0F};             ///< Point the camera looks at (for the camera light).
    int viewport_width = 0;                                 ///< Width of the target in device pixels.
    int viewport_height = 0;                                ///< Height of the target in device pixels.
    glm::vec4 background = scene::SceneStyle::kBackground;  ///< Display color of the background.
    LightSettings light;                                    ///< Light of the frame.
    float scene_scale = 100.0F;                             ///< Size of the scene in meters (diagonal of its bounds), tunes the shadow bias; 100 for traces.
    std::vector<DrawItem> items;                            ///< Objects to draw.

    /// Unlit triangles drawn with the opaque scene, e.g. the lane boundaries. Uploaded to the GPU only when a
    /// different mesh is passed, so pass the same pointer as long as the mesh does not change.
    std::shared_ptr<const std::vector<FlatVertex>> flat_triangles;

    /// Thick lines drawn with the opaque scene (lanes, bounding boxes, information lines). The lines with a width in
    /// meters are uploaded to the GPU only when a different list is passed, so pass the same pointer as long as the
    /// lines do not change; those with a width in pixels are rebuilt every frame.
    std::shared_ptr<const std::vector<LineSet>> lines;

    /// Models drawn last and unlit on top of everything else, e.g. coordinate systems: the depth buffer is cleared
    /// before them, so they are always visible but occlude each other correctly. Not culled and casting no shadows;
    /// models only (the default box is not drawn here), and only their OPAQUE and MASK primitives of nodes drawn one by
    /// one: instanced meshes, BLEND primitives and poses are not drawn for top items.
    std::vector<DrawItem> top_items;

    /// Environmental effects of the frame: atmospheric haze and rain. The default shows neither.
    weather::WeatherParameters weather;

    /// The surfaces of the wet lanes with their wetness (see visualization::LaneWetnessTriangles()), drawn into a
    /// top-down wetness map around the camera that makes the road surface items wet; null or empty for dry roads. Uploaded
    /// to the GPU only when a different mesh is passed. Ignored in the false color modes.
    std::shared_ptr<const std::vector<FlatVertex>> road_wetness;

    /// The particles of the road spray, from the farthest to the nearest (see weather::RoadSpray); drawn with the
    /// environmental effects. Empty for none.
    std::vector<weather::SprayParticle> spray;

    /// False color mode of the frame: colors the items by primitive, mesh, material or OpenMATERIAL 3D material
    /// instead of shading them. Turns off tone mapping, shadows, instancing and the transparency pass for models (BLEND
    /// primitives are drawn opaque; translucent boxes are still blended); the caller also leaves out the environmental
    /// effects. Top items, overlays and translucent boxes keep their colors.
    FalseColorMode false_color = FalseColorMode::kOff;

    /// Animation time of the rain in seconds, e.g. the simulation time since the first frame of the trace. Driving the
    /// rain by the simulation time keeps it at the same phase for the same frame when pausing or seeking.
    double weather_animation_seconds = 0.0;

    /// Sensor point clouds, drawn unlit into the resolved scene after the transparency, so that they
    /// stay crisp behind glass. Their points and values are uploaded only when other vectors are passed for the same
    /// place in the list (see PointCloudDrawItem), so keep the order of the clouds stable. They keep their colors in the
    /// false color modes.
    std::vector<PointCloudDrawItem> point_clouds;

    /// Draw the point clouds on top of everything instead of depth-testing them against the opaque scene ("Show
    /// Occluded Detections"); then they are drawn after the top items.
    bool point_clouds_on_top = false;

    /// Device pixels per logical pixel of the target, e.g. 2 on a high-DPI display; scales the point sizes.
    float device_pixel_ratio = 1.0F;
};

/// Outcome of SceneRenderer::Render().
enum class RenderResult : std::uint8_t {
    kRendered,  ///< The scene was drawn into the target.
    kSkipped,   ///< Nothing to draw (empty viewport); the target is untouched.
    kFailed     ///< The scene could not be drawn; see the error message.
};

/**
 * @brief Settings that rarely change.
 */
struct RenderSettings {
    int requested_samples = 8;  ///< Anti-aliasing samples per pixel; 0 or 1 turns MSAA off. Clamped to the GPU limits.
    std::chrono::milliseconds texture_upload_budget =
        MultipleModelsTexturesLoader::kDefaultUploadBudget;  ///< Time per frame for uploading queued textures; at least one is uploaded.
    bool frustum_culling = true;                             ///< Skip objects, nodes and instance clusters outside the view.
};

/**
 * @brief Renders the 3D scene with forward PBR shading into a framebuffer chosen by the caller.
 *
 * Frame graph: upload the next chunk of queued textures; start loading the requested sky in the background if needed,
 * or upload it once its images are read; pose the animated nodes of the items and upload the joint matrices of all
 * skinned items into one buffer; shadow pass (cascaded
 * shadow maps of the sun, OPAQUE and MASK primitives, culled per cascade); solid pass into the multisampled HDR scene
 * buffer (OPAQUE and MASK primitives with image-based lighting from the sky and shadows, culled against the camera
 * frustum; meshes used by several nodes are instanced), then the sky background; resolve; environmental effects:
 * atmospheric haze over the resolved scene and rain streaks in front of it; transparency pass with
 * weighted blended order-independent transparency (BLEND primitives and translucent boxes) and its composite onto the
 * resolved scene; final screen pass into the target framebuffer with tone mapping (while a sky is shown) and gamma correction. The unlit
 * overlays (flat triangles and thick lines) are drawn into the scene buffer after the opaque objects; the top items are
 * drawn unlit into the resolved scene after the transparency, with a depth buffer of their own. The sensor point clouds
 * are drawn into the resolved scene after the transparency too: depth-tested against a copy of the opaque scene depth
 * before the top items, or, with FrameInput::point_clouds_on_top, without depth test after them.
 *
 * Image-based lighting needs the sky assets, see SetSkyDirectory(). Problems that do not stop rendering (a sky that
 * cannot be loaded, shadow maps or transparency targets that cannot be allocated) are collected for TakeWarnings(); the
 * frame is then rendered without that feature.
 *
 * GPU memory: the offscreen targets are allocated in steps (RenderTargetAllocation()), so that resizing the view does
 * not reallocate them on every step; the transparency targets only once a frame has transparent primitives. Shadow maps
 * are only held while the shadow pass runs, and High and Ultra are lowered to fit the available GPU memory where the
 * driver reports it (ShadowQualityWithinBudget()).
 *
 * Requirements: an OpenGL 4.5 Core context, current on the calling thread for every call (including destruction or
 * Release()), with glad loaded (gladLoadGLLoader()). The default framebuffer 0 is never bound: the final pass writes to
 * the framebuffer passed to Render(), e.g. QOpenGLWidget::defaultFramebufferObject(), which may change between frames.
 *
 * OpenGL state after Render(): the target framebuffer is bound, the viewport covers the target, depth test, face
 * culling, blending, scissor test, stencil test, depth clamping and polygon offset are disabled, the depth function is
 * GL_LESS, the cull face is GL_BACK, the blend function is (GL_ONE, GL_ZERO) with GL_FUNC_ADD, the depth mask and color
 * mask are enabled, texture unit 0 is active with no 2D texture bound, and no program or vertex array is bound.
 * Seamless cube map filtering (GL_TEXTURE_CUBE_MAP_SEAMLESS) is enabled by Initialize() and stays enabled.
 */
class SceneRenderer {
   public:
    SceneRenderer();
    ~SceneRenderer();
    SceneRenderer(const SceneRenderer&) = delete;
    SceneRenderer& operator=(const SceneRenderer&) = delete;
    SceneRenderer(SceneRenderer&&) = delete;
    SceneRenderer& operator=(SceneRenderer&&) = delete;

    /**
     * @brief Checks the context, compiles the shaders and creates the fixed resources.
     *
     * Requires glad to be loaded for a current OpenGL 4.5 Core context; otherwise it fails with a message instead of
     * calling into an unloaded function pointer.
     * @param error Receives a description (e.g. a shader compiler log) on failure; may be nullptr.
     * @return True on success.
     */
    bool Initialize(std::string* error);

    /// @return True after a successful Initialize() and before Release().
    [[nodiscard]] bool IsInitialized() const;

    /// @brief Deletes all OpenGL resources of the renderer (not those of GpuModels). Requires the context to be current.
    /// A sky read running in the background is canceled and joined, which can block for up to about a second.
    void Release();

    /**
     * @brief Changes the settings; a changed sample count reallocates the render targets in the next frame.
     * @param settings The settings.
     */
    void SetSettings(const RenderSettings& settings);

    /// @return The current settings.
    [[nodiscard]] const RenderSettings& Settings() const { return settings_; }

    /// @return The sample count the render targets use, 0 before the first frame.
    [[nodiscard]] int SampleCount() const;

    /// @return The sample limits of the GPU, known after Initialize().
    [[nodiscard]] const SampleLimits& Limits() const { return limits_; }

    /**
     * @brief Queues the textures of a model for budgeted upload during the following frames.
     * @param model The model; its textures are referenced weakly.
     */
    void QueueTextureUpload(const GpuModel& model);

    /// @return True while queued textures are still waiting for upload.
    [[nodiscard]] bool TextureUploadsPending() const;

    /**
     * @brief Forgets the queued texture uploads, e.g. when a new session begins and draws other models first.
     *
     * Textures already uploaded stay with their models; a model queued again later resumes where it stopped.
     */
    void ForgetTextureUploads();

    /**
     * @brief Sets the directory of the sky assets.
     *
     * The directory contains one directory per sky, `clear/`, `partially_cloudy/` and `fully_clouded/`, each with
     * `irradiance.ktx2` and `specular.ktx2` (see SkyDirectory()). Nothing is read here: Render() starts reading a sky
     * on a background thread when it is first requested (LightSettings::image_based_lighting) and whenever a sky is
     * requested that is not cached, and uploads it once it is read (see SkyLoadPending()). The last
     * SkyLoadState::kCachedSkies skies stay on the GPU, so switching back to one of them is instant. A sky that fails
     * to load is reported once through TakeWarnings() and not retried until this function is called again; meanwhile
     * the frame is rendered without sky and image-based lighting. Calling this function drops the cached skies. May be
     * called without a current context; the skies' textures are released during the next Render().
     *
     * @param directory The sky root, e.g. "<installation>/assets/sky".
     */
    void SetSkyDirectory(const std::filesystem::path& directory);

    /**
     * @brief Returns and clears the problems collected since the last call that did not stop rendering.
     *
     * Each problem is reported once: a sky that cannot be loaded (missing or invalid file, no sky directory), shadow
     * maps that cannot be allocated for the selected quality (not retried until the quality changes), a shadow quality
     * lowered to fit the available GPU memory, transparency targets that cannot be allocated (not retried until the
     * render targets are reallocated), or a failed BRDF lookup table. The frame is rendered without the affected
     * feature.
     *
     * @return Messages describing the problem and how to fix it.
     */
    [[nodiscard]] std::vector<std::string> TakeWarnings();

    /// @return The sky shown in the last rendered frame, or no value if none was shown.
    [[nodiscard]] std::optional<SkyType> ShownSky() const { return shown_sky_; }

    /**
     * @brief Whether the sky requested in the last frame is still being loaded.
     *
     * While it is, the frame is drawn without sky, or with the previously shown sky if it is still cached. The caller
     * keeps rendering frames (e.g. schedules another repaint) until this turns false: the requested sky is then shown,
     * or it failed and a warning is available from TakeWarnings().
     *
     * @return True while the requested sky is awaited.
     */
    [[nodiscard]] bool SkyLoadPending() const { return sky_load_pending_; }

    /**
     * @brief Renders one frame into the target framebuffer.
     *
     * Render targets are (re)allocated when the sample count changes or the viewport no longer fits them well (see
     * RenderTargetAllocation()). If the requested sample
     * count cannot be allocated, lower counts are tried down to one; SampleCount() tells what is used. If even that
     * fails, the target is only cleared with the background and kFailed is returned (on every frame, with the same
     * message, so the caller's Reporter can count the repeats); the allocation is retried once the viewport size or the
     * sample count changes.
     *
     * @param input The frame.
     * @param target_framebuffer Framebuffer to draw the final image into, e.g. QOpenGLWidget::defaultFramebufferObject().
     *   Must not be 0: the window-system framebuffer is never drawn to.
     * @param error Receives a description if kFailed is returned; may be nullptr.
     * @return kRendered, kSkipped (empty viewport, nothing to do) or kFailed.
     */
    RenderResult Render(const FrameInput& input, GLuint target_framebuffer, std::string* error);

   private:
    struct Resources;
    struct FrameShading;
    struct VisibleItem;
    struct ItemPose;

    bool EnsureRenderTargets(int width, int height, std::string* error);
    std::optional<SkyType> PrepareSky(const LightSettings& light);
    void CollectSkyImages(SkyType selected_sky);
    void StartSkyLoad(SkyType sky);
    void ReportSkyFailure(SkyType sky, const std::string& reason);
    bool PrepareShadowMaps(ShadowQuality quality);
    void ReleaseShadowMaps(ShadowQuality quality);
    bool PrepareTransparencyTargets();
    [[nodiscard]] std::vector<ItemPose> PreparePoses(const std::vector<DrawItem>& items);
    [[nodiscard]] std::vector<VisibleItem> CollectVisibleItems(const std::vector<DrawItem>& items, const glm::mat4& clip_from_world, bool shadow_casters,
                                                               const std::vector<ItemPose>* poses) const;
    void ShadowPass(const FrameInput& input, const glm::vec3& sun_direction, const std::vector<ItemPose>& poses) const;
    void BindFrameResources(const FrameShading& shading) const;
    static void ApplyShading(const ProgramUniforms& uniforms, const FrameShading& shading);
    void DrawItems(const std::vector<VisibleItem>& items, AlphaPass pass, bool instanced, const ProgramUniforms& uniforms, FalseColorMode false_color = FalseColorMode::kOff) const;
    void SolidPass(const FrameInput& input, const FrameShading& shading, const std::vector<VisibleItem>& visible) const;
    void WeatherPass(const FrameInput& input, const FrameShading& shading) const;
    void TransparentPass(const FrameShading& shading, const std::vector<VisibleItem>& visible, bool draw_models) const;
    void CompositePass(const PixelSize& frame_size) const;
    void DrawOverlays(const FrameInput& input) const;
    void TopItemsPass(const FrameInput& input, const FrameShading& shading) const;
    void PointCloudPass(const FrameInput& input, const FrameShading& shading, bool depth_tested) const;
    void DrawToTarget(const FrameInput& input, GLuint target_framebuffer, bool tone_mapping) const;

    RenderSettings settings_;
    SampleLimits limits_;
    int max_texture_size_ = 0;                             ///< GL_MAX_TEXTURE_SIZE, limits the render target allocation.
    GpuMemoryQuery memory_query_ = GpuMemoryQuery::kNone;  ///< How the available GPU memory is queried.
    std::unique_ptr<Resources> resources_;
    MultipleModelsTexturesLoader texture_loader_;

    struct TargetConfiguration {
        int width = 0;
        int height = 0;
        int samples = 0;

        bool operator==(const TargetConfiguration& other) const { return width == other.width && height == other.height && samples == other.samples; }
    };

    std::optional<TargetConfiguration> requested_targets_;  ///< Viewport and sample count the current targets were last used for.
    std::optional<TargetConfiguration> failed_targets_;     ///< Configuration whose allocation failed; not retried.
    std::string last_target_error_;                         ///< Message of that failure.

    SkyLoadState sky_state_;                              ///< Which skies are cached, loading or failed.
    SkyImageReader sky_reader_;                           ///< Reads the requested sky in the background.
    bool sky_directory_changed_ = false;                  ///< SetSkyDirectory() was called; the cached skies are released in the next frame.
    bool sky_load_pending_ = false;                       ///< The sky requested in the last frame is still awaited.
    std::optional<SkyType> shown_sky_;                    ///< The sky of the last frame.
    std::optional<ShadowQuality> shadow_maps_quality_;    ///< Quality the current shadow maps were requested with.
    std::optional<ShadowQuality> failed_shadow_quality_;  ///< Quality whose shadow maps could not be allocated; not retried.
    std::set<ShadowQuality> budget_warned_qualities_;     ///< Qualities whose lowering to the memory budget was reported (until Initialize()).
    std::vector<std::string> warnings_;                   ///< Problems for TakeWarnings().
};

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_SCENE_RENDERER_H_
