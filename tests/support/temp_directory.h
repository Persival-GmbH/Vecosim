// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_TESTS_SUPPORT_TEMP_DIRECTORY_H_
#define VECOSIM_TESTS_SUPPORT_TEMP_DIRECTORY_H_

#include <atomic>
#include <chrono>
#include <filesystem>
#include <string>
#include <system_error>

namespace vecosim::test {

/**
 * @brief Creates a unique empty directory and removes it with all contents on destruction.
 */
class TempDirectory {
   public:
    TempDirectory() {
        static std::atomic<int> counter {0};
        const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path() / ("vecosim_test_" + std::to_string(now) + "_" + std::to_string(counter++));
        std::filesystem::create_directories(path_);
    }

    ~TempDirectory() {
        std::error_code error;
        std::filesystem::remove_all(path_, error);
    }

    TempDirectory(const TempDirectory&) = delete;
    TempDirectory(TempDirectory&&) = delete;
    TempDirectory& operator=(const TempDirectory&) = delete;
    TempDirectory& operator=(TempDirectory&&) = delete;

    /// @return Path of the directory.
    [[nodiscard]] const std::filesystem::path& Path() const { return path_; }

   private:
    std::filesystem::path path_;
};

}  // namespace vecosim::test

#endif  // VECOSIM_TESTS_SUPPORT_TEMP_DIRECTORY_H_
