// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_DATA_DATA_MODEL_H_
#define VECOSIM_DATA_DATA_MODEL_H_

#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "osi_sensordata.pb.h"

#include "osi/osi_message_type.h"

namespace vecosim::data {

/// Identifier of an input stream.
using StreamId = std::uint32_t;

/**
 * @brief Description of an input stream (a trace, a TCP connection or a visualizer input).
 */
struct StreamInfo {
    StreamId id = 0;                                              ///< Identifier, unique within the model.
    std::string name;                                             ///< Display name, e.g. the trace file name or the producer.
    osi::OsiMessageType type = osi::OsiMessageType::kSensorData;  ///< Original message type.

    /// The producing node and port of a visualizer input in a live run, e.g. `sensor.OSMPSensorDataOut`; empty for a
    /// trace or a TCP connection. Identifies the stream's point clouds and cameras and their saved styles.
    std::string producer;

    bool visible = true;  ///< Whether the stream's sensor output is drawn; the ground truth is always drawn.
};

/**
 * @brief One frame of a stream: a normalized OSI message and its position on the timeline.
 */
struct Frame {
    std::size_t index = 0;                         ///< Frame index within the stream.
    std::int64_t time = 0;                         ///< Time relative to the start of the stream, in nanoseconds.
    std::shared_ptr<const osi3::SensorData> data;  ///< The normalized message; shared, immutable.
};

/**
 * @brief The current frame of one stream within a frame set.
 */
struct StreamFrame {
    StreamInfo stream;  ///< The stream.
    Frame frame;        ///< Its current frame.

    /// Time of the ground-truth frame minus the time of this frame, in nanoseconds; 0 for the ground-truth
    /// source itself. Negative only right after the ground-truth source was switched to a stream that is behind.
    std::int64_t age = 0;
};

/**
 * @brief What the view shows at one moment: the ground truth of the ground-truth source and the
 * sensor output of every visible stream.
 */
struct FrameSet {
    std::optional<StreamId> ground_truth_stream;  ///< The ground-truth source; no value without streams.

    /// The current frame of the ground-truth source, whose ground truth is the 3D scene and whose host vehicle carries
    /// every sensor; no value before its first frame.
    std::optional<Frame> ground_truth;

    /// Whether the ground-truth source's stream is shown: if not, the 3D scene of its ground truth is not drawn, but the
    /// sensors of the other streams stay placed on its host vehicle.
    bool ground_truth_visible = true;

    /// The current frame of every visible stream that has one, the ground-truth source first, then in the order the
    /// streams were added; empty before the ground-truth source's first frame.
    std::vector<StreamFrame> streams;
};

/**
 * @brief The frame set of a single stream that is its own ground-truth source, as a trace or a TCP connection shows it.
 * @param frame The frame; without message, the frame set is empty.
 * @return The frame set with the stream (ID 1, no producer, visible) as ground-truth source.
 */
FrameSet SingleStreamFrameSet(const Frame& frame);

/**
 * @brief Multi-stream data model of the visualization.
 *
 * Holds the current frame of every input stream. One stream is the ground-truth source of the 3D scene; by
 * default the first stream added. A trace or a TCP connection is a model with a single stream whose frames are set
 * with SetCurrentFrame(). A live run adds the received messages with AddFrame(), which keeps the streams in step with
 * the ground-truth source: the current frame of every other stream is its newest frame at or before the
 * time of the ground-truth source's current frame; newer ones wait for the next frame of the ground-truth source.
 * Used from the GUI thread only.
 */
class DataModel {
   public:
    /// Most frames a stream keeps waiting for the next frame of the ground-truth source; older ones are dropped.
    static constexpr std::size_t kMaximumWaitingFrames = 64;

    /**
     * @brief Adds a stream; it is visible.
     * @param name Display name.
     * @param type Original message type.
     * @param producer The producing node and port of a live stream; empty for a trace or a TCP connection.
     * @return Identifier of the new stream.
     */
    StreamId AddStream(std::string name, osi::OsiMessageType type, std::string producer = {});

    /**
     * @brief Removes a stream and its frame. If it was the ground-truth source, the first remaining stream becomes
     * the ground-truth source.
     * @param id The stream.
     */
    void RemoveStream(StreamId id);

    /// @brief Removes all streams.
    void Clear();

    /**
     * @brief Sets the current frame of a stream, regardless of the ground-truth source's time (traces, TCP).
     * @param id The stream; ignored if unknown.
     * @param frame The frame.
     */
    void SetCurrentFrame(StreamId id, Frame frame);

    /**
     * @brief Adds a received frame of a live stream; frames of one stream come in time order.
     *
     * A frame of the ground-truth source becomes its current frame, and every other stream advances to its newest
     * frame at or before that time. A frame of another stream becomes current if it is not newer than the ground-truth
     * source's current frame; otherwise it waits (at most kMaximumWaitingFrames per stream).
     *
     * @param id The stream; ignored if unknown.
     * @param frame The frame; its time is the simulation time.
     * @return True if the ground-truth source got a new frame, i.e. a new frame set is complete.
     */
    bool AddFrame(StreamId id, Frame frame);

    /**
     * @param id The stream.
     * @return The current frame of the stream, or nullptr if the stream is unknown or has no frame yet.
     */
    [[nodiscard]] const Frame* CurrentFrame(StreamId id) const;

    /// @return All streams in the order they were added.
    [[nodiscard]] std::vector<StreamInfo> Streams() const;

    /// @return The ground-truth source of the 3D scene, or no value if there is no stream.
    [[nodiscard]] std::optional<StreamId> GroundTruthSource() const;

    /**
     * @brief Makes a stream the ground-truth source. Its newest frame, also a waiting one, becomes current,
     * and the other streams advance to it.
     * @param id The stream.
     * @return False if the stream is unknown; nothing changes then.
     */
    bool SetGroundTruthSource(StreamId id);

    /**
     * @brief Shows or hides the sensor output of a stream.
     * @param id The stream; ignored if unknown.
     * @param visible True to show it.
     */
    void SetStreamVisible(StreamId id, bool visible);

    /**
     * @param id A stream.
     * @return Time of the ground-truth source's current frame minus the time of the stream's current frame, in
     * nanoseconds; no value if either has no frame or the stream is unknown.
     */
    [[nodiscard]] std::optional<std::int64_t> Age(StreamId id) const;

    /// @return The frame set to show now.
    [[nodiscard]] FrameSet Snapshot() const;

   private:
    struct StreamState {
        StreamInfo info;
        std::optional<Frame> current_frame;
        std::deque<Frame> waiting;  ///< Frames newer than the ground-truth source's current frame, oldest first.
    };

    static void AdvanceTo(StreamState& state, std::int64_t time);
    void AdvanceAllTo(std::int64_t time);

    StreamId next_id_ = 1;
    std::map<StreamId, StreamState> streams_;
    std::optional<StreamId> ground_truth_source_;
};

}  // namespace vecosim::data

#endif  // VECOSIM_DATA_DATA_MODEL_H_
