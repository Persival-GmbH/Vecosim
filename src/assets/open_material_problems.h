// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_ASSETS_OPEN_MATERIAL_PROBLEMS_H_
#define VECOSIM_ASSETS_OPEN_MATERIAL_PROBLEMS_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "assets/open_material_types.h"
#include "report/report.h"

namespace vecosim::assets {

/**
 * @brief Kinds of problems with OpenMATERIAL 3D files that are reported as one summary each.
 */
enum class OpenMaterialProblem : std::uint8_t {
    kInvalidAssetFile,               ///< An asset (`.xoma`) file cannot be opened or parsed, violates its schema, or cannot be read in an unknown version.
    kUnknownAssetVersion,            ///< An asset (`.xoma`) file states an OpenMATERIAL 3D version Vecosim does not know; it is still used.
    kInvalidMaterialMappingFile,     ///< The same as kInvalidAssetFile for a material mapping (`.xomm`) file.
    kUnknownMaterialMappingVersion,  ///< The same as kUnknownAssetVersion for a material mapping (`.xomm`) file.
    kInvalidMaterialFile,            ///< The same as kInvalidAssetFile for a material (`.xomp`) file.
    kUnknownMaterialVersion          ///< The same as kUnknownAssetVersion for a material (`.xomp`) file.
};

/// Number of OpenMaterialProblem values.
inline constexpr std::size_t kOpenMaterialProblemCount = 6;

/**
 * @brief The reason listed for a file with an unknown OpenMATERIAL 3D version, e.g. "OpenMATERIAL 3D 1.2.0".
 * @param unknown_version The version and the violation of the newest known schema, if any.
 * @return The reason, with the schema violation if there is one.
 */
std::string UnknownVersionReason(const UnknownVersion& unknown_version);

/**
 * @brief Which problem summaries are reported; the others are dropped (settings window, "Warnings" page).
 *
 * Unknown versions belong to the kind of file that states them.
 */
struct OpenMaterialReportFilter {
    bool asset_files = true;             ///< Report invalid asset (`.xoma`) files and their unknown versions.
    bool material_mapping_files = true;  ///< Report invalid material mapping (`.xomm`) files and their unknown versions.
    bool material_files = true;          ///< Report invalid material (`.xomp`) files and their unknown versions.

    /**
     * @param problem A kind of problem.
     * @return True if its summary is reported.
     */
    [[nodiscard]] bool Allows(OpenMaterialProblem problem) const;
};

/**
 * @brief Collects the problems with OpenMATERIAL 3D files of one session and summarizes them per kind.
 *
 * The asset loader's workers add problems as they find them; once the loading has settled, the GUI side takes one
 * summary report per kind with new files (TakeSummaries()). A summary lists at most kMaxListedFiles files, sorted by
 * path, with the reason for each, and says how many more there are. Each file is reported once per session (until
 * ForgetReported(), called when a trace is opened or a run starts), with the first reason added for it: models load lazily
 * as frames need them, so files found after a kind's first summary are reported in a follow-up summary that lists only
 * them ("Further ..."). Files of a kind the filter does not allow stay pending and are reported once it is allowed
 * again. Thread-safe.
 */
class OpenMaterialProblemCollector {
   public:
    /// Most files listed in one summary.
    static constexpr std::size_t kMaxListedFiles = 10;

    /**
     * @brief Adds a problem.
     * @param problem The kind of problem.
     * @param file The affected file, as shown in the summary.
     * @param reason Why the file is invalid.
     */
    void Add(OpenMaterialProblem problem, const std::string& file, const std::string& reason);

    /**
     * @brief Returns the summaries of the files that were added and not reported yet, and marks them as reported.
     *
     * The files of a kind the filter does not allow stay pending.
     *
     * @param filter Which kinds are reported.
     * @return One report per kind with pending files, in the order of OpenMaterialProblem.
     */
    std::vector<report::Report> TakeSummaries(const OpenMaterialReportFilter& filter);

    /**
     * @brief Allows every file to be reported again, e.g. when a new session starts; files not reported yet stay
     * pending. The next summary of each kind is then a first one again, not a follow-up.
     */
    void ForgetReported();

    /**
     * @brief Builds the summary report of one kind of problem.
     * @param problem The kind.
     * @param files The affected files with their reasons; must not be empty.
     * @param follow_up True if files of this kind were reported before; the list is then introduced as further files.
     * @return The report: severity of the kind, source "OpenMATERIAL 3D", the listed files and a hint.
     */
    static report::Report Summarize(OpenMaterialProblem problem, const std::map<std::string, std::string>& files, bool follow_up = false);

   private:
    struct Kind {
        std::map<std::string, std::string> pending;  ///< Reason by file not reported yet, sorted by file.
        std::set<std::string> reported;              ///< Files already reported.
    };

    std::mutex mutex_;
    std::array<Kind, kOpenMaterialProblemCount> kinds_ {};
};

}  // namespace vecosim::assets

#endif  // VECOSIM_ASSETS_OPEN_MATERIAL_PROBLEMS_H_
