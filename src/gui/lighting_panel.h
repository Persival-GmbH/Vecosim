// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_LIGHTING_PANEL_H_
#define VECOSIM_GUI_LIGHTING_PANEL_H_

#include <QWidget>

#include "visualization/lighting_options.h"

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QLabel;
class QRadioButton;
class QSlider;

namespace vecosim::gui {

/**
 * @brief Lighting section of the left viewport menu.
 *
 * "Lighting:" chooses one light source: "Sky", "Light from view point" or "Directional light"; the elevation and
 * azimuth sliders are shown only for the directional light. "Rendering:" chooses the scene coloring; below it, "Show
 * Occluded Detections" draws the sensor detections and reflections on top of everything, and "Show Bounding
 * Boxes" switches the wireframes of the bounding boxes of the shown objects.
 *
 * The two OpenMATERIAL 3D colorings are only offered while data is shown (a trace, a TCP stream or a live run), whose
 * objects may come with OpenMATERIAL 3D assets (SetOpenMaterialColoringsAvailable()). An OpenMATERIAL 3D choice (e.g. restored from the settings before
 * data is shown) is kept while they are not offered: the choice shows "Default" and the scene is rendered with
 * "Default" (RenderedOptions()), but Options() keeps the choice, so it is saved and selected again once the entries
 * are offered. Choosing another coloring replaces it.
 */
class LightingPanel : public QWidget {
    Q_OBJECT

   public:
    /**
     * @brief Creates the panel with the default options.
     * @param parent Optional Qt parent.
     */
    explicit LightingPanel(QWidget* parent = nullptr);

    /// @return The options chosen, with the chosen coloring even while it is not offered; e.g. to save them.
    [[nodiscard]] visualization::LightingOptions Options() const;

    /// @return The options to render with: Options(), but "Default" for an OpenMATERIAL 3D coloring that is not offered.
    [[nodiscard]] visualization::LightingOptions RenderedOptions() const;

    /**
     * @brief Shows options without emitting OptionsChanged().
     * @param options The options.
     */
    void SetOptions(const visualization::LightingOptions& options);

    /**
     * @brief Offers or removes the OpenMATERIAL 3D colorings ("OpenMATERIAL 3D existence" and "OpenMATERIAL 3D ID").
     *
     * With an OpenMATERIAL 3D coloring chosen, the choice is shown (or shown as "Default") accordingly and
     * OptionsChanged() is emitted, because RenderedOptions() changes; the chosen coloring itself is kept.
     *
     * @param available True to offer them.
     */
    void SetOpenMaterialColoringsAvailable(bool available);

    /// @return True if the OpenMATERIAL 3D colorings are offered.
    [[nodiscard]] bool OpenMaterialColoringsAvailable() const;

    /// @return True if "Show bounding boxes" is checked.
    [[nodiscard]] bool ShowBoundingBoxes() const;

    /**
     * @brief Checks or unchecks "Show bounding boxes" without emitting ShowBoundingBoxesChanged().
     * @param show True to check it.
     */
    void SetShowBoundingBoxes(bool show);

    /// @return True if "Show occluded detections" is checked.
    [[nodiscard]] bool ShowOccludedDetections() const;

    /**
     * @brief Checks or unchecks "Show occluded detections" without emitting ShowOccludedDetectionsChanged().
     * @param show True to check it.
     */
    void SetShowOccludedDetections(bool show);

   signals:
    /**
     * @brief Emitted when the user changes an option.
     * @param options The new options.
     */
    void OptionsChanged(const vecosim::visualization::LightingOptions& options);

    /**
     * @brief Emitted when the user checks or unchecks "Show bounding boxes".
     * @param show True if checked.
     */
    void ShowBoundingBoxesChanged(bool show);

    /**
     * @brief Emitted when the user checks or unchecks "Show occluded detections".
     * @param show True if checked.
     */
    void ShowOccludedDetectionsChanged(bool show);

   private:
    void UpdateSunControls();
    void ShowColoringChoice();
    void EmitOptions();

    QRadioButton* sky_;
    QRadioButton* light_from_view_point_;
    QRadioButton* directional_light_;
    QButtonGroup* light_source_;
    QWidget* sun_controls_;
    QSlider* elevation_slider_;
    QLabel* elevation_display_;
    QSlider* azimuth_slider_;
    QLabel* azimuth_display_;
    QComboBox* scene_coloring_;
    visualization::SceneColoring scene_coloring_choice_ = visualization::SceneColoring::kDefault;  ///< Kept while not offered.
    QCheckBox* show_occluded_detections_;
    QCheckBox* show_bounding_boxes_;
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_LIGHTING_PANEL_H_
