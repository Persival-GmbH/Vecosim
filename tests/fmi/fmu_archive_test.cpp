// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "fmi/fmu_archive.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>

#include <gtest/gtest.h>

#include "fmi/load_error.h"
#include "fmi_test_support.h"
#include "support/temp_directory.h"

namespace vecosim::fmi {
namespace {

using test::MinimalModelDescription;
using test::ZipBuilder;

std::string ReadFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

class FmuArchiveTest : public ::testing::Test {
   protected:
    std::filesystem::path WriteFmu(const ZipBuilder& builder, const std::string& name = "model.fmu") const {
        const std::filesystem::path path = temp_.Path() / name;
        builder.WriteTo(path);
        return path;
    }

    // Expects extraction to fail with an Error report whose source is the FMU and whose message contains the text;
    // the target folder must not remain.
    void ExpectRejected(const std::filesystem::path& fmu, const std::string& message_part, const ExtractionLimits& limits = ExtractionLimits()) const {
        const std::filesystem::path target = Target();
        try {
            FmuArchive::Extract(fmu, target, limits);
            FAIL() << "expected a LoadError containing \"" << message_part << "\"";
        } catch (const LoadError& error) {
            EXPECT_EQ(error.Report().severity, report::Severity::kError);
            EXPECT_EQ(error.Report().source, fmu.u8string());
            EXPECT_NE(error.Report().message.find(message_part), std::string::npos) << error.Report().message;
            EXPECT_FALSE(error.Report().hint.empty());
        }
        EXPECT_FALSE(std::filesystem::exists(target));
    }

    [[nodiscard]] std::filesystem::path Target() const { return temp_.Path() / "unpacked"; }

    vecosim::test::TempDirectory temp_;
};

TEST_F(FmuArchiveTest, UnpacksFilesAndFolders) {
    const auto fmu = WriteFmu(ZipBuilder()
                                  .AddFile("modelDescription.xml", MinimalModelDescription())
                                  .AddFile("binaries/linux64/Minimal.so", "binary")
                                  .AddFile("resources/data/values.txt", "1 2 3")
                                  .AddFile("resources/empty/", ""));

    const FmuArchive archive = FmuArchive::Extract(fmu, Target());

    EXPECT_EQ(archive.Root(), std::filesystem::absolute(Target()));
    EXPECT_EQ(archive.FmuFile(), fmu);
    EXPECT_EQ(ReadFile(archive.ModelDescriptionPath()), MinimalModelDescription());
    EXPECT_EQ(ReadFile(archive.Root() / "binaries/linux64/Minimal.so"), "binary");
    EXPECT_EQ(ReadFile(archive.ResourcesDirectory() / "data/values.txt"), "1 2 3");
    EXPECT_TRUE(std::filesystem::is_directory(archive.ResourcesDirectory() / "empty"));
}

TEST_F(FmuArchiveTest, RemovesItsFolderOnDestruction) {
    const auto fmu = WriteFmu(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()));
    {
        const FmuArchive archive = FmuArchive::Extract(fmu, Target());
        EXPECT_TRUE(std::filesystem::exists(Target()));
    }
    EXPECT_FALSE(std::filesystem::exists(Target()));
}

TEST_F(FmuArchiveTest, MovingTransfersTheFolder) {
    const auto fmu = WriteFmu(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()));
    FmuArchive first = FmuArchive::Extract(fmu, Target());
    {
        const FmuArchive second = std::move(first);
        EXPECT_TRUE(std::filesystem::exists(second.ModelDescriptionPath()));
    }
    EXPECT_FALSE(std::filesystem::exists(Target()));
}

TEST_F(FmuArchiveTest, UnpacksEachInstanceIntoItsOwnFolder) {
    const auto fmu = WriteFmu(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()).AddFile("binaries/linux64/Minimal.so", "binary"));

    const FmuArchive first = FmuArchive::Extract(fmu, temp_.Path() / "0_sensor");
    const FmuArchive second = FmuArchive::Extract(fmu, temp_.Path() / "1_sensor");

    EXPECT_NE(first.BinaryPath("Minimal"), second.BinaryPath("Minimal"));
    EXPECT_TRUE(std::filesystem::exists(first.BinaryPath("Minimal", Platform::kLinux64)));
    EXPECT_TRUE(std::filesystem::exists(second.BinaryPath("Minimal", Platform::kLinux64)));
}

