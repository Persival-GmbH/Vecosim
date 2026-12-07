// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "editor/fmu_interface_cache.h"

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include "fmi/load_error.h"
#include "support/temp_directory.h"

namespace vecosim::editor {
namespace {

using namespace std::chrono_literals;

constexpr auto kTimeout = 10s;

/// Records the callbacks and lets the test wait for them.
class Recorder {
   public:
    FmuInterfaceCache::ReadyCallback Callback() {
        return [this](const std::string& fmu, const InterfaceResult& result) {
            const std::lock_guard lock(mutex_);
            results_.emplace_back(fmu, result);
            threads_.push_back(std::this_thread::get_id());
            changed_.notify_all();
        };
    }

    /// Waits until there are at least count callbacks.
    bool WaitFor(const std::size_t count) {
        std::unique_lock lock(mutex_);
        return changed_.wait_for(lock, kTimeout, [&] { return results_.size() >= count; });
    }

    std::vector<std::pair<std::string, InterfaceResult>> Results() const {
        const std::lock_guard lock(mutex_);
        return results_;
    }

    std::vector<std::thread::id> Threads() const {
        const std::lock_guard lock(mutex_);
        return threads_;
    }

   private:
    mutable std::mutex mutex_;
    std::condition_variable changed_;
    std::vector<std::pair<std::string, InterfaceResult>> results_;
    std::vector<std::thread::id> threads_;
};

/// A reader that counts its calls per file and can be held at a gate.
class FakeReader {
   public:
    FmuInterfaceCache::Reader Reader() {
        return [this](const std::filesystem::path& fmu) {
            std::unique_lock lock(mutex_);
            ++reads_[fmu.filename().u8string()];
            started_ = true;
            changed_.notify_all();
            changed_.wait(lock, [this] { return open_; });
            if (fmu.filename() == "broken.fmu") {
                fmi::ThrowLoadError(fmu.u8string(), "The FMU is broken.", "Use another FMU.");
            }
            if (fmu.filename() == "odd.fmu") {
                throw std::runtime_error("odd failure");
            }
            fmi::FmuInterface fmu_interface;
            fmu_interface.model_name = fmu.stem().u8string();
            return fmu_interface;
        };
    }

    void Close() {
        const std::lock_guard lock(mutex_);
        open_ = false;
    }

    void Open() {
        {
            const std::lock_guard lock(mutex_);
            open_ = true;
        }
        changed_.notify_all();
    }

    bool WaitUntilStarted() {
        std::unique_lock lock(mutex_);
        return changed_.wait_for(lock, kTimeout, [this] { return started_; });
    }

    int Reads(const std::string& file) {
        const std::lock_guard lock(mutex_);
        return reads_[file];
    }

   private:
    std::mutex mutex_;
    std::condition_variable changed_;
    std::map<std::string, int> reads_;
    bool open_ = true;
    bool started_ = false;
};

class FmuInterfaceCacheTest : public ::testing::Test {
   protected:
    std::string Touch(const std::string& name) const {
        const std::filesystem::path path = temp_.Path() / name;
        std::ofstream(path, std::ios::binary) << "fmu";
        return path.generic_u8string();
    }

