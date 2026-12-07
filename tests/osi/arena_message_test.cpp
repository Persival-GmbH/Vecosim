// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "osi/arena_message.h"

#include "osi_groundtruth.pb.h"
#include "osi_sensordata.pb.h"
#include "osi_sensorview.pb.h"
#include <gtest/gtest.h>

#include <google/protobuf/arena.h>

namespace vecosim::osi {
namespace {

TEST(ArenaMessageTest, ConstructsTheMessageOnTheArena) {
    google::protobuf::Arena arena;

    const auto* sensor_data = CreateArenaMessage<osi3::SensorData>(arena);

    ASSERT_NE(sensor_data, nullptr);
    EXPECT_EQ(sensor_data->GetArena(), &arena);
}

// With protobuf 3.21, Arena::Create<T> would allocate the submessages on the heap; they must be on the arena, too.
TEST(ArenaMessageTest, SubmessagesLiveOnTheArena) {
    google::protobuf::Arena arena;
    auto* sensor_data = CreateArenaMessage<osi3::SensorData>(arena);

    auto* ground_truth = sensor_data->add_sensor_view()->mutable_global_ground_truth();
    ground_truth->add_moving_object()->mutable_id()->set_value(4);

    EXPECT_EQ(sensor_data->sensor_view(0).GetArena(), &arena);
    EXPECT_EQ(ground_truth->GetArena(), &arena);
    EXPECT_EQ(ground_truth->moving_object(0).GetArena(), &arena);
}

}  // namespace
}  // namespace vecosim::osi
