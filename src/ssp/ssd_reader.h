// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_SSP_SSD_READER_H_
#define VECOSIM_SSP_SSD_READER_H_

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "report/report.h"
#include "report/reporter.h"
#include "ssp/ssd_document.h"

namespace vecosim::ssp {

/// Result of parsing an SSD.
struct SsdReadResult {
    std::optional<SsdDocument> document;  ///< The document; no value if at least one report is an Error.
    std::vector<report::Report> reports;  ///< Every problem found, in file order, each with a hint.
};

/**
 * @brief Parses an SSD (SSP 1.0) into the subset Vecosim supports.
 *
 * - Elements are matched by namespace, whatever prefixes the file uses.
 * - OSMP ports: the three `ssc:Integer` connectors `<port>.base.lo`, `.base.hi` and `.size` form one port; the three
 *   connections between two ports form one connection (the convention of OpenMCx and easySSP). Incomplete or mixed triples and
 *   crossed or incomplete connections (e.g. `base.lo` to `base.hi`) are Errors.
 * - Other connectors (e.g. Real or Boolean signals, SSP 2.0 Binary connectors) are ignored with a Warning, and are an
 *   Error if connected.
 * - Component types: FMUs and Vecosim's built-in nodes; nested systems, SSP references, signal dictionaries and
 *   unknown types are Errors. ModelExchange is an Error.
 * - Paths: FMU sources and path parameters are resolved against the SSD folder; an absolute path is accepted, and one
 *   outside the SSD folder sets SsdDocument::absolute_outside_paths, so saving keeps such paths absolute. A trace writer's "output_folder" is always a path.
 * - Settings from Vecosim's annotation `de.persival.vecosim` (step size, path parameters, exclusion from parallel execution, end type, pacing, execution mode), else
 *   from OpenMCx's annotations (`com.avl.model.connect.ssp.task@endType`). Step size of an FMU: Vecosim's `stepSize`,
 *   else OpenMCx's `com.avl.model.connect.ssp.component@deltaTime`, else OpenMCx's common `task@deltaTime` (reported
 *   once as Info), else none, so the FMU's default applies. The text is kept as the component's step size.
 * - Finally ValidateDocument() checks the result.
 *
 * - Content Vecosim does not interpret is kept for writing it back: other tools' annotations
 *   (OpenMCx's are also read as above), connector, connection and system geometry, descriptions and other attributes,
 *   connectors that are not OSMP ports, connections between OSMP configuration variables, and further SSP elements, each
 *   as XML with the namespace declarations it needs (ForeignContent). Dropped are XML comments (noted in
 *   SsdDocument::had_comments), generationDateAndTime, prefixed attributes such as xsi:schemaLocation, and system
 *   parameter bindings without any parameter.
 *
 * Paths are resolved against @p ssd_directory, which must be absolute.
 *
 * @param xml The content of the SSD file.
 * @param ssd_directory The absolute folder of the SSD (generic format, see SsdDirectory()), for relative paths.
 * @param source Report source, usually the SSD file.
 * @return The document and the reports.
 */
SsdReadResult ParseSsd(std::string_view xml, std::string_view ssd_directory, const std::string& source);

/**
 * @brief Reads an SSD file.
 *
 * Every problem of ParseSsd() is submitted to the reporter, with the file as source.
 *
 * @param ssd The SSD file.
 * @param reporter Receives the problems.
 * @return The document.
 * @throws cosim::ConfigurationError if the file cannot be read, or carrying a summary if ParseSsd() found Errors
 *         (those were submitted already).
 */
SsdDocument ReadSsdDocument(const std::filesystem::path& ssd, report::Reporter& reporter);

}  // namespace vecosim::ssp

#endif  // VECOSIM_SSP_SSD_READER_H_
