// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_SENSORS_PANEL_H_
#define VECOSIM_GUI_SENSORS_PANEL_H_

#include <functional>
#include <map>
#include <string>
#include <vector>

#include <QWidget>

#include "visualization/point_cloud_style.h"

class QVBoxLayout;

namespace vecosim::gui {

class CollapsibleSection;
class SensorSection;

/**
 * @brief The sensor sections of the left menu: one collapsible SensorSection per sensor point cloud.
 *
 * The sections are listed lidar detections, radar detections, lidar reflections, radar reflections, each by sensor ID.
 * The sensors of a live stream are grouped under one collapsible header per stream, titled with the stream's producer
 * ; those of a trace or TCP connection (no stream name) are listed without header.
 * ShowSensors() is called for every shown frame: sensors that appear later in a trace or stream get their section then
 * (reflections once they arrive); sensors that no longer appear keep theirs, so that their settings stay at hand. Reset()
 * empties the list for a new trace or stream. A new section gets its style from the style provider, e.g. the settings.
 *
 * While a SensorData trace or stream is shown that has no sensor output at all (no camera, lidar or radar data and no
 * detected objects), the message "Neither camera, lidar nor radar available." is shown instead.
 */
class SensorsPanel : public QWidget {
    Q_OBJECT

   public:
    /// Gives the style a new section starts with.
    using StyleProvider = std::function<visualization::PointCloudStyle(const visualization::PointCloudId&)>;

    /**
     * @brief Creates the empty panel; new sections start with visualization::DefaultStyle().
     * @param parent Optional Qt parent.
     */
    explicit SensorsPanel(QWidget* parent = nullptr);

    /**
     * @brief Sets where new sections take their style from.
     * @param provider The provider; empty for visualization::DefaultStyle().
     */
    void SetStyleProvider(StyleProvider provider);

    /**
     * @brief Removes all sections, e.g. when another trace or stream is opened.
     * @param sensor_data_expected True for a SensorData trace or stream: the message about missing sensors is shown if
     *   its first frame has none.
     */
    void Reset(bool sensor_data_expected);

    /**
     * @brief Adds the sections of sensors not listed yet; emits StylesChanged() if any was added.
     * @param ids The point clouds of the frame (visualization::PointCloudIdsOf()).
     * @param has_other_sensor_output True if the frame has sensor output without a point cloud, i.e. camera sensor views
     * or detected objects; it hides the message like a sensor section does.
     */
    void ShowSensors(const std::vector<visualization::PointCloudId>& ids, bool has_other_sensor_output);

    /// @return The style of every section.
    [[nodiscard]] std::map<visualization::PointCloudId, visualization::PointCloudStyle> Styles() const;

    /// @return The sections, in the order they are listed.
    [[nodiscard]] std::vector<SensorSection*> Sections() const;

    /// @return The headers of the live streams' groups, in the order they are listed.
    [[nodiscard]] std::vector<CollapsibleSection*> StreamGroups() const;

    /// @return True while the message about missing sensors is shown.
    [[nodiscard]] bool IsNoSensorMessageShown() const;

   signals:
    /// Emitted when sections were added or removed (Reset()); Styles() has the styles of all sections.
    void StylesChanged();

    /**
     * @brief Emitted when the user changes the style of a section.
     * @param id The point cloud.
     * @param style The new style.
     */
    void StyleChanged(const vecosim::visualization::PointCloudId& id, const vecosim::visualization::PointCloudStyle& style);

   private:
    void UpdateMessage();
    [[nodiscard]] CollapsibleSection* GroupFor(const std::string& stream);

    StyleProvider style_provider_;
    QVBoxLayout* sections_layout_;
    QWidget* no_sensor_message_;
    std::map<visualization::PointCloudId, SensorSection*> sections_;
    std::map<std::string, CollapsibleSection*> groups_;  ///< Per live stream.
    bool sensor_data_expected_ = false;
    bool frame_seen_ = false;
    bool other_sensor_output_seen_ = false;
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_SENSORS_PANEL_H_
