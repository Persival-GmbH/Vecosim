// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_GPU_INFO_H_
#define VECOSIM_GUI_GPU_INFO_H_

#include <QString>

namespace vecosim::gui {

/**
 * @brief Describes the GPU and driver for the log file header.
 *
 * Creates a temporary offscreen OpenGL context. Requires a QGuiApplication.
 *
 * @return E.g. "NVIDIA GeForce RTX 4070 (OpenGL 4.6.0 NVIDIA 550.54)", or "unknown" if no context can be created.
 */
QString QueryGpuDescription();

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_GPU_INFO_H_
