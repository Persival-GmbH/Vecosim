// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_VISUALIZING_ELEMENTS_PANEL_H_
#define VECOSIM_GUI_VISUALIZING_ELEMENTS_PANEL_H_

#include <QWidget>

#include "visualization/scene_visibility.h"

class QCheckBox;

namespace vecosim::gui {

/**
 * @brief "Ground truth" section of the left viewport menu: which ground truth elements the
 * 3D view shows.
 *
 * Check boxes, in this order: "Stationary environment", "Lanes", "Lane boundaries", "Stationary objects", "Moving
 * Objects", "Environmental effects", "Coordinate systems" and "Short information". "Short information" is only enabled while "Moving objects"
 * is checked, since it labels the moving objects. The bounding boxes are switched in the lighting section instead.
 */
class VisualizingElementsPanel : public QWidget {
    Q_OBJECT

   public:
    /**
     * @brief Creates the panel with the default options.
     * @param parent Optional Qt parent.
     */
    explicit VisualizingElementsPanel(QWidget* parent = nullptr);

    /// @return The options currently shown; SceneVisibility::bounding_boxes is always false (not part of this panel).
    [[nodiscard]] visualization::SceneVisibility Options() const;

    /**
     * @brief Shows options without emitting OptionsChanged().
     * @param options The options; SceneVisibility::bounding_boxes is ignored.
     */
    void SetOptions(const visualization::SceneVisibility& options);

   signals:
    /**
     * @brief Emitted when the user changes an option.
     * @param options The new options, see Options().
     */
    void OptionsChanged(const vecosim::visualization::SceneVisibility& options);

   private:
    void UpdateEnabledState();
    void EmitOptions();

    QCheckBox* stationary_environment_;
    QCheckBox* lanes_;
    QCheckBox* lane_boundaries_;
    QCheckBox* stationary_objects_;
    QCheckBox* moving_objects_;
    QCheckBox* environmental_effects_;
    QCheckBox* coordinate_systems_;
    QCheckBox* short_information_;
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_VISUALIZING_ELEMENTS_PANEL_H_
