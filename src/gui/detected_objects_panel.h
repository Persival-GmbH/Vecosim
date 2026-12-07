// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_DETECTED_OBJECTS_PANEL_H_
#define VECOSIM_GUI_DETECTED_OBJECTS_PANEL_H_

#include <QWidget>

#include "visualization/detected_object_style.h"

namespace vecosim::gui {

class DetectedObjectSection;

/**
 * @brief The detected object sections of the left menu: "Detected moving objects" and "Detected stationary objects".
 *
 * A section is shown once a frame contains detected objects of its kind (ShowDetectedObjects()) and stays shown for the
 * trace or stream, so that its settings stay at hand; Reset() hides both for a new trace or stream. The moving section
 * comes first. The styles are kept across traces.
 */
class DetectedObjectsPanel : public QWidget {
    Q_OBJECT

   public:
    /**
     * @brief Creates the panel with both sections hidden and the default styles.
     * @param parent Optional Qt parent.
     */
    explicit DetectedObjectsPanel(QWidget* parent = nullptr);

    /// @brief Hides both sections, e.g. when another trace or stream is opened.
    void Reset();

    /**
     * @brief Shows the sections of the kinds a frame contains; sections already shown stay.
     * @param kinds The kinds of detected objects of the frame (e.g. visualization::DetectedObjectKindsOf()).
     */
    void ShowDetectedObjects(const visualization::DetectedObjectKinds& kinds);

    /// @return The styles of both sections.
    [[nodiscard]] visualization::DetectedObjectOptions Options() const;

    /**
     * @brief Shows styles without emitting OptionsChanged(), e.g. the saved ones.
     * @param options The styles.
     */
    void SetOptions(const visualization::DetectedObjectOptions& options);

    /**
     * @param kind The kind of detected objects.
     * @return Its section.
     */
    [[nodiscard]] DetectedObjectSection* Section(visualization::DetectedObjectKind kind) const;

   signals:
    /**
     * @brief Emitted when the user changes a style.
     * @param options The styles of both sections.
     */
    void OptionsChanged(const vecosim::visualization::DetectedObjectOptions& options);

   private:
    DetectedObjectSection* moving_;
    DetectedObjectSection* stationary_;
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_DETECTED_OBJECTS_PANEL_H_
