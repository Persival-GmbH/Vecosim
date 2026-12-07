// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_DETECTED_OBJECT_SECTION_H_
#define VECOSIM_GUI_DETECTED_OBJECT_SECTION_H_

#include <QColor>

#include "gui/collapsible_section.h"
#include "visualization/detected_object_style.h"

class QCheckBox;
class QPushButton;

namespace vecosim::gui {

/**
 * @brief The collapsible section of one kind of detected objects in the left menu.
 *
 * Titled "Detected moving objects" or "Detected stationary objects"; its rows:
 * - "Enable:" "Show detected objects";
 * - "Color:" "Set Color", which opens the color dialog.
 *
 * Every change is applied at once (StyleChanged()).
 */
class DetectedObjectSection : public CollapsibleSection {
    Q_OBJECT

   public:
    /**
     * @brief Creates the collapsed section.
     * @param kind The kind of detected objects.
     * @param style Its style.
     * @param parent Optional Qt parent.
     */
    DetectedObjectSection(visualization::DetectedObjectKind kind, const visualization::DetectedObjectStyle& style, QWidget* parent = nullptr);

    /// @return The kind of detected objects of the section.
    [[nodiscard]] visualization::DetectedObjectKind Kind() const { return kind_; }

    /// @return The style shown.
    [[nodiscard]] const visualization::DetectedObjectStyle& Style() const { return style_; }

    /**
     * @brief Shows a style without emitting StyleChanged().
     * @param style The style.
     */
    void SetStyle(const visualization::DetectedObjectStyle& style);

    /**
     * @brief Sets the color, as choosing it in the color dialog of "Set Color" does.
     * @param color The color; an invalid color (a canceled dialog) changes nothing.
     */
    void SetColor(const QColor& color);

   signals:
    /**
     * @brief Emitted when the user changes the style.
     * @param kind The kind of detected objects.
     * @param style The new style.
     */
    void StyleChanged(vecosim::visualization::DetectedObjectKind kind, const vecosim::visualization::DetectedObjectStyle& style);

   private:
    void ChooseColor();

    visualization::DetectedObjectKind kind_;
    visualization::DetectedObjectStyle style_;
    QCheckBox* visible_;
    QPushButton* color_button_;
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_DETECTED_OBJECT_SECTION_H_
