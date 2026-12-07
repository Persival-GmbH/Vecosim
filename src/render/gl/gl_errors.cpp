// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/gl/gl_errors.h"

#include <sstream>

namespace vecosim::render {

namespace {

constexpr int kMaxErrors = 16;

const char* GlErrorName(const GLenum error) {
    switch (error) {
        case GL_INVALID_ENUM:
            return "GL_INVALID_ENUM";
        case GL_INVALID_VALUE:
            return "GL_INVALID_VALUE";
        case GL_INVALID_OPERATION:
            return "GL_INVALID_OPERATION";
        case GL_INVALID_FRAMEBUFFER_OPERATION:
            return "GL_INVALID_FRAMEBUFFER_OPERATION";
        case GL_OUT_OF_MEMORY:
            return "GL_OUT_OF_MEMORY";
        case GL_STACK_UNDERFLOW:
            return "GL_STACK_UNDERFLOW";
        case GL_STACK_OVERFLOW:
            return "GL_STACK_OVERFLOW";
        default:
            return nullptr;
    }
}

}  // namespace

std::vector<GLenum> TakeGlErrors() {
    std::vector<GLenum> errors;
    for (int i = 0; i < kMaxErrors; ++i) {
        const GLenum error = glGetError();
        if (error == GL_NO_ERROR) {
            break;
        }
        errors.push_back(error);
    }
    return errors;
}

std::string GlErrorNames(const std::vector<GLenum>& errors) {
    std::ostringstream names;
    for (std::size_t i = 0; i < errors.size(); ++i) {
        if (i > 0) {
            names << ", ";
        }
        if (const char* name = GlErrorName(errors[i]); name != nullptr) {
            names << name;
        } else {
            names << "0x" << std::hex << errors[i] << std::dec;
        }
    }
    return names.str();
}

}  // namespace vecosim::render
