// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_ENGINE_RUN_DIRECTORY_H_
#define VECOSIM_ENGINE_RUN_DIRECTORY_H_

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace vecosim::engine {

/// Name prefix of the temporary folder of a run, `vecosim-run-<random number>`.
inline constexpr const char* kRunDirectoryPrefix = "vecosim-run-";

/// Name of the file in a run folder that holds the process ID of the run's process, for RemoveStaleRunDirectories().
inline constexpr const char* kRunDirectoryOwnerFile = "vecosim-run.pid";

/// Age after which a run folder without an owner file counts as stale (left by a version that wrote none, or by a
/// process killed between creating the folder and writing the file).
inline constexpr std::chrono::hours kUnownedRunDirectoryAge {24};

/**
 * @brief Creates a new, uniquely named run folder `<parent>/vecosim-run-<random number>` and records the current
 * process in its owner file.
 * @param parent The folder to create it in; created if missing.
 * @return The new folder.
 * @throws cosim::ConfigurationError if no folder can be created.
 */
std::filesystem::path CreateRunDirectory(const std::filesystem::path& parent);

/// @return The ID of the current process.
std::uint64_t CurrentProcessId();

/**
 * @brief Whether a process with this ID exists.
 * @param process_id The process ID.
 * @return True if it exists, also when it belongs to another user; false only if it certainly does not exist.
 */
bool IsProcessRunning(std::uint64_t process_id);

/// Result of RemoveStaleRunDirectories().
struct StaleRunDirectories {
    std::vector<std::filesystem::path> removed;    ///< Stale folders that were removed.
    std::vector<std::filesystem::path> remaining;  ///< Stale folders that could not be removed completely.
};

/**
 * @brief Removes the run folders that crashed or killed runs left behind.
 *
 * Conservative: only folders directly in `parent` whose name starts with kRunDirectoryPrefix and that belong to the
 * current user are considered, never symbolic links, and only if they are certainly stale:
 * - the owner file names a process that no longer runs, or
 * - there is no readable owner file and the folder was last modified more than kUnownedRunDirectoryAge ago.
 * A folder whose process still runs is kept, whatever its age. Process IDs are those of the current PID namespace: the
 * temporary folder must not be shared with runs in other containers or on other hosts.
 *
 * Never throws for file system problems: what cannot be read is skipped.
 *
 * @param parent The temporary folder in which runs create their folders.
 * @param is_process_running Tells whether a process ID is in use; replaceable for tests.
 * @param now The current time, in the clock of the file system.
 * @return The removed folders and those that could not be removed.
 */
StaleRunDirectories RemoveStaleRunDirectories(const std::filesystem::path& parent, const std::function<bool(std::uint64_t)>& is_process_running,
                                              std::filesystem::file_time_type now);

}  // namespace vecosim::engine

#endif  // VECOSIM_ENGINE_RUN_DIRECTORY_H_
