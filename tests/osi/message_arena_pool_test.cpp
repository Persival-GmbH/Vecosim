// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "osi/message_arena_pool.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "osi_groundtruth.pb.h"
#include "osi_sensordata.pb.h"
#include "osi_sensorview.pb.h"
#include <gtest/gtest.h>

#include "osi/osi_normalization.h"

namespace vecosim::osi {
namespace {

constexpr std::size_t kMiB = std::size_t {1} << 20U;

std::string GroundTruthBytes() {
    osi3::GroundTruth ground_truth;
    ground_truth.mutable_timestamp()->set_seconds(3);
    ground_truth.add_moving_object()->mutable_id()->set_value(4);
    return ground_truth.SerializeAsString();
}

std::string SensorViewBytes() {
    osi3::SensorView sensor_view;
    sensor_view.mutable_sensor_id()->set_value(2);
    sensor_view.mutable_global_ground_truth()->add_stationary_object()->mutable_id()->set_value(9);
    return sensor_view.SerializeAsString();
}

// A SensorData with lidar detections; a few MiB once parsed for 30000 detections.
std::string LidarBytes(const int detections) {
    osi3::SensorData sensor_data;
    sensor_data.mutable_timestamp()->set_seconds(1);
    auto* lidar = sensor_data.mutable_feature_data()->add_lidar_sensor();
    for (int i = 0; i < detections; ++i) {
        auto* detection = lidar->add_detection();
        detection->mutable_position()->set_distance(1.0 + i);
        detection->mutable_position()->set_azimuth(0.001 * i);
        detection->mutable_position()->set_elevation(0.5);
        detection->set_intensity(0.25);
        detection->mutable_object_id()->set_value(static_cast<std::uint64_t>(i));
    }
    return sensor_data.SerializeAsString();
}

// The heap parse, the reference of the pooled one.
std::string HeapNormalized(const std::string& bytes, const OsiMessageType type) {
    const auto sensor_data = ParseNormalized(bytes.data(), bytes.size(), type);
    return sensor_data ? sensor_data->SerializeAsString() : std::string("none");
}

std::shared_ptr<const osi3::SensorData> Parse(MessageArenaPool& pool, const std::string& bytes, const OsiMessageType type) { return pool.Parse(bytes.data(), bytes.size(), type); }

// A GroundTruth, a SensorView and a SensorData normalize exactly as on the heap.
TEST(MessageArenaPoolTest, NormalizesLikeTheHeapParse) {
    const auto pool = MessageArenaPool::Create();
    const std::vector<std::pair<std::string, OsiMessageType>> inputs = {
        {GroundTruthBytes(), OsiMessageType::kGroundTruth}, {SensorViewBytes(), OsiMessageType::kSensorView}, {LidarBytes(100), OsiMessageType::kSensorData}};

    for (const auto& [bytes, type] : inputs) {
        const auto sensor_data = Parse(*pool, bytes, type);

        ASSERT_NE(sensor_data, nullptr) << ToString(type);
        EXPECT_EQ(sensor_data->SerializeAsString(), HeapNormalized(bytes, type)) << ToString(type);
        EXPECT_NE(sensor_data->GetArena(), nullptr) << ToString(type);
    }
}

TEST(MessageArenaPoolTest, RejectsUnreadableDataAndTypesThatAreNotDisplayable) {
    const auto pool = MessageArenaPool::Create();
    const std::string garbage("\xff\xff\xff\xff", 4);

    EXPECT_EQ(Parse(*pool, garbage, OsiMessageType::kSensorData), nullptr);
    EXPECT_EQ(Parse(*pool, SensorViewBytes(), OsiMessageType::kTrafficUpdate), nullptr);
    // A failed parse gives its block back.
    EXPECT_EQ(pool->IdleBlocks(), 1U);
    EXPECT_EQ(pool->AllocatedBlocks(), 1U);
}

// The same as ParseNormalized(): no bytes are an empty message, not an error (the network inputs reject them before).
TEST(MessageArenaPoolTest, ParsesEmptyDataAsAnEmptyMessage) {
    const auto pool = MessageArenaPool::Create();

    const auto sensor_data = pool->Parse(nullptr, 0, OsiMessageType::kSensorView);

    ASSERT_NE(sensor_data, nullptr);
    EXPECT_EQ(sensor_data->SerializeAsString(), HeapNormalized(std::string(), OsiMessageType::kSensorView));
}

TEST(MessageArenaPoolTest, ReusesABlockAfterTheMessageIsReleased) {
    const auto pool = MessageArenaPool::Create();
    auto first = Parse(*pool, GroundTruthBytes(), OsiMessageType::kGroundTruth);
    EXPECT_EQ(pool->IdleBlocks(), 0U);

    first.reset();
    EXPECT_EQ(pool->IdleBlocks(), 1U);
    const auto second = Parse(*pool, GroundTruthBytes(), OsiMessageType::kGroundTruth);

    EXPECT_EQ(pool->AllocatedBlocks(), 1U);
    EXPECT_EQ(pool->IdleBlocks(), 0U);
}

TEST(MessageArenaPoolTest, ReusesABlockReleasedOnAnotherThread) {
    const auto pool = MessageArenaPool::Create();
    auto message = Parse(*pool, LidarBytes(1000), OsiMessageType::kSensorData);
    const std::string expected = message->SerializeAsString();

    std::thread consumer([held = std::move(message), &expected] { EXPECT_EQ(held->SerializeAsString(), expected); });
    consumer.join();

    EXPECT_EQ(pool->IdleBlocks(), 1U);
    const auto again = Parse(*pool, LidarBytes(1000), OsiMessageType::kSensorData);
    EXPECT_EQ(again->SerializeAsString(), expected);
    EXPECT_EQ(pool->AllocatedBlocks(), 1U);
}

TEST(MessageArenaPoolTest, LearnsTheBlockSizeFromTheMessages) {
    const auto pool = MessageArenaPool::Create();
    EXPECT_EQ(pool->BlockSize(), kMiB);
    const std::string bytes = LidarBytes(30000);

    // The first large message overflows the minimum block onto the heap.
    auto first = Parse(*pool, bytes, OsiMessageType::kSensorData);
    const std::size_t learned = pool->BlockSize();
    EXPECT_GT(learned, kMiB);
    EXPECT_EQ(learned % kMiB, 0U);
    first.reset();
    // The minimum block is too small now and is dropped.
    EXPECT_EQ(pool->IdleBlocks(), 0U);

    auto second = Parse(*pool, bytes, OsiMessageType::kSensorData);
    EXPECT_EQ(second->SerializeAsString(), HeapNormalized(bytes, OsiMessageType::kSensorData));
    second.reset();
    EXPECT_EQ(pool->IdleBlocks(), 1U);
    EXPECT_EQ(pool->BlockSize(), learned);  // the learned block holds the message, with headroom
    const auto third = Parse(*pool, bytes, OsiMessageType::kSensorData);

    EXPECT_EQ(pool->AllocatedBlocks(), 2U);
}

TEST(MessageArenaPoolTest, ShrinksWhenTheRecentMessagesAreSmall) {
    ArenaPoolLimits limits;
    limits.size_history = 2;
    const auto pool = MessageArenaPool::Create(limits);
    Parse(*pool, LidarBytes(60000), OsiMessageType::kSensorData).reset();
    Parse(*pool, LidarBytes(60000), OsiMessageType::kSensorData).reset();
    ASSERT_GT(pool->BlockSize(), 2 * kMiB);
    ASSERT_EQ(pool->IdleBlocks(), 1U);

    Parse(*pool, GroundTruthBytes(), OsiMessageType::kGroundTruth).reset();
    Parse(*pool, GroundTruthBytes(), OsiMessageType::kGroundTruth).reset();

    EXPECT_EQ(pool->BlockSize(), kMiB);
    // The large block is more than twice the learned size: it was dropped, and a small one is allocated instead.
    EXPECT_EQ(pool->IdleBlocks(), 0U);
    const auto small = Parse(*pool, GroundTruthBytes(), OsiMessageType::kGroundTruth);
    EXPECT_EQ(pool->AllocatedBlocks(), 3U);
}

TEST(MessageArenaPoolTest, KeepsAtMostTheMaximumNumberOfIdleBlocks) {
    ArenaPoolLimits limits;
    limits.maximum_idle_blocks = 2;
    const auto pool = MessageArenaPool::Create(limits);
    std::vector<std::shared_ptr<const osi3::SensorData>> held;
    held.reserve(4);
    for (int i = 0; i < 4; ++i) {
        held.push_back(Parse(*pool, GroundTruthBytes(), OsiMessageType::kGroundTruth));
    }
    EXPECT_EQ(pool->AllocatedBlocks(), 4U);

    held.clear();

    EXPECT_EQ(pool->IdleBlocks(), 2U);
}

TEST(MessageArenaPoolTest, LimitsTheBlockSizeAndParsesLargerMessagesAnyway) {
    ArenaPoolLimits limits;
    limits.maximum_block_size = 2 * kMiB;
    const auto pool = MessageArenaPool::Create(limits);
    const std::string bytes = LidarBytes(60000);

    Parse(*pool, bytes, OsiMessageType::kSensorData).reset();
    const auto message = Parse(*pool, bytes, OsiMessageType::kSensorData);

    EXPECT_EQ(pool->BlockSize(), 2 * kMiB);
    EXPECT_EQ(message->SerializeAsString(), HeapNormalized(bytes, OsiMessageType::kSensorData));
}

TEST(MessageArenaPoolTest, MessagesOutliveTheirPoolsOwner) {
    auto pool = MessageArenaPool::Create();
    const std::string bytes = LidarBytes(1000);
    auto message = Parse(*pool, bytes, OsiMessageType::kSensorData);

    pool.reset();

    EXPECT_EQ(message->SerializeAsString(), HeapNormalized(bytes, OsiMessageType::kSensorData));
    message.reset();  // returns the block to the pool, which the message kept alive, and then frees both
}

TEST(MessageArenaPoolTest, ParsesAndReleasesOnManyThreadsAtOnce) {
    const auto pool = MessageArenaPool::Create();
    const std::string bytes = LidarBytes(2000);
    const std::string expected = HeapNormalized(bytes, OsiMessageType::kSensorData);
    std::vector<std::thread> threads;
    threads.reserve(4);
    for (int t = 0; t < 4; ++t) {
        threads.emplace_back([&pool, &bytes, &expected] {
            for (int i = 0; i < 20; ++i) {
                const auto message = Parse(*pool, bytes, OsiMessageType::kSensorData);
                EXPECT_EQ(message->SerializeAsString(), expected);
            }
        });
    }
    for (auto& thread : threads) {
        thread.join();
    }

    EXPECT_LE(pool->IdleBlocks(), 2U);
}

}  // namespace
}  // namespace vecosim::osi
