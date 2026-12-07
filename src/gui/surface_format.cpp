// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/surface_format.h"

namespace vecosim::gui {

namespace {

constexpr int kOpenGlMajorVersion = 4;
constexpr int kOpenGlMinorVersion = 5;
constexpr int kDepthBufferBits = 24;
constexpr int kMultisampleCount = 4;

}  // namespace

QSurfaceFormat DefaultSurfaceFormat() {
    QSurfaceFormat format;
    // Desktop OpenGL, never OpenGL ES: with the default renderable type, Qt chooses OpenGL ES on the NVIDIA EGL driver.
    format.setRenderableType(QSurfaceFormat::OpenGL);
    format.setVersion(kOpenGlMajorVersion, kOpenGlMinorVersion);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setDepthBufferSize(kDepthBufferBits);
    format.setSamples(kMultisampleCount);
    return format;
}

}  // namespace vecosim::gui
