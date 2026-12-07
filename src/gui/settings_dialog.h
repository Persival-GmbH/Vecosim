// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_SETTINGS_DIALOG_H_
#define VECOSIM_GUI_SETTINGS_DIALOG_H_

#include <functional>

#include <QColor>
#include <QDialog>

#include "visualization/render_options.h"
#include "visualization/warning_options.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QPushButton;

namespace vecosim::gui {

/**
 * @brief The settings window: application settings grouped into pages, chosen in a sidebar.
 *
 * Changes take effect immediately (OptionsChanged(), WarningOptionsChanged()); there is nothing to confirm. The
 * "Visualization" page holds the light color and intensity, the background color, the sky, anti-aliasing and the
 * shadow quality. The "Warnings" page switches warnings on and off: those about OpenMATERIAL 3D files and the
 * notice about missing or corrupted OpenMATERIAL 3D materials, with "Enable all" and "Disable all".
 */
class SettingsDialog : public QDialog {
    Q_OBJECT

   public:
    /// Asks the user for a color, e.g. with QColorDialog; returns an invalid color if the user cancels.
    using ColorPicker = std::function<QColor(const QColor& initial, QWidget* parent, const QString& title)>;

    /**
     * @brief Creates the window.
     * @param options The settings shown.
     * @param warnings The warnings shown as enabled.
     * @param max_samples Most anti-aliasing samples per pixel the GPU supports.
     * @param parent Optional Qt parent.
     */
    SettingsDialog(const visualization::RenderOptions& options, const visualization::WarningOptions& warnings, int max_samples, QWidget* parent = nullptr);

    /// @return The settings currently shown.
    [[nodiscard]] visualization::RenderOptions Options() const;

    /// @return The warnings currently shown as enabled.
    [[nodiscard]] visualization::WarningOptions Warnings() const;

    /**
     * @brief Replaces the color dialog, e.g. in tests.
     * @param picker The function asked for colors.
     */
    void SetColorPicker(ColorPicker picker);

   signals:
    /**
     * @brief Emitted when the user changes a setting.
     * @param options The new settings.
     */
    void OptionsChanged(const vecosim::visualization::RenderOptions& options);

    /**
     * @brief Emitted when the user switches a warning on or off.
     * @param warnings The new warning options.
     */
    void WarningOptionsChanged(const vecosim::visualization::WarningOptions& warnings);

   private:
    QWidget* CreateVisualizationPage();
    QWidget* CreateWarningsPage();
    QCheckBox* WarningCheckBox(const QString& label, bool checked);
    void SetAllWarnings(bool enabled);
    void ChooseColor(glm::vec3& color, QPushButton* button);
    void EmitOptions();

    visualization::RenderOptions options_;
    ColorPicker color_picker_;
    QPushButton* light_color_;
    QDoubleSpinBox* light_intensity_;
    QPushButton* background_color_;
    QComboBox* sky_;
    QComboBox* anti_aliasing_;
    QComboBox* shadows_;
    QCheckBox* invalid_asset_files_;
    QCheckBox* invalid_material_mapping_files_;
    QCheckBox* invalid_material_files_;
    QCheckBox* missing_open_material_;
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_SETTINGS_DIALOG_H_
