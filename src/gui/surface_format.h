// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_SURFACE_FORMAT_H_
#define VECOSIM_GUI_SURFACE_FORMAT_H_

#include <QSurfaceFormat>

namespace vecosim::gui {

/**
 * @brief The OpenGL format of all of Vecosim's contexts, set with QSurfaceFormat::setDefaultFormat() before the
 * QApplication is created.
 *
 * Desktop OpenGL 4.5 Core with a depth buffer and multisampling, as the renderer (glad, 4.5 Core) needs. The
 * renderable type is set explicitly: left at the default, Qt picks OpenGL ES on the NVIDIA EGL driver (e.g. on
 * Wayland with PRIME render offload), and asking for OpenGL ES 4.5 fails with EGL_BAD_MATCH.
 *
 * @return The default surface format.
 */
QSurfaceFormat DefaultSurfaceFormat();

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_SURFACE_FORMAT_H_
