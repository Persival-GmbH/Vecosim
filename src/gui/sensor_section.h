// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_SENSOR_SECTION_H_
#define VECOSIM_GUI_SENSOR_SECTION_H_

#include <QColor>

#include "gui/collapsible_section.h"
#include "visualization/point_cloud_style.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;

namespace vecosim::gui {

/**
 * @brief The collapsible section of one sensor's detections or reflections in the left menu.
 *
 * Titled e.g. "Lidar detection 3"; its rows:
 * - "Enable:" "Show detections" / "Show reflections";
 * - "Color channel:" the channels of the kind (visualization::ChannelsOf());
 * - "Color:" "Set Color", which opens the color dialog; only for Sensor ID;
 * - "Value range:" minimum "-" maximum of the channel, empty for "auto"; hidden for Sensor ID and Object ID. A minimum
 *   above the set maximum moves the maximum along, and vice versa;
 * - "Size:" the point size in pixels, 0.1 to 100;
 * - "Shape:" Circle, Ring, Rose, Square or Star.
 *
 * Every change is applied at once (StyleChanged()).
 */
class SensorSection : public CollapsibleSection {
    Q_OBJECT

   public:
    /**
     * @brief Creates the collapsed section.
     * @param id The point cloud.
     * @param style Its style.
     * @param parent Optional Qt parent.
     */
    SensorSection(const visualization::PointCloudId& id, const visualization::PointCloudStyle& style, QWidget* parent = nullptr);

    /// @return The point cloud of the section.
    [[nodiscard]] const visualization::PointCloudId& Id() const { return id_; }

    /// @return The style shown.
    [[nodiscard]] const visualization::PointCloudStyle& Style() const { return style_; }

    /**
     * @brief Shows a style without emitting StyleChanged().
     * @param style The style; a channel the kind does not offer is replaced by its default channel.
     */
    void SetStyle(const visualization::PointCloudStyle& style);

    /**
     * @brief Sets the solid color, as choosing it in the color dialog of "Set Color" does.
     * @param color The color; an invalid color (a canceled dialog) changes nothing.
     */
    void SetSolidColor(const QColor& color);

   signals:
    /**
     * @brief Emitted when the user changes the style.
     * @param id The point cloud.
     * @param style The new style.
     */
    void StyleChanged(const vecosim::visualization::PointCloudId& id, const vecosim::visualization::PointCloudStyle& style);

   private:
    void ShowStyle();
    void UpdateRows();
    void ApplyRange(bool minimum_edited);
    void ChooseColor();
    void EmitStyle();

    visualization::PointCloudId id_;
    visualization::PointCloudStyle style_;
    QCheckBox* visible_;
    QComboBox* channel_;
    QLabel* color_label_;
    QPushButton* color_button_;
    QLabel* range_label_;
    QWidget* range_field_;  ///< Holds the minimum, the dash and the maximum in the field column.
    QLineEdit* range_minimum_;
    QLabel* range_dash_;
    QLineEdit* range_maximum_;
    QDoubleSpinBox* size_;
    QComboBox* shape_;
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_SENSOR_SECTION_H_
