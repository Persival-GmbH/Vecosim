// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_RENDER_TARGETS_H_
#define VECOSIM_RENDER_RENDER_TARGETS_H_

#include <memory>
#include <string>

#include <glad/glad.h>

#include "render/gl/frame_buffer.h"
#include "render/gl/texture.h"

namespace vecosim::render {

/**
 * @brief The offscreen targets of the scene and of the weighted blended order-independent transparency (WBOIT).
 *
 * - Scene framebuffer (multisampled): HDR color and depth of the opaque geometry and the sky.
 * - Resolve framebuffer (single-sampled): the resolved scene color. The composite pass blends the transparent layer
 *   onto it, and the final screen pass reads it. Its own depth attachment is not a copy of the scene depth: it serves
 *   overlays drawn on top of the finished scene (coordinate systems), which clear it first, and the sensor point clouds,
 *   which copy the scene depth into it first (ResolveDepth()).
 * - Transparency targets, allocated on demand by EnsureTransparencyTargets() (only frames with transparent primitives
 *   need them) and kept until these targets are replaced:
 *   - Transparent framebuffer (multisampled): accumulated weighted color (RGBA16F, attachment 0) and revealage (R8,
 *     attachment 1) of the transparent geometry, depth-tested against the scene depth.
 *   - Transparency resolve framebuffer (single-sampled): the resolved accumulation (attachment 0) and revealage (1),
 *     read by the composite pass. It is separate from the resolve framebuffer so that no texture is sampled while
 *     attached to the framebuffer being drawn into.
 *
 * The targets may be larger than the frame (see RenderTargetAllocation()): frames are drawn into the lower left
 * corner, and the resolves take the frame size.
 */
class RenderTargets {
   public:
    /**
     * @brief Allocates the scene and resolve targets. Requires a current OpenGL context.
     * @param width Width in pixels, at least 1.
     * @param height Height in pixels, at least 1.
     * @param samples Samples per pixel of the multisampled targets, at least 1 (see ClampSampleCount()).
     * @param error Receives a description if an allocation fails or a framebuffer is incomplete; may be nullptr.
     * @return The targets, or nullptr on failure.
     */
    static std::unique_ptr<RenderTargets> Create(int width, int height, int samples, std::string* error);

    ~RenderTargets();
    RenderTargets(const RenderTargets&) = delete;
    RenderTargets& operator=(const RenderTargets&) = delete;
    RenderTargets(RenderTargets&&) = delete;
    RenderTargets& operator=(RenderTargets&&) = delete;

    /**
     * @brief Allocates the transparency targets (same size and sample count, sharing the scene depth) unless they exist.
     *
     * A failed allocation is not retried for these targets; TransparencyFailed() then returns true.
     *
     * @param error Receives a description if the allocation fails; may be nullptr.
     * @return True if the transparency targets are available.
     */
    bool EnsureTransparencyTargets(std::string* error);

    /// @return True if the transparency targets are allocated.
    [[nodiscard]] bool HasTransparencyTargets() const { return transparency_ != nullptr; }

    /// @return True if allocating the transparency targets failed.
    [[nodiscard]] bool TransparencyFailed() const { return transparency_failed_; }

    /// @return The multisampled framebuffer the scene is drawn into (color attachment 0 and depth).
    [[nodiscard]] const FrameBuffer& SceneFrameBuffer() const { return scene_frame_buffer_; }

    /// @return The single-sampled framebuffer holding ResolvedColor() and a depth buffer for overlays; the composite pass
    /// draws into it.
    [[nodiscard]] const FrameBuffer& ResolveFrameBuffer() const { return resolve_frame_buffer_; }

    /// @return The multisampled depth texture of the scene; the weather passes read it.
    [[nodiscard]] const Texture& SceneDepth() const { return scene_depth_; }

    /// @return The single-sampled color texture holding the resolved scene (after the composite: including transparency).
    [[nodiscard]] const Texture& ResolvedColor() const { return resolved_color_; }

    /// @return The multisampled framebuffer of the transparency pass (accumulation 0, revealage 1, scene depth).
    /// @pre HasTransparencyTargets().
    [[nodiscard]] const FrameBuffer& TransparentFrameBuffer() const;

    /// @return The single-sampled accumulation texture of the transparency pass. @pre HasTransparencyTargets().
    [[nodiscard]] const Texture& ResolvedAccumulation() const;

    /// @return The single-sampled revealage texture of the transparency pass. @pre HasTransparencyTargets().
    [[nodiscard]] const Texture& ResolvedRevealage() const;

    /**
     * @brief Resolves the multisampled scene color of the frame into ResolvedColor().
     * @param width Width of the frame, at most Width().
     * @param height Height of the frame, at most Height().
     */
    void Resolve(int width, int height) const;

    /**
     * @brief Copies the multisampled scene depth of the frame into the depth attachment of ResolveFrameBuffer(), so
     * that geometry drawn into the resolved scene is depth-tested against the opaque scene.
     *
     * The depth of a pixel is taken from one of its samples (multisampled depth cannot be averaged), so edges of the
     * opaque objects may be off by one pixel for geometry drawn afterwards.
     *
     * @param width Width of the frame, at most Width().
     * @param height Height of the frame, at most Height().
     */
    void ResolveDepth(int width, int height) const;

    /**
     * @brief Resolves the multisampled accumulation and revealage of the frame into ResolvedAccumulation() and
     * ResolvedRevealage(). @pre HasTransparencyTargets().
     * @param width Width of the frame, at most Width().
     * @param height Height of the frame, at most Height().
     */
    void ResolveTransparency(int width, int height) const;

    /// @return Allocated width in pixels.
    [[nodiscard]] int Width() const { return width_; }

    /// @return Allocated height in pixels.
    [[nodiscard]] int Height() const { return height_; }

    /// @return Samples per pixel.
    [[nodiscard]] int Samples() const { return samples_; }

   private:
    struct TransparencyTargets;

    RenderTargets(int width, int height, int samples);

    int width_;
    int height_;
    int samples_;
    Texture scene_color_;
    Texture scene_depth_;
    FrameBuffer scene_frame_buffer_;
    Texture resolved_color_;
    Texture resolved_depth_;
    FrameBuffer resolve_frame_buffer_;
    std::unique_ptr<TransparencyTargets> transparency_;
    bool transparency_failed_ = false;
};

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_RENDER_TARGETS_H_
