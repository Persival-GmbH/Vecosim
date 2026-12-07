// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_STREAMS_PANEL_H_
#define VECOSIM_GUI_STREAMS_PANEL_H_

#include <cstdint>
#include <map>
#include <optional>
#include <vector>

#include <QString>
#include <QWidget>

#include "data/data_model.h"

class QCheckBox;
class QComboBox;
class QLabel;

namespace vecosim::gui {

class CollapsibleSection;

/**
 * @brief The "Streams" section at the top of the left menu.
 *
 * A form like the other sections of the left menu: "Ground truth:" with a combo box that chooses the ground-truth
 * source, and "Show:" with one row per stream of a live run: a check box with the stream's name (elided if
 * long) that shows or hides the stream, and the age of its current frame relative to the ground truth ("+40 ms", or
 * "no data yet"). Hiding a stream hides its sensor output; hiding the ground-truth source hides the 3D scene of its
 * ground truth as well, while it stays the ground-truth source, so the other streams' sensors stay on its host vehicle
 * (data::FrameSet::ground_truth_visible). The section is hidden with fewer than two streams, so traces and TCP
 * connections look as before.
 */
class StreamsPanel : public QWidget {
    Q_OBJECT

   public:
    /**
     * @brief Creates the empty, hidden panel.
     * @param parent Optional Qt parent.
     */
    explicit StreamsPanel(QWidget* parent = nullptr);

    /**
     * @brief Lists the streams, replacing the previous ones; shows the panel if there are at least two. Emits nothing.
     * @param streams The streams in the order they were added.
     * @param ground_truth The ground-truth source.
     */
    void SetStreams(const std::vector<data::StreamInfo>& streams, std::optional<data::StreamId> ground_truth);

    /// @brief Removes all rows and hides the panel.
    void Clear();

    /**
     * @brief Shows the age of every listed stream's current frame.
     * @param ages Age in nanoseconds per stream; a missing entry or no value shows "no data yet".
     */
    void SetAges(const std::map<data::StreamId, std::optional<std::int64_t>>& ages);

    /**
     * @param age Age in nanoseconds, or no value.
     * @return The text of the age column: "+40 ms", "-20 ms" (behind the ground truth after a switch), "no data yet".
     */
    static QString AgeText(std::optional<std::int64_t> age);

    /// @return The number of listed streams.
    [[nodiscard]] int StreamCount() const { return static_cast<int>(rows_.size()); }

    /// @return The ground-truth source chosen in the combo box; no value without streams.
    [[nodiscard]] std::optional<data::StreamId> ChosenGroundTruth() const;

    /**
     * @brief Chooses the ground-truth source as the user does in the combo box: emits GroundTruthChosen() if it changes.
     * @param id A listed stream; others are ignored.
     */
    void ChooseGroundTruth(data::StreamId id);

    /// @return The ground-truth combo box; nullptr without streams.
    [[nodiscard]] QComboBox* GroundTruthBox() const { return ground_truth_box_; }

    /// @return The visibility check box of a stream, or nullptr if it is not listed.
    [[nodiscard]] QCheckBox* VisibilityBox(data::StreamId id) const;

    /// @return The age label of a stream, or nullptr if it is not listed.
    [[nodiscard]] QLabel* AgeLabel(data::StreamId id) const;

   signals:
    /**
     * @brief Emitted when the user chooses another ground-truth source.
     * @param id The stream.
     */
    void GroundTruthChosen(vecosim::data::StreamId id);

    /**
     * @brief Emitted when the user shows or hides the sensor output of a stream.
     * @param id The stream.
     * @param visible True to show it.
     */
    void VisibilityChanged(vecosim::data::StreamId id, bool visible);

   private:
    struct Row {
        QCheckBox* visible = nullptr;
        QLabel* age = nullptr;
    };

    CollapsibleSection* section_;
    QWidget* rows_widget_ = nullptr;         ///< Holds the form; replaced by SetStreams().
    QComboBox* ground_truth_box_ = nullptr;  ///< Owned by rows_widget_.
    std::map<data::StreamId, Row> rows_;
};

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_STREAMS_PANEL_H_
