// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_TESTS_CLI_CLI_PROCESS_H_
#define VECOSIM_TESTS_CLI_CLI_PROCESS_H_

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#ifndef _WIN32
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "engine/engine_test_support.h"

#ifndef _WIN32
// NOLINTNEXTLINE(readability-redundant-declaration,cppcoreguidelines-avoid-non-const-global-variables): POSIX declares it in no header
extern char** environ;
#endif

namespace vecosim::cli::test {

/// Longest time a test waits for a process.
inline constexpr auto kProcessTimeout = std::chrono::seconds(60);
/// How often a test looks at a process.
inline constexpr auto kPollInterval = std::chrono::milliseconds(20);

/// @return Whether the text contains the part.
inline bool Contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

/// A vecosim-cli process (or another program); stdout and stderr go to files.
class CliProcess {
   public:
    /**
     * @brief Starts the process. On Windows, it runs to its end here (std::system).
     * @param arguments The arguments without the program.
     * @param output_folder Folder of stdout.txt and stderr.txt.
     * @param variables Further environment variables, "NAME=value", replacing inherited ones of the same name; on Windows,
     * an empty value removes the variable.
     * @param program The program; default: vecosim-cli.
     */
    CliProcess(const std::vector<std::string>& arguments, const std::filesystem::path& output_folder, const std::vector<std::string>& variables = {},
               const std::string& program = VECOSIM_CLI_EXECUTABLE)
        : stdout_(output_folder / "stdout.txt"), stderr_(output_folder / "stderr.txt") {
        std::filesystem::create_directories(output_folder);
        Start(program, arguments, variables);
    }

    /// Waits for the end of the process.
    /// @return The exit code; for a process ended by a signal, 128 + the signal number, as a POSIX shell reports it.
    int Wait() {
#ifdef _WIN32
        return exit_code_;
#else
        if (exit_code_) {
            return *exit_code_;
        }
        const auto deadline = std::chrono::steady_clock::now() + kProcessTimeout;
        int status = 0;
        while (waitpid(pid_, &status, WNOHANG) == 0) {
            if (std::chrono::steady_clock::now() > deadline) {
                kill(pid_, SIGKILL);
                waitpid(pid_, &status, 0);
                ADD_FAILURE() << "the process did not end in time";
                return -1;
            }
            std::this_thread::sleep_for(kPollInterval);
        }
        exit_code_ = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
        return *exit_code_;
#endif
    }

#ifndef _WIN32
    void Signal(const int signal) const { kill(pid_, signal); }
#endif

    [[nodiscard]] std::string Out() const { return engine::test::ReadFile(stdout_); }

    [[nodiscard]] std::string Err() const { return engine::test::ReadFile(stderr_); }

   private:
#ifdef _WIN32
    // Enough for the temporary paths of the tests: no embedded quotes and no trailing backslash.
    static std::string Quoted(const std::string& text) { return "\"" + text + "\""; }

    void Start(const std::string& program, const std::vector<std::string>& arguments, const std::vector<std::string>& variables) {
        // cmd.exe removes the outer quotes of the whole command.
        std::string command = "\"" + Quoted(program);
        for (const std::string& argument : arguments) {
            command += " " + Quoted(argument);
        }
        command += " >" + Quoted(stdout_.u8string()) + " 2>" + Quoted(stderr_.u8string()) + "\"";
        // The process inherits the variables, which are set in this process for its run only. Windows has no empty
        // variables: an empty value removes the variable.
        std::vector<std::pair<std::string, std::optional<std::string>>> previous;
        for (const std::string& variable : variables) {
            const std::string name = variable.substr(0, variable.find('='));
            const char* value = std::getenv(name.c_str());  // NOLINT(concurrency-mt-unsafe): the tests start processes from one thread
            previous.emplace_back(name, value != nullptr ? std::optional<std::string>(value) : std::nullopt);
            _putenv_s(name.c_str(), variable.substr(name.size() + 1).c_str());
        }
        exit_code_ = std::system(command.c_str());
        for (const auto& [name, value] : previous) {
            _putenv_s(name.c_str(), value ? value->c_str() : "");
        }
    }

    int exit_code_ = -1;
#else
    // Without DISPLAY, WAYLAND_DISPLAY and QT_QPA_PLATFORM: vecosim-cli needs no display.
    void Start(const std::string& program, const std::vector<std::string>& arguments, std::vector<std::string> variables) {
        std::vector<std::string> strings {program};
        strings.insert(strings.end(), arguments.begin(), arguments.end());
        std::vector<char*> argv;
        argv.reserve(strings.size() + 1);
        for (std::string& text : strings) {
            argv.push_back(text.data());
        }
        argv.push_back(nullptr);
        // The given variables replace inherited ones of the same name.
        std::vector<std::string> dropped {"DISPLAY=", "WAYLAND_DISPLAY=", "QT_QPA_PLATFORM="};
        for (const std::string& variable : variables) {
            dropped.push_back(variable.substr(0, variable.find('=') + 1));
        }
        std::vector<char*> envp;
        for (char** variable = environ; *variable != nullptr; ++variable) {  // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic): C array
            const std::string text(*variable);
            if (std::none_of(dropped.begin(), dropped.end(), [&text](const std::string& prefix) { return text.rfind(prefix, 0) == 0; })) {
                envp.push_back(*variable);
            }
        }
        for (std::string& variable : variables) {
            envp.push_back(variable.data());
        }
        envp.push_back(nullptr);
        posix_spawn_file_actions_t actions {};
        posix_spawn_file_actions_init(&actions);
        posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, stdout_.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);  // NOLINT(hicpp-signed-bitwise)
        posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, stderr_.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);  // NOLINT(hicpp-signed-bitwise)
        // Default dispositions of SIGINT and SIGTERM, in case the test runner was started with them ignored (vecosim-cli
        // keeps an ignored signal ignored).
        posix_spawnattr_t attributes {};
        posix_spawnattr_init(&attributes);
        sigset_t default_signals {};
        sigemptyset(&default_signals);
        sigaddset(&default_signals, SIGINT);
        sigaddset(&default_signals, SIGTERM);
        posix_spawnattr_setsigdefault(&attributes, &default_signals);
        posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSIGDEF);
        const int result = posix_spawn(&pid_, argv.front(), &actions, &attributes, argv.data(), envp.data());
        posix_spawnattr_destroy(&attributes);
        posix_spawn_file_actions_destroy(&actions);
        if (result != 0) {
            throw std::runtime_error(program + " cannot be started: " + std::to_string(result));
        }
    }

    pid_t pid_ = 0;
    std::optional<int> exit_code_;
#endif

    std::filesystem::path stdout_;
    std::filesystem::path stderr_;
};

}  // namespace vecosim::cli::test

#endif  // VECOSIM_TESTS_CLI_CLI_PROCESS_H_