TEST_F(FmuArchiveTest, ResolvesBinaryPathsPerPlatform) {
    const auto fmu = WriteFmu(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()));
    const FmuArchive archive = FmuArchive::Extract(fmu, Target());

    EXPECT_EQ(archive.BinaryPath("OSMPDummySensor", Platform::kLinux64), archive.Root() / "binaries" / "linux64" / "OSMPDummySensor.so");
    EXPECT_EQ(archive.BinaryPath("OSMPDummySensor", Platform::kWin64), archive.Root() / "binaries" / "win64" / "OSMPDummySensor.dll");
}

TEST_F(FmuArchiveTest, RejectsModelIdentifiersWithPaths) {
    const auto fmu = WriteFmu(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()));
    const FmuArchive archive = FmuArchive::Extract(fmu, Target());

    EXPECT_THROW((void)archive.BinaryPath("../../evil"), LoadError);
    EXPECT_THROW((void)archive.BinaryPath(""), LoadError);
}

TEST_F(FmuArchiveTest, ResourceLocationIsAFileUri) {
    const auto fmu = WriteFmu(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()));
    const FmuArchive archive = FmuArchive::Extract(fmu, Target());

    const std::string uri = archive.ResourcesUri();

    EXPECT_EQ(uri.rfind("file:///", 0), 0U) << uri;
    EXPECT_EQ(uri.substr(uri.size() - std::string("/unpacked/resources").size()), "/unpacked/resources");
}

TEST_F(FmuArchiveTest, RejectsParentFolderEntries) {
    ExpectRejected(WriteFmu(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()).AddFile("../evil.txt", "x")), "../evil.txt");
    ExpectRejected(WriteFmu(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()).AddFile("resources/../../evil.txt", "x")), "evil.txt");
    EXPECT_FALSE(std::filesystem::exists(temp_.Path() / "evil.txt"));
}

TEST_F(FmuArchiveTest, RejectsAbsoluteEntries) {
    const std::filesystem::path outside = temp_.Path() / "outside.txt";
    ExpectRejected(WriteFmu(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()).AddFile(outside.generic_u8string(), "x")), "outside.txt");
    EXPECT_FALSE(std::filesystem::exists(outside));
}

TEST_F(FmuArchiveTest, RejectsDriveLettersAndBackslashes) {
    ExpectRejected(WriteFmu(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()).AddFile("C:/evil.txt", "x")), "C:/evil.txt");
    ExpectRejected(WriteFmu(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()).AddFile("..\\evil.txt", "x")), "evil.txt");
}

TEST_F(FmuArchiveTest, RejectsSymbolicLinks) {
    ExpectRejected(WriteFmu(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()).AddSymbolicLink("resources/link", "/etc")), "symbolic link");
}

TEST_F(FmuArchiveTest, RejectsArchivesWithTooManyEntries) {
    ExtractionLimits limits;
    limits.max_entries = 2;
    ExpectRejected(WriteFmu(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()).AddFile("a.txt", "a").AddFile("b.txt", "b")), "3 entries", limits);
}

TEST_F(FmuArchiveTest, RejectsArchivesThatAreTooLarge) {
    ExtractionLimits limits;
    limits.max_total_size = 1000;
    ExpectRejected(WriteFmu(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()).AddFile("big.bin", std::string(2000, 'x'))), "limit", limits);
}

TEST_F(FmuArchiveTest, RejectsFilesThatAreNoZipArchives) {
    const std::filesystem::path fmu = temp_.Path() / "broken.fmu";
    std::ofstream(fmu, std::ios::binary) << "This is not a ZIP archive.";
    ExpectRejected(fmu, "not a valid ZIP archive");
}

