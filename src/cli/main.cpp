// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// vecosim-cli: runs co-simulation systems without a GUI. The work is done in cli_app.cpp; this file only
// connects it to the process: arguments, console streams, Ctrl+C and the environment.

#include <cstdlib>
#include <exception>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
// clang-format off: <windows.h> must come first.
#include <windows.h>
#include <shellapi.h>
// clang-format on
#endif

#include "cli/cli_app.h"
#include "cli/interrupt.h"

#ifdef _WIN32
// Prefer the dedicated GPU on systems with several GPUs, for GPU-based FMUs: the NVIDIA and AMD drivers look for
// these exports in the executable.
extern "C" {
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables): names and types are fixed by the drivers.
__declspec(dllexport) unsigned long NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)
}
#endif

namespace {

// The arguments without the program name, as UTF-8. Windows passes main() the arguments in the ANSI code page, which
// cannot hold every path, so they are read in UTF-16 there.
std::vector<std::string> Utf8Arguments([[maybe_unused]] const int argc, [[maybe_unused]] char* argv[]) {
    std::vector<std::string> arguments;
#ifdef _WIN32
    int count = 0;
    LPWSTR* wide = CommandLineToArgvW(GetCommandLineW(), &count);
    if (wide == nullptr) {
        return arguments;
    }
    for (int index = 1; index < count; ++index) {
        const int size = WideCharToMultiByte(CP_UTF8, 0, wide[index], -1, nullptr, 0, nullptr, nullptr);
        std::string argument(size > 0 ? static_cast<std::size_t>(size - 1) : 0, '\0');
        if (size > 1) {
            WideCharToMultiByte(CP_UTF8, 0, wide[index], -1, argument.data(), size, nullptr, nullptr);
        }
        arguments.push_back(std::move(argument));
    }
    LocalFree(wide);
#else
    for (int index = 1; index < argc; ++index) {
        arguments.emplace_back(argv[index]);  // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic): argv is a C array
    }
#endif
    return arguments;
}

}  // namespace

int main(int argc, char* argv[]) {
#ifdef _WIN32
    // The messages are UTF-8.
    SetConsoleOutputCP(CP_UTF8);
#endif
    try {
        vecosim::cli::CliEnvironment environment;
        environment.out = &std::cout;
        environment.err = &std::cerr;
        environment.stop_requested = &vecosim::cli::InstallInterruptHandler();
        environment.lookup = [](const char* name) { return std::getenv(name); };
        environment.install_crash_handler = true;
        environment.set_parent_death_signal = true;
        return vecosim::cli::RunCommandLine(Utf8Arguments(argc, argv), environment);
    } catch (const std::exception& error) {
        // Last resort outside the reporter, which may not exist yet or be the cause.
        std::cerr << "[Error] vecosim-cli: " << error.what() << " Hint: Report this problem together with the log file.\n";
    } catch (...) {
        std::cerr << "[Error] vecosim-cli: An unknown error occurred. Hint: Report this problem together with the log file.\n";
    }
    return vecosim::cli::kExitRunFailed;
}
