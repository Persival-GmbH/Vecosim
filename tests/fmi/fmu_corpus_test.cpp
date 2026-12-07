// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// Reads the interfaces of a local collection of FMUs (e.g. those of OpenMCx systems) without unpacking them, if the
// environment variable VECOSIM_FMU_CORPUS names its folder; skipped otherwise. The files are not part of the repository.

#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <system_error>

#include <gtest/gtest.h>

#include "fmi/fmu_interface.h"
#include "fmi/load_error.h"

namespace vecosim::fmi {
namespace {

TEST(FmuCorpusTest, ReadsEveryInterfaceWithoutUnpacking) {
    const char* corpus = std::getenv("VECOSIM_FMU_CORPUS");  // NOLINT(concurrency-mt-unsafe): read once, before any thread starts.
    if (corpus == nullptr || *corpus == '\0') {
        GTEST_SKIP() << "Set VECOSIM_FMU_CORPUS to a folder with FMUs to run this test.";
    }
    std::size_t read = 0;
    std::size_t rejected = 0;
    std::error_code folder_error;
    const std::filesystem::recursive_directory_iterator files(corpus, folder_error);
    ASSERT_FALSE(folder_error) << "VECOSIM_FMU_CORPUS: " << folder_error.message();
    for (const auto& entry : files) {
        if (!entry.is_regular_file() || entry.path().extension() != ".fmu") {
            continue;
        }
        try {
            const FmuInterface fmu = ReadFmuInterface(entry.path());
            ++read;
            std::cout << entry.path().filename().u8string() << ": " << fmu.model_name << ", " << fmu.ports.size() << " ports, " << fmu.parameters.size() << " parameters, step "
                      << fmu.default_step_size.value_or("-") << (fmu.has_binary_for_platform ? "" : ", no binary for this platform") << "\n";
            for (const report::Report& problem : fmu.problems) {
                EXPECT_FALSE(problem.message.empty());
                std::cout << "  " << report::ToString(problem.severity) << ": " << problem.message << "\n";
            }
        } catch (const LoadError& error) {
            ++rejected;
            EXPECT_FALSE(error.Report().hint.empty()) << entry.path();
            std::cout << entry.path().filename().u8string() << ": rejected: " << error.Report().message << "\n";
        }
    }
    std::cout << "FMU corpus: " << read << " read, " << rejected << " rejected\n";
    EXPECT_GT(read + rejected, 0U);
}

}  // namespace
}  // namespace vecosim::fmi
