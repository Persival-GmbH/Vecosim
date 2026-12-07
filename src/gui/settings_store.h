// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_SETTINGS_STORE_H_
#define VECOSIM_GUI_SETTINGS_STORE_H_

#include <optional>

#include <QColor>
#include <QStringList>

#include <glm/glm.hpp>

#include "cosim/run_settings.h"
#include "net/tcp_connection_settings.h"
#include "scene/camera_mode.h"
#include "visualization/detected_object_style.h"
#include "visualization/lighting_options.h"
#include "visualization/point_cloud_style.h"
#include "visualization/render_options.h"
#include "visualization/scene_visibility.h"
#include "visualization/warning_options.h"

class QSettings;

namespace vecosim::gui {

/**
 * @brief Reads the camera mode and moving speed of the left viewport menu; missing or invalid values get their
 * defaults (Track Object, full speed).
 * @param settings The settings to read.
 * @return The camera settings.
 */
scene::CameraSettings LoadCameraSettings(const QSettings& settings);

/**
 * @brief Writes the camera mode and moving speed of the left viewport menu.
 * @param settings The settings to write.
 * @param camera The camera settings.
 */
void SaveCameraSettings(QSettings& settings, const scene::CameraSettings& camera);

/**
 * @brief Reads the lighting options of the left viewport menu; missing or invalid values get their defaults.
 * @param settings The settings to read.
 * @return The options.
 */
visualization::LightingOptions LoadLightingOptions(const QSettings& settings);

/**
 * @brief Writes the lighting options of the left viewport menu.
 * @param settings The settings to write.
 * @param options The options.
 */
void SaveLightingOptions(QSettings& settings, const visualization::LightingOptions& options);

/**
 * @brief Reads the visualization settings of the settings window; missing or invalid values get their defaults.
 * @param settings The settings to read.
 * @return The options.
 */
visualization::RenderOptions LoadRenderOptions(const QSettings& settings);

/**
 * @brief Writes the visualization settings of the settings window.
 * @param settings The settings to write.
 * @param options The options.
 */
void SaveRenderOptions(QSettings& settings, const visualization::RenderOptions& options);

/**
 * @brief Reads which ground truth elements the 3D view shows (left viewport menu: "Ground truth" and "Show Bounding
 * Boxes"); missing or invalid values get their defaults.
 * @param settings The settings to read.
 * @return The visibility.
 */
visualization::SceneVisibility LoadSceneVisibility(const QSettings& settings);

/**
 * @brief Writes which ground truth elements the 3D view shows.
 * @param settings The settings to write.
 * @param visibility The visibility.
 */
void SaveSceneVisibility(QSettings& settings, const visualization::SceneVisibility& visibility);

/**
 * @brief Reads which warnings are reported (settings window, "Warnings" page); missing or invalid values are on.
 * @param settings The settings to read.
 * @return The options.
 */
visualization::WarningOptions LoadWarningOptions(const QSettings& settings);

/**
 * @brief Writes which warnings are reported.
 * @param settings The settings to write.
 * @param options The options.
 */
void SaveWarningOptions(QSettings& settings, const visualization::WarningOptions& options);

/**
 * @brief Reads the last TCP connection (File > Set TCP Connection); missing or invalid values get their defaults.
 * @param settings The settings to read.
 * @return The connection settings.
 */
net::TcpConnectionSettings LoadTcpConnectionSettings(const QSettings& settings);

/**
 * @brief Writes the last TCP connection.
 * @param settings The settings to write.
 * @param tcp The connection settings.
 */
void SaveTcpConnectionSettings(QSettings& settings, const net::TcpConnectionSettings& tcp);

/**
 * @brief Reads whether "Show occluded detections" is checked; off if missing or invalid.
 * @param settings The settings to read.
 * @return True to draw the detections on top of everything.
 */
bool LoadShowOccludedDetections(const QSettings& settings);

/**
 * @brief Writes whether "Show occluded detections" is checked.
 * @param settings The settings to write.
 * @param show True if checked.
 */
void SaveShowOccludedDetections(QSettings& settings, bool show);

/**
 * @brief Reads the pacing the user chose last in the playback bar for live runs.
 * @param settings The settings to read.
 * @return The pacing, or nothing if the user never chose one or the stored value is invalid.
 */
std::optional<cosim::PacingMode> LoadPacingChoice(const QSettings& settings);

/**
 * @brief Writes the pacing the user chose in the playback bar for live runs.
 * @param settings The settings to write.
 * @param pacing The pacing.
 */
void SavePacingChoice(QSettings& settings, cosim::PacingMode pacing);

/// Number of FMUs listed under Recent FMUs in the library of the orchestration editor.
inline constexpr int kMaxRecentFmus = 10;

/**
 * @brief Reads the FMUs the user added last to the library (Recent FMUs).
 * @param settings The settings to read.
 * @return The FMU paths, most recent first, at most kMaxRecentFmus.
 */
QStringList LoadRecentFmus(const QSettings& settings);

/**
 * @brief Writes the recent FMUs of the library.
 * @param settings The settings to write.
 * @param fmus The FMU paths, most recent first; only the first kMaxRecentFmus are kept.
 */
void SaveRecentFmus(QSettings& settings, const QStringList& fmus);

/**
 * @brief Puts an FMU at the front of the recent FMUs: an entry for the same file moves there, and the list is cut to
 * kMaxRecentFmus.
 * @param fmus The recent FMUs, most recent first.
 * @param fmu The FMU path.
 * @return The new list.
 */
QStringList WithRecentFmu(const QStringList& fmus, const QString& fmu);

/// Number of systems listed under File > Open Recent.
inline constexpr int kMaxRecentSystems = 10;

/**
 * @brief Reads the systems the user opened or saved last (File > Open Recent).
 * @param settings The settings to read.
 * @return The SSD paths, most recent first, at most kMaxRecentSystems.
 */
QStringList LoadRecentSystems(const QSettings& settings);

/**
 * @brief Writes the recent systems.
 * @param settings The settings to write.
 * @param systems The SSD paths, most recent first; only the first kMaxRecentSystems are kept.
 */
void SaveRecentSystems(QSettings& settings, const QStringList& systems);

/**
 * @brief Puts a system at the front of the recent systems: an entry for the same file moves there, and the list is cut
 * to kMaxRecentSystems.
 * @param systems The recent systems, most recent first.
 * @param system The SSD path.
 * @return The new list.
 */
QStringList WithRecentSystem(const QStringList& systems, const QString& system);

/**
 * @brief Reads the style of a sensor's point cloud.
 *
 * The style is stored under the kind and sensor ID of the point cloud (e.g. `sensors/lidar_detection_3/`), so that
 * every sensor keeps its own settings, whatever the order of the sensors in a message. The point clouds of a live
 * stream are stored under the stream's producer (`sensors/<producer>/lidar_detection_3/`, percent-encoded), so that
 * sensor models with the same sensor ID keep their own settings. Missing or invalid values get
 * the defaults of visualization::DefaultStyle(); a channel the kind does not offer gives its default channel.
 *
 * @param settings The settings to read.
 * @param id The point cloud.
 * @return The style.
 */
visualization::PointCloudStyle LoadPointCloudStyle(const QSettings& settings, const visualization::PointCloudId& id);

/**
 * @brief Writes the style of a sensor's point cloud; auto bounds of the value ranges are removed.
 * @param settings The settings to write.
 * @param id The point cloud.
 * @param style The style.
 */
void SavePointCloudStyle(QSettings& settings, const visualization::PointCloudId& id, const visualization::PointCloudStyle& style);

/**
 * @brief Reads the styles of the detected moving and stationary objects, stored under
 * `detected_objects/moving/` and `detected_objects/stationary/`; missing or invalid values get the defaults of
 * visualization::DefaultDetectedObjectStyle().
 * @param settings The settings to read.
 * @return The options.
 */
visualization::DetectedObjectOptions LoadDetectedObjectOptions(const QSettings& settings);

/**
 * @brief Writes the styles of the detected moving and stationary objects.
 * @param settings The settings to write.
 * @param options The options.
 */
void SaveDetectedObjectOptions(QSettings& settings, const visualization::DetectedObjectOptions& options);

/**
 * @brief Converts a color of the render options to a Qt color.
 * @param color RGB, 0 to 1.
 * @return The opaque color.
 */
QColor ToQColor(const glm::vec3& color);

/**
 * @brief Converts a Qt color to a color of the render options.
 * @param color The color; alpha is ignored.
 * @return RGB, 0 to 1.
 */
glm::vec3 FromQColor(const QColor& color);

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_SETTINGS_STORE_H_