TEST_F(FmuArchiveTest, RejectsTruncatedArchives) {
    const std::string bytes = ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()).Build();
    const std::filesystem::path fmu = temp_.Path() / "truncated.fmu";
    std::ofstream(fmu, std::ios::binary) << bytes.substr(0, bytes.size() / 2);
    ExpectRejected(fmu, "not a valid ZIP archive");
}

TEST_F(FmuArchiveTest, RejectsArchivesWithoutModelDescription) {
    ExpectRejected(WriteFmu(ZipBuilder().AddFile("binaries/linux64/Minimal.so", "binary")), "no modelDescription.xml");
}

TEST_F(FmuArchiveTest, RejectsMissingFiles) { ExpectRejected(temp_.Path() / "missing.fmu", "cannot be opened"); }

TEST_F(FmuArchiveTest, RefusesToUnpackIntoAFolderWithContent) {
    const auto fmu = WriteFmu(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()));
    std::filesystem::create_directories(Target());
    std::ofstream(Target() / "keep.txt") << "keep";

    EXPECT_THROW(FmuArchive::Extract(fmu, Target()), LoadError);

    EXPECT_EQ(ReadFile(Target() / "keep.txt"), "keep");
}

TEST_F(FmuArchiveTest, UnpacksIntoAnExistingEmptyFolder) {
    const auto fmu = WriteFmu(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()));
    std::filesystem::create_directories(Target());

    const FmuArchive archive = FmuArchive::Extract(fmu, Target());

    EXPECT_TRUE(std::filesystem::exists(archive.ModelDescriptionPath()));
}

TEST_F(FmuArchiveTest, RejectsAFileAndAFolderOfTheSameName) {
    ExpectRejected(WriteFmu(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()).AddFile("resources", "file").AddFile("resources/a.txt", "a")),
                   "as both a file and a folder");
    ExpectRejected(WriteFmu(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()).AddFile("resources/a.txt/", "").AddFile("resources/a.txt", "a")),
                   "as both a file and a folder");
}

TEST_F(FmuArchiveTest, RejectsDuplicateEntries) {
    ExpectRejected(WriteFmu(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()).AddFile("modelDescription.xml", "<other/>")), "more than once");
    ExpectRejected(WriteFmu(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()).AddFile("a//b.txt", "1").AddFile("a/./b.txt", "2")), "more than once");
}

TEST_F(FmuArchiveTest, AcceptsFoldersListedTwice) {
    const auto fmu =
        WriteFmu(ZipBuilder().AddFile("resources/", "").AddFile("resources/a.txt", "a").AddFile("resources/", "").AddFile("modelDescription.xml", MinimalModelDescription()));

    EXPECT_NO_THROW(FmuArchive::Extract(fmu, Target()));
}

TEST_F(FmuArchiveTest, RejectsNamesThatMinizWouldTruncate) {
    ExpectRejected(WriteFmu(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()).AddFile("resources/" + std::string(600, 'a'), "a")), "longer than");
}

TEST_F(FmuArchiveTest, RejectsEntriesLargerThanDeclared) {
    ExpectRejected(WriteFmu(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()).AddFile("data.bin", std::string(1000, 'x')).WithDeclaredSize(10)),
                   "cannot be unpacked");
}

TEST_F(FmuArchiveTest, RejectsHugeModelDescriptions) {
    ExtractionLimits limits;
    limits.max_model_description_size = 100;
    ExpectRejected(WriteFmu(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription())), "model description is larger", limits);
}

TEST_F(FmuArchiveTest, ShowsUnsafeNamesWithoutControlCharacters) {
    const auto fmu = WriteFmu(ZipBuilder().AddFile("modelDescription.xml", MinimalModelDescription()).AddFile("evil\n../x", "x"));
    try {
        FmuArchive::Extract(fmu, Target());
        FAIL() << "expected a LoadError";
    } catch (const LoadError& error) {
        EXPECT_EQ(error.Report().message.find('\n'), std::string::npos);
        EXPECT_NE(error.Report().message.find("evil?../x"), std::string::npos) << error.Report().message;
    }
}

}  // namespace
}  // namespace vecosim::fmi
