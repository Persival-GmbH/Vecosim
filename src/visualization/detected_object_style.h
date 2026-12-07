// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_VISUALIZATION_DETECTED_OBJECT_STYLE_H_
#define VECOSIM_VISUALIZATION_DETECTED_OBJECT_STYLE_H_

#include <cstdint>
#include <string>

#include <glm/glm.hpp>

#include "scene/scene_style.h"

namespace vecosim::visualization {

/// The two lists of detected objects of a SensorData message.
enum class DetectedObjectKind : std::uint8_t {
    kMoving,      ///< `SensorData.moving_object[]`.
    kStationary,  ///< `SensorData.stationary_object[]`.
};

/**
 * @brief Which kinds of detected objects a message contains, for the sections of the left menu.
 */
struct DetectedObjectKinds {
    bool moving = false;      ///< The message has detected moving objects.
    bool stationary = false;  ///< The message has detected stationary objects.
};

/**
 * @brief How the detected objects of one kind are drawn, as chosen in their section of the left menu.
 */
struct DetectedObjectStyle {
    bool visible = true;  ///< "Show detected objects".
    /// Display color (RGB, 0 to 1) of the fill, drawn with scene::SceneStyle::kDetectedObjectOpacity; the default of each
    /// kind is given by DefaultDetectedObjectStyle().
    glm::vec3 color {scene::SceneStyle::kDetectedMovingObject};

    /// Equality, e.g. to skip redundant updates.
    bool operator==(const DetectedObjectStyle& other) const { return visible == other.visible && color == other.color; }

    /// Inequality.
    bool operator!=(const DetectedObjectStyle& other) const { return !(*this == other); }
};

/**
 * @param kind The kind.
 * @return The style a kind starts with: shown, in its color of scene::SceneStyle.
 */
inline DetectedObjectStyle DefaultDetectedObjectStyle(const DetectedObjectKind kind) {
    return DetectedObjectStyle {true, kind == DetectedObjectKind::kMoving ? scene::SceneStyle::kDetectedMovingObject : scene::SceneStyle::kDetectedStationaryObject};
}

/**
 * @brief The styles of both kinds of detected objects. OpenGL- and Qt-free, so the Qt layer can use it.
 */
struct DetectedObjectOptions {
    DetectedObjectStyle moving = DefaultDetectedObjectStyle(DetectedObjectKind::kMoving);          ///< Detected moving objects.
    DetectedObjectStyle stationary = DefaultDetectedObjectStyle(DetectedObjectKind::kStationary);  ///< Detected stationary objects.

    /**
     * @param kind The kind.
     * @return The style of the kind.
     */
    [[nodiscard]] const DetectedObjectStyle& Of(const DetectedObjectKind kind) const { return kind == DetectedObjectKind::kMoving ? moving : stationary; }

    /// @copydoc Of(DetectedObjectKind) const
    DetectedObjectStyle& Of(const DetectedObjectKind kind) { return kind == DetectedObjectKind::kMoving ? moving : stationary; }

    /// Equality, e.g. to skip redundant updates.
    bool operator==(const DetectedObjectOptions& other) const { return moving == other.moving && stationary == other.stationary; }

    /// Inequality.
    bool operator!=(const DetectedObjectOptions& other) const { return !(*this == other); }
};

/**
 * @param kind The kind.
 * @return Title of the section of the kind in the left menu: "Detected moving objects" or "Detected stationary objects".
 */
inline std::string DetectedObjectTitle(const DetectedObjectKind kind) { return kind == DetectedObjectKind::kMoving ? "Detected moving objects" : "Detected stationary objects"; }

}  // namespace vecosim::visualization

#endif  // VECOSIM_VISUALIZATION_DETECTED_OBJECT_STYLE_H_
