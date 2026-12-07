// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_RENDER_GL_GL_ERRORS_H_
#define VECOSIM_RENDER_GL_GL_ERRORS_H_

#include <string>
#include <vector>

#include <glad/glad.h>

namespace vecosim::render {

/**
 * @brief Empties the OpenGL error queue and returns everything it held.
 *
 * The driver keeps one flag per error code and glGetError() pops a single one, so a lone call can leave other errors
 * behind. The number of iterations is capped because a lost context may keep reporting itself.
 *
 * @return The pending errors, oldest first.
 */
std::vector<GLenum> TakeGlErrors();

/**
 * @brief Formats OpenGL error codes for a message.
 * @param errors Error codes, e.g. from TakeGlErrors().
 * @return E.g. "GL_OUT_OF_MEMORY, GL_INVALID_VALUE".
 */
std::string GlErrorNames(const std::vector<GLenum>& errors);

}  // namespace vecosim::render

#endif  // VECOSIM_RENDER_GL_GL_ERRORS_H_
