// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "cosim/worker_thread.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

namespace vecosim::cosim {
namespace {

// Long enough for any machine; the test only waits this long if the code under test is broken.
constexpr std::chrono::seconds kTimeout(10);

TEST(WorkerThreadTest, RunsEveryTaskOnTheSameOtherThread) {
    WorkerThread worker;
    std::vector<std::thread::id> threads;

    for (int task = 0; task < 3; ++task) {
        worker.Run([&threads] { threads.push_back(std::this_thread::get_id()); });
    }

    ASSERT_EQ(threads.size(), 3U);
    EXPECT_NE(threads[0], std::this_thread::get_id());
    EXPECT_EQ(threads[0], worker.Id());
    EXPECT_EQ(threads[1], threads[0]);
    EXPECT_EQ(threads[2], threads[0]);
}

TEST(WorkerThreadTest, TwoWorkersRunAtTheSameTime) {
    WorkerThread first;
    WorkerThread second;
    std::mutex mutex;
    std::condition_variable arrived;
    int count = 0;
    std::atomic<int> met {0};
    const auto meet = [&] {
        std::unique_lock<std::mutex> lock(mutex);
        count += 1;
        arrived.notify_all();
        if (arrived.wait_for(lock, kTimeout, [&] { return count == 2; })) {
            met += 1;
        }
    };

    first.Start(meet);
    second.Start(meet);
    first.Wait();
    second.Wait();

    EXPECT_EQ(met.load(), 2);
}

TEST(WorkerThreadTest, WaitRethrowsTheExceptionOfTheTask) {
    WorkerThread worker;

    worker.Start([] { throw std::runtime_error("broken"); });

    EXPECT_THROW(worker.Wait(), std::runtime_error);
    // The worker goes on with the next task.
    bool ran = false;
    worker.Run([&ran] { ran = true; });
    EXPECT_TRUE(ran);
}

TEST(WorkerThreadTest, WaitWithoutATaskReturnsAtOnce) {
    WorkerThread worker;

    EXPECT_NO_THROW(worker.Wait());
}

TEST(WorkerThreadTest, RejectsASecondTaskBeforeWait) {
    WorkerThread worker;
    worker.Start([] {});

    EXPECT_THROW(worker.Start([] {}), std::logic_error);
    EXPECT_NO_THROW(worker.Wait());
}

TEST(WorkerThreadTest, RejectsAnEmptyTask) {
    WorkerThread worker;

    EXPECT_THROW(worker.Start(nullptr), std::logic_error);
}

TEST(WorkerThreadTest, TheDestructorFinishesAStartedTask) {
    std::atomic<bool> ran {false};
    {
        WorkerThread worker;
        worker.Start([&ran] {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            ran = true;
        });
    }

    EXPECT_TRUE(ran.load());
}

}  // namespace
}  // namespace vecosim::cosim
