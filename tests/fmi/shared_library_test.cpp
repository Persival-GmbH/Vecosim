// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "fmi/shared_library.h"

#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "fmi/fmu_archive.h"
#include "fmi/load_error.h"
#include "fmi_test_support.h"
#include "support/temp_directory.h"

namespace vecosim::fmi {
namespace {

class SharedLibraryTest : public ::testing::Test {
   protected:
    // Unpacks the Dahlquist Reference FMU into a folder of its own and returns the path of its binary.
    std::filesystem::path UnpackDahlquist(const std::string& folder) {
        archives_.push_back(FmuArchive::Extract(test::ReferenceFmu("Dahlquist"), temp_.Path() / folder));
        return archives_.back().BinaryPath("Dahlquist");
    }

    vecosim::test::TempDirectory temp_;
    std::vector<FmuArchive> archives_;
};

TEST_F(SharedLibraryTest, LoadsALibraryAndFindsItsSymbols) {
    const SharedLibrary library = SharedLibrary::Load(UnpackDahlquist("a"), "Dahlquist.fmu");
    EXPECT_NE(library.Symbol("fmi2DoStep"), nullptr);
    EXPECT_EQ(library.Symbol("fmi2NoSuchFunction"), nullptr);
}

TEST_F(SharedLibraryTest, CopiesAtDifferentPathsAreSeparateImages) {
    // The basis of per-instance extraction: each copy has its own code and global state, so instances of an FMU with global state such as esmini do not share it.
    const SharedLibrary first = SharedLibrary::Load(UnpackDahlquist("first"), "Dahlquist.fmu");
    const SharedLibrary second = SharedLibrary::Load(UnpackDahlquist("second"), "Dahlquist.fmu");
    EXPECT_NE(first.Symbol("fmi2DoStep"), second.Symbol("fmi2DoStep"));
}

TEST_F(SharedLibraryTest, TheSamePathGivesTheSameImage) {
    const std::filesystem::path path = UnpackDahlquist("same");
    const SharedLibrary first = SharedLibrary::Load(path, "Dahlquist.fmu");
    const SharedLibrary second = SharedLibrary::Load(path, "Dahlquist.fmu");
    EXPECT_EQ(first.Symbol("fmi2DoStep"), second.Symbol("fmi2DoStep"));
}

TEST_F(SharedLibraryTest, MovesTheOwnership) {
    SharedLibrary library = SharedLibrary::Load(UnpackDahlquist("moved"), "Dahlquist.fmu");
    void* const symbol = library.Symbol("fmi2DoStep");
    SharedLibrary moved = std::move(library);
    EXPECT_EQ(moved.Symbol("fmi2DoStep"), symbol);
    EXPECT_EQ(library.Symbol("fmi2DoStep"), nullptr);  // NOLINT(bugprone-use-after-move,clang-analyzer-cplusplus.Move): the moved-from state is defined.
    library = std::move(moved);
    EXPECT_EQ(library.Symbol("fmi2DoStep"), symbol);
}

TEST_F(SharedLibraryTest, ReportsLibrariesThatCannotBeLoaded) {
    const std::filesystem::path missing = temp_.Path() / "missing.so";
    try {
        static_cast<void>(SharedLibrary::Load(missing, "model.fmu"));
        FAIL() << "expected a LoadError";
    } catch (const LoadError& error) {
        EXPECT_EQ(error.Report().severity, report::Severity::kError);
        EXPECT_EQ(error.Report().source, "model.fmu");
        EXPECT_NE(error.Report().message.find("missing.so cannot be loaded"), std::string::npos) << error.Report().message;
        EXPECT_FALSE(error.Report().hint.empty());
    }
}

TEST_F(SharedLibraryTest, RejectsRelativePaths) { EXPECT_THROW(static_cast<void>(SharedLibrary::Load("binaries/model.so", "model.fmu")), LoadError); }

TEST_F(SharedLibraryTest, ReportsFilesThatAreNoLibraries) {
    const std::filesystem::path text = temp_.Path() / "text.so";
    std::ofstream(text) << "not a library";
    EXPECT_THROW(static_cast<void>(SharedLibrary::Load(text, "model.fmu")), LoadError);
}

}  // namespace
}  // namespace vecosim::fmi
