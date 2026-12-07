// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/render_targets.h"

#include <stdexcept>
#include <vector>

#include "render/gl/gl_errors.h"

namespace vecosim::render {

namespace {

std::string SizeDescription(const int width, const int height, const int samples) {
    return std::to_string(width) + "x" + std::to_string(height) + " with " + std::to_string(samples) + " sample(s)";
}

}  // namespace

/// The targets of weighted blended order-independent transparency.
struct RenderTargets::TransparencyTargets {
    Texture accumulation;
    Texture revealage;
    FrameBuffer transparent_frame_buffer;
    Texture resolved_accumulation;
    Texture resolved_revealage;
    FrameBuffer resolve_frame_buffer;

    TransparencyTargets(const int width, const int height, const int samples, const Texture& scene_depth)
        : accumulation(Texture::Type::kTexture2DMultisample, Texture::Format::kRgba16F, width, height, Texture::SamplerDesc(), samples),
          revealage(Texture::Type::kTexture2DMultisample, Texture::Format::kR8, width, height, Texture::SamplerDesc(), samples),
          resolved_accumulation(Texture::Type::kTexture2D, Texture::Format::kRgba16F, width, height, Texture::SamplerDesc()),
          resolved_revealage(Texture::Type::kTexture2D, Texture::Format::kR8, width, height, Texture::SamplerDesc()) {
        transparent_frame_buffer.AttachColorTexture(accumulation, 0);
        transparent_frame_buffer.AttachColorTexture(revealage, 1);
        transparent_frame_buffer.AttachDepthTexture(scene_depth);
        resolve_frame_buffer.AttachColorTexture(resolved_accumulation, 0);
        resolve_frame_buffer.AttachColorTexture(resolved_revealage, 1);
    }
};

RenderTargets::RenderTargets(const int width, const int height, const int samples)
    : width_(width),
      height_(height),
      samples_(samples),
      scene_color_(Texture::Type::kTexture2DMultisample, Texture::Format::kRgba16F, width, height, Texture::SamplerDesc(), samples),
      scene_depth_(Texture::Type::kTexture2DMultisample, Texture::Format::kDepth24, width, height, Texture::SamplerDesc(), samples),
      resolved_color_(Texture::Type::kTexture2D, Texture::Format::kRgba16F, width, height, Texture::SamplerDesc()),
      resolved_depth_(Texture::Type::kTexture2D, Texture::Format::kDepth24, width, height, Texture::SamplerDesc()) {
    scene_frame_buffer_.AttachColorTexture(scene_color_, 0);
    scene_frame_buffer_.AttachDepthTexture(scene_depth_);
    resolve_frame_buffer_.AttachColorTexture(resolved_color_, 0);
    resolve_frame_buffer_.AttachDepthTexture(resolved_depth_);
}

RenderTargets::~RenderTargets() = default;

std::unique_ptr<RenderTargets> RenderTargets::Create(const int width, const int height, const int samples, std::string* error) {
    const auto describe = [&](const std::string& problem) {
        if (error != nullptr) {
            *error = problem + " while allocating the " + SizeDescription(width, height, samples) + " scene render targets. Try a lower anti-aliasing level.";
        }
    };
    if (width < 1 || height < 1 || samples < 1) {
        describe("invalid size or sample count");
        return nullptr;
    }

    TakeGlErrors();                                                                     // only report errors of these allocations
    std::unique_ptr<RenderTargets> targets(new RenderTargets(width, height, samples));  // NOLINT(cppcoreguidelines-owning-memory): private constructor
    if (const std::vector<GLenum> errors = TakeGlErrors(); !errors.empty()) {
        describe("OpenGL error " + GlErrorNames(errors));
        return nullptr;
    }
    // Rendering into an incomplete framebuffer fails silently, so it is checked here once.
    for (const FrameBuffer* frame_buffer : {&targets->scene_frame_buffer_, &targets->resolve_frame_buffer_}) {
        if (const GLenum status = frame_buffer->Status(); status != GL_FRAMEBUFFER_COMPLETE) {
            describe(std::string("incomplete framebuffer (") + FrameBufferStatusName(status) + ")");
            return nullptr;
        }
    }
    return targets;
}

bool RenderTargets::EnsureTransparencyTargets(std::string* error) {
    if (transparency_ != nullptr) {
        return true;
    }
    if (transparency_failed_) {
        return false;
    }
    const auto fail = [&](const std::string& problem) {
        transparency_.reset();
        transparency_failed_ = true;
        if (error != nullptr) {
            *error = problem + " while allocating the " + SizeDescription(width_, height_, samples_) + " transparency render targets. Try a lower anti-aliasing level.";
        }
        return false;
    };
    TakeGlErrors();  // only report errors of these allocations
    transparency_ = std::make_unique<TransparencyTargets>(width_, height_, samples_, scene_depth_);
    if (const std::vector<GLenum> errors = TakeGlErrors(); !errors.empty()) {
        return fail("OpenGL error " + GlErrorNames(errors));
    }
    for (const FrameBuffer* frame_buffer : {&transparency_->transparent_frame_buffer, &transparency_->resolve_frame_buffer}) {
        if (const GLenum status = frame_buffer->Status(); status != GL_FRAMEBUFFER_COMPLETE) {
            return fail(std::string("incomplete framebuffer (") + FrameBufferStatusName(status) + ")");
        }
    }
    return true;
}

namespace {

template <typename T>
const T& Required(const std::unique_ptr<T>& pointer) {
    if (pointer == nullptr) {
        throw std::logic_error("the transparency render targets are not allocated");
    }
    return *pointer;
}

}  // namespace

const FrameBuffer& RenderTargets::TransparentFrameBuffer() const { return Required(transparency_).transparent_frame_buffer; }

const Texture& RenderTargets::ResolvedAccumulation() const { return Required(transparency_).resolved_accumulation; }

const Texture& RenderTargets::ResolvedRevealage() const { return Required(transparency_).resolved_revealage; }

void RenderTargets::Resolve(const int width, const int height) const {
    FrameBuffer::BlitColorAttachment(scene_frame_buffer_, 0, resolve_frame_buffer_.Id(), 0, width, height, GL_NEAREST);
}

void RenderTargets::ResolveDepth(const int width, const int height) const {
    // Both depth attachments have the same format, as blitting depth requires; depth is never filtered.
    glBlitNamedFramebuffer(scene_frame_buffer_.Id(), resolve_frame_buffer_.Id(), 0, 0, width, height, 0, 0, width, height, GL_DEPTH_BUFFER_BIT, GL_NEAREST);
}

void RenderTargets::ResolveTransparency(const int width, const int height) const {
    const TransparencyTargets& transparency = Required(transparency_);
    FrameBuffer::BlitColorAttachment(transparency.transparent_frame_buffer, 0, transparency.resolve_frame_buffer.Id(), 0, width, height, GL_NEAREST);
    FrameBuffer::BlitColorAttachment(transparency.transparent_frame_buffer, 1, transparency.resolve_frame_buffer.Id(), 1, width, height, GL_NEAREST);
}

}  // namespace vecosim::render
