// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "data/data_model.h"

#include <utility>

namespace vecosim::data {

FrameSet SingleStreamFrameSet(const Frame& frame) {
    FrameSet frame_set;
    if (frame.data) {
        constexpr StreamId kStream = 1;
        frame_set.ground_truth_stream = kStream;
        frame_set.ground_truth = frame;
        frame_set.streams.push_back(StreamFrame {StreamInfo {kStream, {}, osi::OsiMessageType::kSensorData, {}, true}, frame, 0});
    }
    return frame_set;
}

StreamId DataModel::AddStream(std::string name, const osi::OsiMessageType type, std::string producer) {
    const StreamId id = next_id_++;
    StreamState state;
    state.info = StreamInfo {id, std::move(name), type, std::move(producer), true};
    streams_.emplace(id, std::move(state));
    if (!ground_truth_source_) {
        ground_truth_source_ = id;
    }
    return id;
}

void DataModel::RemoveStream(const StreamId id) {
    streams_.erase(id);
    if (ground_truth_source_ == id) {
        ground_truth_source_ = streams_.empty() ? std::nullopt : std::optional<StreamId>(streams_.begin()->first);
    }
}

void DataModel::Clear() {
    streams_.clear();
    ground_truth_source_.reset();
}

void DataModel::SetCurrentFrame(const StreamId id, Frame frame) {
    const auto it = streams_.find(id);
    if (it != streams_.end()) {
        it->second.current_frame = std::move(frame);
        it->second.waiting.clear();
    }
}

bool DataModel::AddFrame(const StreamId id, Frame frame) {
    const auto it = streams_.find(id);
    if (it == streams_.end()) {
        return false;
    }
    StreamState& state = it->second;
    if (ground_truth_source_ == id) {
        const std::int64_t time = frame.time;
        state.waiting.clear();
        state.current_frame = std::move(frame);
        AdvanceAllTo(time);
        return true;
    }
    const Frame* ground_truth = ground_truth_source_ ? CurrentFrame(*ground_truth_source_) : nullptr;
    if (ground_truth != nullptr && frame.time <= ground_truth->time) {
        state.waiting.clear();
        state.current_frame = std::move(frame);
        return false;
    }
    state.waiting.push_back(std::move(frame));
    while (state.waiting.size() > kMaximumWaitingFrames) {
        state.waiting.pop_front();
    }
    return false;
}

const Frame* DataModel::CurrentFrame(const StreamId id) const {
    const auto it = streams_.find(id);
    if (it == streams_.end()) {
        return nullptr;
    }
    const std::optional<Frame>& frame = it->second.current_frame;
    return frame.has_value() ? &*frame : nullptr;
}

std::vector<StreamInfo> DataModel::Streams() const {
    std::vector<StreamInfo> streams;
    streams.reserve(streams_.size());
    for (const auto& [id, state] : streams_) {
        streams.push_back(state.info);
    }
    return streams;
}

std::optional<StreamId> DataModel::GroundTruthSource() const { return ground_truth_source_; }

bool DataModel::SetGroundTruthSource(const StreamId id) {
    const auto it = streams_.find(id);
    if (it == streams_.end()) {
        return false;
    }
    ground_truth_source_ = id;
    StreamState& state = it->second;
    if (!state.waiting.empty()) {
        state.current_frame = std::move(state.waiting.back());
        state.waiting.clear();
    }
    if (state.current_frame) {
        AdvanceAllTo(state.current_frame->time);
    }
    return true;
}

void DataModel::SetStreamVisible(const StreamId id, const bool visible) {
    const auto it = streams_.find(id);
    if (it != streams_.end()) {
        it->second.info.visible = visible;
    }
}

std::optional<std::int64_t> DataModel::Age(const StreamId id) const {
    const Frame* ground_truth = ground_truth_source_ ? CurrentFrame(*ground_truth_source_) : nullptr;
    const Frame* frame = CurrentFrame(id);
    if (ground_truth == nullptr || frame == nullptr) {
        return std::nullopt;
    }
    return ground_truth->time - frame->time;
}

FrameSet DataModel::Snapshot() const {
    FrameSet frame_set;
    frame_set.ground_truth_stream = ground_truth_source_;
    if (!ground_truth_source_) {
        return frame_set;
    }
    const auto ground_truth = streams_.find(*ground_truth_source_);
    if (ground_truth == streams_.end()) {
        return frame_set;
    }
    const std::optional<Frame>& current = ground_truth->second.current_frame;
    if (!current.has_value()) {
        return frame_set;
    }
    const Frame& ground_truth_frame = *current;
    frame_set.ground_truth = ground_truth_frame;
    frame_set.ground_truth_visible = ground_truth->second.info.visible;
    if (ground_truth->second.info.visible) {
        frame_set.streams.push_back(StreamFrame {ground_truth->second.info, ground_truth_frame, 0});
    }
    for (const auto& [id, state] : streams_) {
        if (id == *ground_truth_source_ || !state.info.visible || !state.current_frame) {
            continue;
        }
        frame_set.streams.push_back(StreamFrame {state.info, *state.current_frame, ground_truth_frame.time - state.current_frame->time});
    }
    return frame_set;
}

void DataModel::AdvanceTo(StreamState& state, const std::int64_t time) {
    while (!state.waiting.empty() && state.waiting.front().time <= time) {
        state.current_frame = std::move(state.waiting.front());
        state.waiting.pop_front();
    }
}

void DataModel::AdvanceAllTo(const std::int64_t time) {
    for (auto& [id, state] : streams_) {
        if (id != ground_truth_source_) {
            AdvanceTo(state, time);
        }
    }
}

}  // namespace vecosim::data
