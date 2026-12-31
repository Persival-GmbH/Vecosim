// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cli/status_forwarder.h"

#include <chrono>

#include <gtest/gtest.h>

namespace vecosim::cli {
namespace {

namespace proto = link::proto;
using namespace std::chrono_literals;
using cosim::RunCommandState;

cosim::RunStatus Status(const RunCommandState state, const std::uint64_t ticks) {
    cosim::RunStatus status;
    status.state = state;
    status.ticks = ticks;
    status.time = cosim::Rational(static_cast<std::int64_t>(ticks), 10);
    status.real_time_factor = 1.5;
    return status;
}

TEST(EngineStateOfTest, MapsTheRunControlState) {
    EXPECT_EQ(EngineStateOf(Status(RunCommandState::kPaused, 0)), proto::ENGINE_STATE_READY);
    EXPECT_EQ(EngineStateOf(Status(RunCommandState::kPaused, 3)), proto::ENGINE_STATE_PAUSED);
    EXPECT_EQ(EngineStateOf(Status(RunCommandState::kRunning, 0)), proto::ENGINE_STATE_RUNNING);
    EXPECT_EQ(EngineStateOf(Status(RunCommandState::kStepping, 2)), proto::ENGINE_STATE_RUNNING);
    EXPECT_EQ(EngineStateOf(Status(RunCommandState::kStopping, 2)), proto::ENGINE_STATE_STOPPING);
}

TEST(StatusForwarderTest, SendsReadyOnlyWhenTheRunFirstWaitsBeforeItsFirstTick) {
    // Nothing is sent while the nodes are initialized: the run control reports its first status when it waits before
    // the first tick, and that is Ready at the start time.
    StatusForwarder forwarder;
    const auto now = std::chrono::steady_clock::now();
    cosim::RunStatus waiting = Status(RunCommandState::kPaused, 0);
    waiting.time = cosim::Rational(2);

    const auto ready = forwarder.OnStatus(waiting, now);

    ASSERT_EQ(ready.size(), 1U) << "a StateChanged and no Progress before the first tick";
    EXPECT_EQ(ready[0].state_changed().state(), proto::ENGINE_STATE_READY);
    EXPECT_EQ(ready[0].state_changed().time().numerator(), 2);
    EXPECT_EQ(ready[0].state_changed().time().denominator(), 1);
}

TEST(StatusForwarderTest, SendsEachStateChangeOnce) {
    StatusForwarder forwarder;
    const auto now = std::chrono::steady_clock::now();
    ASSERT_EQ(forwarder.OnStatus(Status(RunCommandState::kPaused, 0), now).size(), 1U);

    EXPECT_TRUE(forwarder.OnStatus(Status(RunCommandState::kPaused, 0), now).empty()) << "Ready was sent already";
    const auto running = forwarder.OnStatus(Status(RunCommandState::kRunning, 0), now);
    ASSERT_EQ(running.size(), 1U);
    EXPECT_EQ(running[0].state_changed().state(), proto::ENGINE_STATE_RUNNING);
}

TEST(StatusForwarderTest, SendsStoppingAsTheFirstStateWhenTheRunStopsBeforeItWasReady) {
    // A stop seen at the first wait before the first tick: the run never was ready, so its first state is Stopping.
    StatusForwarder forwarder;

    const auto stopping = forwarder.OnStatus(Status(RunCommandState::kStopping, 0), std::chrono::steady_clock::now());

    ASSERT_EQ(stopping.size(), 1U);
    EXPECT_EQ(stopping[0].state_changed().state(), proto::ENGINE_STATE_STOPPING);
}

TEST(StatusForwarderTest, ThrottlesProgressToTheInterval) {
    // At most 10 Progress messages per second.
    StatusForwarder forwarder(100ms);
    const auto start = std::chrono::steady_clock::now();
    forwarder.OnStatus(Status(RunCommandState::kPaused, 0), start);
    forwarder.OnStatus(Status(RunCommandState::kRunning, 0), start);

    std::size_t progress = 0;
    for (std::uint64_t tick = 1; tick <= 100; ++tick) {
        for (const auto& message : forwarder.OnStatus(Status(RunCommandState::kRunning, tick), start + std::chrono::milliseconds(tick * 10))) {
            progress += message.has_progress() ? 1 : 0;
        }
    }

    EXPECT_EQ(progress, 10U);
    const auto final_progress = forwarder.FinalProgress();
    ASSERT_TRUE(final_progress);
    EXPECT_EQ(final_progress->progress().ticks(), 100U);
    EXPECT_DOUBLE_EQ(final_progress->progress().real_time_factor(), 1.5);
}

TEST(StatusForwarderTest, SendsTheProgressBeforeAStateChange) {
    StatusForwarder forwarder(1h);
    const auto now = std::chrono::steady_clock::now();
    forwarder.OnStatus(Status(RunCommandState::kPaused, 0), now);
    forwarder.OnStatus(Status(RunCommandState::kStepping, 0), now);
    forwarder.OnStatus(Status(RunCommandState::kStepping, 1), now);

    const auto paused = forwarder.OnStatus(Status(RunCommandState::kPaused, 2), now);

    ASSERT_EQ(paused.size(), 2U);
    EXPECT_EQ(paused[0].progress().ticks(), 2U);
    EXPECT_EQ(paused[1].state_changed().state(), proto::ENGINE_STATE_PAUSED);
    EXPECT_EQ(paused[1].state_changed().time().numerator(), 1);
    EXPECT_EQ(paused[1].state_changed().time().denominator(), 5);
    EXPECT_FALSE(forwarder.FinalProgress()) << "nothing new since";
}

}  // namespace
}  // namespace vecosim::cli