    vecosim::test::TempDirectory temp_;
    Recorder recorder_;
    FakeReader reader_;
};

TEST_F(FmuInterfaceCacheTest, ReadsARealFmuOnTheWorkerThread) {
    FmuInterfaceCache cache(recorder_.Callback());
    const std::string fmu = (std::filesystem::path(VECOSIM_TEST_FMU_DIR) / "TestSensor.fmu").generic_u8string();
    EXPECT_EQ(cache.Find(fmu), nullptr);
    EXPECT_FALSE(cache.FindResult(fmu).has_value());

    cache.Request(fmu);

    ASSERT_TRUE(recorder_.WaitFor(1));
    const auto results = recorder_.Results();
    EXPECT_EQ(results[0].first, fmu);
    ASSERT_NE(results[0].second.fmu_interface, nullptr);
    EXPECT_FALSE(results[0].second.error);
    EXPECT_EQ(results[0].second.fmu_interface->model_name, "TestSensor");
    EXPECT_NE(recorder_.Threads()[0], std::this_thread::get_id());
    EXPECT_EQ(cache.Find(fmu), results[0].second.fmu_interface);
}

TEST_F(FmuInterfaceCacheTest, CoalescesWaitingRequests) {
    FmuInterfaceCache cache(recorder_.Callback(), reader_.Reader());
    const std::string first = Touch("first.fmu");
    const std::string second = Touch("second.fmu");
    reader_.Close();
    cache.Request(first);
    ASSERT_TRUE(reader_.WaitUntilStarted());
    for (int i = 0; i < 5; ++i) {
        cache.Request(second);
    }
    reader_.Open();

    ASSERT_TRUE(recorder_.WaitFor(2));
    EXPECT_EQ(reader_.Reads("first.fmu"), 1);
    EXPECT_EQ(reader_.Reads("second.fmu"), 1);
}

TEST_F(FmuInterfaceCacheTest, ReadsAgainOnlyWhenTheFileChanged) {
    FmuInterfaceCache cache(recorder_.Callback(), reader_.Reader());
    const std::string fmu = Touch("model.fmu");
    cache.Request(fmu);
    ASSERT_TRUE(recorder_.WaitFor(1));

    // Unchanged: answered from memory without a callback; a later new file is the barrier (requests are handled in order).
    cache.Request(fmu);
    cache.Request(Touch("barrier.fmu"));
    ASSERT_TRUE(recorder_.WaitFor(2));
    EXPECT_EQ(reader_.Reads("model.fmu"), 1);
    EXPECT_EQ(recorder_.Results()[1].first, temp_.Path().generic_u8string() + "/barrier.fmu");

    // A new modification time: read again.
    const std::filesystem::path path = std::filesystem::u8path(fmu);
    std::filesystem::last_write_time(path, std::filesystem::last_write_time(path) + 1h);
    cache.Request(fmu);
    ASSERT_TRUE(recorder_.WaitFor(3));
    EXPECT_EQ(reader_.Reads("model.fmu"), 2);
    EXPECT_EQ(recorder_.Results()[2].first, fmu);
}

TEST_F(FmuInterfaceCacheTest, ReadNowReadsOnTheCallingThreadOnceAndWithoutCallback) {
    FmuInterfaceCache cache(recorder_.Callback(), reader_.Reader());
    const std::string fmu = Touch("added.fmu");

    const InterfaceResult first = cache.ReadNow(fmu);
    const InterfaceResult second = cache.ReadNow(fmu);

    ASSERT_TRUE(first.fmu_interface);
    EXPECT_EQ(first.fmu_interface->model_name, "added");
    EXPECT_EQ(second.fmu_interface, first.fmu_interface);
    EXPECT_EQ(reader_.Reads("added.fmu"), 1);
    ASSERT_TRUE(cache.FindResult(fmu).has_value());
    // Known and unchanged: a request gives no callback; the barrier shows the worker handled it.
    cache.Request(fmu);
    cache.Request(Touch("barrier.fmu"));
    ASSERT_TRUE(recorder_.WaitFor(1));
    EXPECT_EQ(recorder_.Results()[0].first, temp_.Path().generic_u8string() + "/barrier.fmu");
    EXPECT_FALSE(cache.ReadNow(temp_.Path().generic_u8string() + "/missing.fmu").error->message.empty());
}

TEST_F(FmuInterfaceCacheTest, ReportsMissingAndUnreadableFiles) {
    FmuInterfaceCache cache(recorder_.Callback(), reader_.Reader());
    const std::string missing = (temp_.Path() / "missing.fmu").generic_u8string();
    cache.Request(missing);
    cache.Request(Touch("broken.fmu"));
    cache.Request(Touch("odd.fmu"));
    ASSERT_TRUE(recorder_.WaitFor(3));
    const auto results = recorder_.Results();
    EXPECT_EQ(reader_.Reads("missing.fmu"), 0);
    for (const auto& [fmu, result] : results) {
        EXPECT_EQ(result.fmu_interface, nullptr) << fmu;
        ASSERT_TRUE(result.error) << fmu;
        EXPECT_EQ(result.error->severity, report::Severity::kError);
        EXPECT_FALSE(result.error->hint.empty());
    }
    EXPECT_NE(results[0].second.error->message.find("not found"), std::string::npos);
    EXPECT_EQ(results[0].second.error->hint, "Locate the FMU or remove the node.");
    EXPECT_EQ(results[1].second.error->message, "The FMU is broken.");
    EXPECT_NE(results[2].second.error->message.find("odd failure"), std::string::npos);
    EXPECT_TRUE(cache.FindResult(missing).has_value());

    // Still missing: no new callback (the barrier is handled after it).
    cache.Request(missing);
    const std::string barrier = Touch("barrier.fmu");
    cache.Request(barrier);
    ASSERT_TRUE(recorder_.WaitFor(4));
    EXPECT_EQ(recorder_.Results()[3].first, barrier);

    // A file that appears is read; a missing file that stays missing gives no new callback.
    Touch("missing.fmu");
    cache.Request(missing);
    ASSERT_TRUE(recorder_.WaitFor(5));
    EXPECT_NE(cache.Find(missing), nullptr);
}

TEST_F(FmuInterfaceCacheTest, DropsPendingRequestsOnDestruction) {
    auto cache = std::make_unique<FmuInterfaceCache>(recorder_.Callback(), reader_.Reader());
    reader_.Close();
    cache->Request(Touch("first.fmu"));
    ASSERT_TRUE(reader_.WaitUntilStarted());
    cache->Request(Touch("second.fmu"));
    cache->Request(Touch("third.fmu"));

    // The destructor waits for the read in progress, which is released once the waiting requests were dropped.
    cache->SetStopHook([this] { reader_.Open(); });
    cache.reset();

    EXPECT_EQ(reader_.Reads("first.fmu"), 1);
    EXPECT_EQ(reader_.Reads("second.fmu"), 0);
    EXPECT_EQ(reader_.Reads("third.fmu"), 0);
    EXPECT_TRUE(recorder_.Results().empty());
}

TEST(FmuInterfaceCacheConstructionTest, NeedsACallback) { EXPECT_THROW(FmuInterfaceCache(FmuInterfaceCache::ReadyCallback {}), std::invalid_argument); }

}  // namespace
}  // namespace vecosim::editor
