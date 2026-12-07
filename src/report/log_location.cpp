// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "report/log_location.h"

#include <algorithm>
#include <ctime>
#include <iomanip>
#include <map>
#include <optional>
#include <sstream>
#include <string_view>
#include <vector>

namespace vecosim::report {

namespace {

bool IsSet(const char* value) { return value != nullptr && value[0] != '\0'; }

constexpr std::string_view kEngineLogMarker = "_engine";

bool IsVecosimLog(const std::filesystem::path& path) {
    const std::string name = path.filename().string();
    return name.rfind("vecosim_", 0) == 0 && path.extension() == ".log";
}

// The stem of the session log an engine log belongs to: "vecosim_X" for "vecosim_X_engine3.log"; none for other files.
std::optional<std::string> SessionStemOfEngineLog(const std::filesystem::path& path) {
    const std::string stem = path.stem().string();
    const std::size_t marker = stem.rfind(kEngineLogMarker);
    if (!IsVecosimLog(path) || marker == std::string::npos || marker + kEngineLogMarker.size() == stem.size()) {
        return std::nullopt;
    }
    const bool digits = std::all_of(stem.begin() + static_cast<std::ptrdiff_t>(marker + kEngineLogMarker.size()), stem.end(),
                                    [](const char character) { return character >= '0' && character <= '9'; });
    return digits ? std::optional<std::string>(stem.substr(0, marker)) : std::nullopt;
}

}  // namespace

std::filesystem::path DefaultLogDirectory(const EnvironmentLookup& lookup) {
#ifdef _WIN32
    if (const char* local_app_data = lookup("LOCALAPPDATA"); IsSet(local_app_data)) {
        return std::filesystem::path(local_app_data) / "Vecosim" / "logs";
    }
    return {};
#else
    if (const char* state_home = lookup("XDG_STATE_HOME"); IsSet(state_home)) {
        return std::filesystem::path(state_home) / "vecosim" / "logs";
    }
    if (const char* home = lookup("HOME"); IsSet(home)) {
        return std::filesystem::path(home) / ".local" / "state" / "vecosim" / "logs";
    }
    return {};
#endif
}

std::string LogFileName(const std::chrono::system_clock::time_point session_start) {
    const std::time_t seconds = std::chrono::system_clock::to_time_t(session_start);
    std::tm utc {};
#ifdef _WIN32
    gmtime_s(&utc, &seconds);
#else
    gmtime_r(&seconds, &utc);
#endif
    std::ostringstream stream;
    stream << "vecosim_" << std::put_time(&utc, "%Y%m%dT%H%M%SZ") << ".log";
    return stream.str();
}

std::filesystem::path EngineLogPath(const std::filesystem::path& session_log, const std::size_t run) {
    return session_log.parent_path() / (session_log.stem().string() + std::string(kEngineLogMarker) + std::to_string(run) + ".log");
}

void RemoveOldLogFiles(const std::filesystem::path& directory, const std::size_t keep_count) {
    std::error_code error;
    std::vector<std::filesystem::path> logs;
    std::multimap<std::string, std::filesystem::path> engine_logs;  // by the stem of their session log
    for (const auto& entry : std::filesystem::directory_iterator(directory, error)) {
        if (!entry.is_regular_file() || !IsVecosimLog(entry.path())) {
            continue;
        }
        if (const std::optional<std::string> session = SessionStemOfEngineLog(entry.path())) {
            engine_logs.emplace(*session, entry.path());
        } else {
            logs.push_back(entry.path());
        }
    }
    if (logs.size() <= keep_count) {
        return;
    }
    std::sort(logs.begin(), logs.end());
    const auto remove_count = static_cast<std::ptrdiff_t>(logs.size() - keep_count);
    for (auto it = logs.begin(); it != logs.begin() + remove_count; ++it) {
        std::filesystem::remove(*it, error);
        const auto [first, last] = engine_logs.equal_range(it->stem().string());
        for (auto engine_log = first; engine_log != last; ++engine_log) {
            std::filesystem::remove(engine_log->second, error);
        }
    }
}

}  // namespace vecosim::report
