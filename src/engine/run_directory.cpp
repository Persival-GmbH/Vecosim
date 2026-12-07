// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "engine/run_directory.h"

#include <cerrno>
#include <fstream>
#include <optional>
#include <random>
#include <system_error>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <csignal>

#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

#include "cosim/cosim_error.h"
#include "report/report.h"

namespace vecosim::engine {

namespace {

constexpr int kRunDirectoryAttempts = 100;

// The process ID in an owner file; none if the file is missing or holds anything else.
std::optional<std::uint64_t> ReadOwner(const std::filesystem::path& folder) {
    std::ifstream file(folder / kRunDirectoryOwnerFile);
    std::uint64_t process_id = 0;
    if (!(file >> process_id) || process_id == 0) {
        return std::nullopt;
    }
    return process_id;
}

bool IsStale(const std::filesystem::path& folder, const std::function<bool(std::uint64_t)>& is_process_running, const std::filesystem::file_time_type now) {
    if (const std::optional<std::uint64_t> owner = ReadOwner(folder)) {
        return *owner != CurrentProcessId() && !is_process_running(*owner);
    }
    std::error_code error;
    const std::filesystem::file_time_type modified = std::filesystem::last_write_time(folder, error);
    return !error && now - modified > kUnownedRunDirectoryAge;
}

// Folders of other users are never touched: they cannot be removed from a shared temporary folder anyway, and their
// processes are not ours to judge.
bool IsOwnedByCurrentUser([[maybe_unused]] const std::filesystem::path& folder) {
#ifdef _WIN32
    return true;  // the temporary folder is per user on Windows
#else
    struct stat status {};

    return lstat(folder.c_str(), &status) == 0 && status.st_uid == getuid();
#endif
}

}  // namespace

std::filesystem::path CreateRunDirectory(const std::filesystem::path& parent) {
    std::random_device device;
    std::mt19937_64 generator(device() ^ static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::error_code error;
    std::filesystem::create_directories(parent, error);
    for (int attempt = 0; attempt < kRunDirectoryAttempts; ++attempt) {
        const std::filesystem::path candidate = parent / (kRunDirectoryPrefix + std::to_string(generator()));
        if (std::filesystem::create_directory(candidate, error)) {
            // The unpacked FMU binaries are loaded from here: nobody else may write into the folder.
            std::filesystem::permissions(candidate, std::filesystem::perms::owner_all, error);
            // Without the owner file, the folder is only removed by a later run once it is old (kUnownedRunDirectoryAge); a
            // folder in which this small file cannot be written fails anyway when the FMUs are unpacked into it.
            std::ofstream(candidate / kRunDirectoryOwnerFile) << CurrentProcessId() << '\n';
            return candidate;
        }
    }
    cosim::ThrowConfigurationError(parent.u8string(),
                                   "The temporary folder for the FMUs of the run cannot be created" + (error ? ": " + report::ErrorText(error) + "." : std::string(".")),
                                   "Make sure the temporary folder exists, is writable and has free space.");
}

std::uint64_t CurrentProcessId() {
#ifdef _WIN32
    return GetCurrentProcessId();
#else
    return static_cast<std::uint64_t>(getpid());
#endif
}

bool IsProcessRunning(const std::uint64_t process_id) {
#ifdef _WIN32
    if (process_id == 0 || process_id > MAXDWORD) {
        return false;
    }
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(process_id));
    if (process == nullptr) {
        // Only an unknown ID certainly means that no such process exists; access denied means it does.
        return GetLastError() != ERROR_INVALID_PARAMETER;
    }
    DWORD exit_code = 0;
    const bool running = GetExitCodeProcess(process, &exit_code) == 0 || exit_code == STILL_ACTIVE;
    CloseHandle(process);
    return running;
#else
    const auto pid = static_cast<pid_t>(process_id);
    if (pid <= 0 || static_cast<std::uint64_t>(pid) != process_id) {
        return false;
    }
    return kill(pid, 0) == 0 || errno != ESRCH;
#endif
}

StaleRunDirectories RemoveStaleRunDirectories(const std::filesystem::path& parent, const std::function<bool(std::uint64_t)>& is_process_running,
                                              const std::filesystem::file_time_type now) {
    StaleRunDirectories result;
    std::error_code error;
    std::vector<std::filesystem::path> candidates;
    // Other processes create and remove entries in the temporary folder meanwhile: iteration errors end the search
    // instead of throwing, and inaccessible entries are skipped.
    std::filesystem::directory_iterator entries(parent, std::filesystem::directory_options::skip_permission_denied, error);
    for (; !error && entries != std::filesystem::directory_iterator(); entries.increment(error)) {
        const std::filesystem::path& path = entries->path();
        const std::string name = path.filename().u8string();
        std::error_code status_error;
        if (name.rfind(kRunDirectoryPrefix, 0) == 0 && !entries->is_symlink(status_error) && entries->is_directory(status_error) && IsOwnedByCurrentUser(path)) {
            candidates.push_back(path);
        }
    }
    for (const std::filesystem::path& folder : candidates) {
        if (!IsStale(folder, is_process_running, now)) {
            continue;
        }
        std::error_code remove_error;
        std::filesystem::remove_all(folder, remove_error);
        (remove_error ? result.remaining : result.removed).push_back(folder);
    }
    return result;
}

}  // namespace vecosim::engine
