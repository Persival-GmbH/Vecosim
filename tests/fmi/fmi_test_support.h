// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_TESTS_FMI_FMI_TEST_SUPPORT_H_
#define VECOSIM_TESTS_FMI_FMI_TEST_SUPPORT_H_

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "miniz.h"

#include "report/reporter.h"
#include "support/collecting_reporter.h"

namespace vecosim::fmi::test {

/// Folder of the model description fixtures.
inline std::filesystem::path TestDataDirectory() { return VECOSIM_FMI_TEST_DATA_DIR; }

/// @return The FMI 2.0 Reference FMU of a model, e.g. "Dahlquist" (built in tests/fmus).
inline std::filesystem::path ReferenceFmu(const std::string& model) { return std::filesystem::path(VECOSIM_REFERENCE_FMI2_DIR) / (model + ".fmu"); }

/// @return The FMI 3.0 Reference FMU of a model.
inline std::filesystem::path ReferenceFmi3Fmu(const std::string& model) { return std::filesystem::path(VECOSIM_REFERENCE_FMI3_DIR) / (model + ".fmu"); }

/// @return A variant of Vecosim's test FMU: "VecosimTestFmu" or "VecosimTestFmuWithoutDoStep".
inline std::filesystem::path TestFmu(const std::string& name) { return std::filesystem::path(VECOSIM_TEST_FMU_DIR) / (name + ".fmu"); }

/// Reads a fixture from tests/data/fmi as text.
inline std::string ReadTestFile(const std::string& name) {
    std::ifstream file(TestDataDirectory() / name, std::ios::binary);
    if (!file) {
        throw std::runtime_error("missing test file " + name);
    }
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

using vecosim::test::CollectingReporter;
using vecosim::test::CollectingSink;

/**
 * @brief Builds ZIP archives in memory with miniz, including entries that miniz itself refuses to write (absolute
 * names) and symbolic links, to test the extraction guards.
 */
class ZipBuilder {
   public:
    /// Adds a file. A name starting with "/" is written under a placeholder and patched afterwards.
    ZipBuilder& AddFile(const std::string& name, const std::string& content) {
        entries_.push_back(Entry {name, content, false});
        return *this;
    }

    /// Adds a symbolic link entry (Unix mode in the external attributes) pointing to target.
    ZipBuilder& AddSymbolicLink(const std::string& name, const std::string& target) {
        entries_.push_back(Entry {name, target, true});
        return *this;
    }

    /// Declares a wrong uncompressed size for the last added entry in the central directory (a forged header).
    ZipBuilder& WithDeclaredSize(const std::uint32_t size) {
        entries_.back().declared_size = size;
        return *this;
    }

    /// @return The archive bytes.
    std::string Build() const {
        mz_zip_archive zip {};
        if (mz_zip_writer_init_heap(&zip, 0, 0) == MZ_FALSE) {
            throw std::runtime_error("mz_zip_writer_init_heap failed");
        }
        for (const Entry& entry : entries_) {
            const std::string stored_name = StoredName(entry.name);
            if (mz_zip_writer_add_mem(&zip, stored_name.c_str(), entry.content.data(), entry.content.size(), MZ_DEFAULT_COMPRESSION) == MZ_FALSE) {
                mz_zip_writer_end(&zip);
                throw std::runtime_error("mz_zip_writer_add_mem failed for " + entry.name);
            }
        }
        void* buffer = nullptr;
        std::size_t size = 0;
        if (mz_zip_writer_finalize_heap_archive(&zip, &buffer, &size) == MZ_FALSE) {
            mz_zip_writer_end(&zip);
            throw std::runtime_error("mz_zip_writer_finalize_heap_archive failed");
        }
        // The finalized buffer belongs to the caller.
        std::string bytes(static_cast<const char*>(buffer), size);
        mz_free(buffer);
        mz_zip_writer_end(&zip);
        for (const Entry& entry : entries_) {
            Patch(bytes, entry);
        }
        return bytes;
    }

    /// Writes the archive to a file.
    void WriteTo(const std::filesystem::path& path) const {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        const std::string bytes = Build();
        file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    }

   private:
    struct Entry {
        std::string name;
        std::string content;
        bool is_symbolic_link = false;
        std::optional<std::uint32_t> declared_size;
    };

    static constexpr char kPlaceholder = '#';
    static constexpr std::size_t kCentralHeaderSize = 46;
    static constexpr std::size_t kVersionMadeByOffset = 4;
    static constexpr std::size_t kNameLengthOffset = 28;
    static constexpr std::size_t kExternalAttributesOffset = 38;
    static constexpr std::size_t kUncompressedSizeOffset = 24;

    static std::string StoredName(const std::string& name) { return !name.empty() && name.front() == '/' ? kPlaceholder + name.substr(1) : name; }

    static std::uint16_t ReadUint16(const std::string& bytes, const std::size_t offset) {
        return static_cast<std::uint16_t>(static_cast<unsigned char>(bytes.at(offset)) | (static_cast<unsigned>(static_cast<unsigned char>(bytes.at(offset + 1))) << 8U));
    }

    static void WriteUint(std::string& bytes, const std::size_t offset, const std::uint32_t value, const std::size_t size) {
        for (std::size_t i = 0; i < size; ++i) {
            bytes.at(offset + i) = static_cast<char>((value >> (8U * i)) & 0xFFU);
        }
    }

    // Restores names starting with "/" in the local and central headers and marks symbolic links in the central
    // directory.
    static void Patch(std::string& bytes, const Entry& entry) {
        const std::string stored_name = StoredName(entry.name);
        if (stored_name != entry.name) {
            for (std::size_t position = bytes.find(stored_name); position != std::string::npos; position = bytes.find(stored_name, position + 1)) {
                bytes.at(position) = '/';
            }
        }
        if (!entry.is_symbolic_link && !entry.declared_size) {
            return;
        }
        const std::string signature("PK\x01\x02", 4);
        for (std::size_t position = bytes.find(signature); position != std::string::npos; position = bytes.find(signature, position + 1)) {
            const std::size_t name_length = ReadUint16(bytes, position + kNameLengthOffset);
            if (bytes.compare(position + kCentralHeaderSize, name_length, entry.name) == 0) {
                constexpr std::uint32_t kUnixHost = 3U << 8U;
                constexpr std::uint32_t kSymbolicLinkMode = 0120777U;
                if (entry.is_symbolic_link) {
                    WriteUint(bytes, position + kVersionMadeByOffset, kUnixHost | 20U, 2);
                    WriteUint(bytes, position + kExternalAttributesOffset, kSymbolicLinkMode << 16U, 4);
                }
                if (entry.declared_size) {
                    WriteUint(bytes, position + kUncompressedSizeOffset, *entry.declared_size, 4);
                }
            }
        }
    }

    std::vector<Entry> entries_;
};

/// A minimal model description of an FMU with one OSMP output, for archive tests.
inline std::string MinimalModelDescription(const std::string& model_identifier = "Minimal") {
    return R"(<?xml version="1.0" encoding="UTF-8"?>
<fmiModelDescription fmiVersion="2.0" modelName="Minimal" guid="{00000000-0000-0000-0000-000000000001}">
  <CoSimulation modelIdentifier=")" +
           model_identifier + R"("/>
  <ModelVariables>
    <ScalarVariable name="OSMPSensorViewOut.base.lo" valueReference="0" causality="output" variability="discrete"><Integer start="0"/></ScalarVariable>
    <ScalarVariable name="OSMPSensorViewOut.base.hi" valueReference="1" causality="output" variability="discrete"><Integer start="0"/></ScalarVariable>
    <ScalarVariable name="OSMPSensorViewOut.size" valueReference="2" causality="output" variability="discrete"><Integer start="0"/></ScalarVariable>
  </ModelVariables>
</fmiModelDescription>
)";
}

}  // namespace vecosim::fmi::test

#endif  // VECOSIM_TESTS_FMI_FMI_TEST_SUPPORT_H_
