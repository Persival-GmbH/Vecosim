// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "data/data_model.h"

#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

namespace vecosim::data {
namespace {

Frame FrameWithIndex(const std::size_t index) { return Frame {index, 0, std::make_shared<const osi3::SensorData>()}; }

constexpr std::int64_t kMillisecond = 1'000'000;

Frame FrameAt(const std::int64_t milliseconds) { return Frame {0, milliseconds * kMillisecond, std::make_shared<const osi3::SensorData>()}; }

std::vector<StreamId> StreamIds(const FrameSet& frame_set) {
    std::vector<StreamId> ids;
    ids.reserve(frame_set.streams.size());
    for (const auto& stream : frame_set.streams) {
        ids.push_back(stream.stream.id);
    }
    return ids;
}

TEST(DataModelTest, FirstStreamBecomesGroundTruthSource) {
    DataModel model;

    const StreamId first = model.AddStream("lidar.osi", osi::OsiMessageType::kSensorData);
    model.AddStream("radar.osi", osi::OsiMessageType::kSensorData);

    EXPECT_EQ(model.GroundTruthSource(), first);
    ASSERT_EQ(model.Streams().size(), 2U);
    EXPECT_EQ(model.Streams()[0].name, "lidar.osi");
}

TEST(DataModelTest, StoresCurrentFramePerStream) {
    DataModel model;
    const StreamId lidar = model.AddStream("lidar.osi", osi::OsiMessageType::kSensorData);
    const StreamId radar = model.AddStream("radar.osi", osi::OsiMessageType::kSensorData);

    model.SetCurrentFrame(lidar, FrameWithIndex(3));

    ASSERT_NE(model.CurrentFrame(lidar), nullptr);
    EXPECT_EQ(model.CurrentFrame(lidar)->index, 3U);
    EXPECT_EQ(model.CurrentFrame(radar), nullptr);
}

TEST(DataModelTest, IgnoresFramesOfUnknownStreams) {
    DataModel model;

    model.SetCurrentFrame(42, FrameWithIndex(0));

    EXPECT_EQ(model.CurrentFrame(42), nullptr);
}

TEST(DataModelTest, ReassignsGroundTruthSourceWhenItIsRemoved) {
    DataModel model;
    const StreamId first = model.AddStream("a.osi", osi::OsiMessageType::kGroundTruth);
    const StreamId second = model.AddStream("b.osi", osi::OsiMessageType::kSensorView);

    model.RemoveStream(first);

    EXPECT_EQ(model.GroundTruthSource(), second);
    model.RemoveStream(second);
    EXPECT_FALSE(model.GroundTruthSource());
}

TEST(DataModelTest, ClearRemovesEverything) {
    DataModel model;
    const StreamId stream = model.AddStream("a.osi", osi::OsiMessageType::kSensorData);
    model.SetCurrentFrame(stream, FrameWithIndex(0));

    model.Clear();

    EXPECT_TRUE(model.Streams().empty());
    EXPECT_FALSE(model.GroundTruthSource());
    EXPECT_NE(model.AddStream("b.osi", osi::OsiMessageType::kSensorData), stream);
}

TEST(DataModelTest, SingleStreamFrameSetIsItsOwnGroundTruthSource) {
    EXPECT_TRUE(SingleStreamFrameSet(Frame {}).streams.empty());
    const FrameSet frame_set = SingleStreamFrameSet(FrameAt(5));
    ASSERT_TRUE(frame_set.ground_truth);
    ASSERT_EQ(frame_set.streams.size(), 1U);
    EXPECT_EQ(frame_set.ground_truth_stream, frame_set.streams[0].stream.id);
    EXPECT_TRUE(frame_set.streams[0].stream.producer.empty());
}

TEST(DataModelTest, SnapshotOfASingleStreamHoldsItsFrame) {
    DataModel model;
    const StreamId trace = model.AddStream("a.osi", osi::OsiMessageType::kSensorData);
    EXPECT_FALSE(model.Snapshot().ground_truth);
    EXPECT_TRUE(model.Snapshot().streams.empty());

    model.SetCurrentFrame(trace, FrameAt(100));
    const FrameSet frame_set = model.Snapshot();

    EXPECT_EQ(frame_set.ground_truth_stream, trace);
    ASSERT_TRUE(frame_set.ground_truth);
    EXPECT_EQ(frame_set.ground_truth->time, 100 * kMillisecond);
    ASSERT_EQ(frame_set.streams.size(), 1U);
    EXPECT_EQ(frame_set.streams[0].stream.name, "a.osi");
    EXPECT_TRUE(frame_set.streams[0].stream.producer.empty());
    EXPECT_EQ(frame_set.streams[0].age, 0);
}

TEST(DataModelTest, SnapshotListsTheGroundTruthSourceFirstWithTheAgesOfTheOthers) {
    DataModel model;
    const StreamId sensor = model.AddStream("sensor", osi::OsiMessageType::kSensorData, "sensor.OSMPSensorDataOut");
    const StreamId ground_truth = model.AddStream("source", osi::OsiMessageType::kSensorView, "source.OSMPSensorViewOut");
    ASSERT_TRUE(model.SetGroundTruthSource(ground_truth));

    model.AddFrame(sensor, FrameAt(60));
    EXPECT_TRUE(model.AddFrame(ground_truth, FrameAt(100)));
    const FrameSet frame_set = model.Snapshot();

    EXPECT_EQ(StreamIds(frame_set), (std::vector<StreamId> {ground_truth, sensor}));
    EXPECT_EQ(frame_set.streams[1].age, 40 * kMillisecond);
    EXPECT_EQ(frame_set.streams[1].stream.producer, "sensor.OSMPSensorDataOut");
    EXPECT_EQ(model.Age(sensor), 40 * kMillisecond);
    EXPECT_EQ(model.Age(ground_truth), 0);
}

TEST(DataModelTest, HiddenStreamsAreLeftOutButTheGroundTruthStays) {
    DataModel model;
    const StreamId ground_truth = model.AddStream("source", osi::OsiMessageType::kSensorView, "source.out");
    const StreamId sensor = model.AddStream("sensor", osi::OsiMessageType::kSensorData, "sensor.out");
    model.AddFrame(ground_truth, FrameAt(0));
    model.AddFrame(sensor, FrameAt(0));

    model.SetStreamVisible(sensor, false);
    EXPECT_EQ(StreamIds(model.Snapshot()), (std::vector<StreamId> {ground_truth}));
    EXPECT_TRUE(model.Snapshot().ground_truth_visible);

    model.SetStreamVisible(ground_truth, false);
    const FrameSet frame_set = model.Snapshot();
    EXPECT_TRUE(frame_set.streams.empty());
    EXPECT_TRUE(frame_set.ground_truth);
    // The ground truth stays the source (its host vehicle carries the sensors), but its 3D scene is not drawn.
    EXPECT_EQ(frame_set.ground_truth_stream, ground_truth);
    EXPECT_FALSE(frame_set.ground_truth_visible);
    EXPECT_FALSE(model.Streams()[0].visible);

    model.SetStreamVisible(sensor, true);
    EXPECT_EQ(StreamIds(model.Snapshot()), (std::vector<StreamId> {sensor}));
    EXPECT_FALSE(model.Snapshot().ground_truth_visible);
    EXPECT_EQ(model.GroundTruthSource(), ground_truth);
}

TEST(DataModelTest, NewerFramesOfOtherStreamsWaitForTheGroundTruth) {
    DataModel model;
    const StreamId ground_truth = model.AddStream("source", osi::OsiMessageType::kSensorView, "source.out");
    const StreamId sensor = model.AddStream("sensor", osi::OsiMessageType::kSensorData, "sensor.out");
    model.AddFrame(ground_truth, FrameAt(100));

    EXPECT_FALSE(model.AddFrame(sensor, FrameAt(150)));
    EXPECT_EQ(model.CurrentFrame(sensor), nullptr);
    EXPECT_FALSE(model.Age(sensor));

    model.AddFrame(ground_truth, FrameAt(200));
    ASSERT_NE(model.CurrentFrame(sensor), nullptr);
    EXPECT_EQ(model.CurrentFrame(sensor)->time, 150 * kMillisecond);
    EXPECT_EQ(model.Age(sensor), 50 * kMillisecond);
}

// A 10 Hz ground truth with a 30 Hz and a 5 Hz sensor, delivered tick by tick in time order.
TEST(DataModelTest, AssemblesFrameSetsOfMultiRateStreams) {
    DataModel model;
    const StreamId ground_truth = model.AddStream("source", osi::OsiMessageType::kSensorView, "source.out");
    const StreamId fast = model.AddStream("fast", osi::OsiMessageType::kSensorData, "fast.out");
    const StreamId slow = model.AddStream("slow", osi::OsiMessageType::kSensorData, "slow.out");
    constexpr std::int64_t kFastPeriod = 100 / 3;  // milliseconds, rounded down as ticks of 1/30 s land on whole ms here
    std::vector<FrameSet> frame_sets;
    for (std::int64_t tick = 0; tick <= 30; ++tick) {
        const std::int64_t time = tick * kFastPeriod + tick / 3;  // exactly 1/30 s steps, rounded to milliseconds
        model.AddFrame(fast, FrameAt(time));
        if (tick % 6 == 0) {
            model.AddFrame(slow, FrameAt(time));
        }
        if (tick % 3 == 0 && model.AddFrame(ground_truth, FrameAt(time))) {
            frame_sets.push_back(model.Snapshot());
        }
    }

    ASSERT_EQ(frame_sets.size(), 11U);
    for (std::size_t i = 0; i < frame_sets.size(); ++i) {
        const FrameSet& frame_set = frame_sets[i];
        ASSERT_EQ(StreamIds(frame_set), (std::vector<StreamId> {ground_truth, fast, slow})) << i;
        EXPECT_EQ(frame_set.ground_truth->time, static_cast<std::int64_t>(i) * 100 * kMillisecond);
        EXPECT_EQ(frame_set.streams[1].age, 0) << i;                                      // the fast sensor sent a message in the same tick
        EXPECT_EQ(frame_set.streams[2].age, (i % 2 == 0 ? 0 : 100) * kMillisecond) << i;  // 5 Hz: every other frame set
    }
}

TEST(DataModelTest, SwitchingTheGroundTruthSourceTakesItsNewestFrame) {
    DataModel model;
    const StreamId first = model.AddStream("first", osi::OsiMessageType::kSensorView, "first.out");
    const StreamId second = model.AddStream("second", osi::OsiMessageType::kSensorView, "second.out");
    model.AddFrame(first, FrameAt(100));
    model.AddFrame(second, FrameAt(100));
    model.AddFrame(second, FrameAt(150));  // waits for the next frame of the first stream

    EXPECT_FALSE(model.SetGroundTruthSource(42));
    EXPECT_EQ(model.GroundTruthSource(), first);
    ASSERT_TRUE(model.SetGroundTruthSource(second));

    const FrameSet frame_set = model.Snapshot();
    EXPECT_EQ(frame_set.ground_truth_stream, second);
    EXPECT_EQ(frame_set.ground_truth->time, 150 * kMillisecond);
    EXPECT_EQ(StreamIds(frame_set), (std::vector<StreamId> {second, first}));
    EXPECT_EQ(frame_set.streams[1].age, 50 * kMillisecond);
}

TEST(DataModelTest, KeepsABoundedNumberOfWaitingFrames) {
    DataModel model;
    const StreamId ground_truth = model.AddStream("source", osi::OsiMessageType::kSensorView, "source.out");
    const StreamId sensor = model.AddStream("sensor", osi::OsiMessageType::kSensorData, "sensor.out");
    model.AddFrame(ground_truth, FrameAt(0));
    const auto count = static_cast<std::int64_t>(DataModel::kMaximumWaitingFrames) + 10;
    for (std::int64_t i = 1; i <= count; ++i) {
        model.AddFrame(sensor, FrameAt(i));
    }

    model.AddFrame(ground_truth, FrameAt(5));  // the frames up to 10 ms were dropped
    EXPECT_EQ(model.CurrentFrame(sensor), nullptr);
    model.AddFrame(ground_truth, FrameAt(count));
    ASSERT_NE(model.CurrentFrame(sensor), nullptr);
    EXPECT_EQ(model.CurrentFrame(sensor)->time, count * kMillisecond);
}

}  // namespace
}  // namespace vecosim::data
