// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_SSP_SSD_WRITER_H_
#define VECOSIM_SSP_SSD_WRITER_H_

#include <filesystem>
#include <string>
#include <string_view>

#include "ssp/ssd_document.h"

namespace vecosim::ssp {

/**
 * @brief Formats a document as an SSD (SSP 1.0) with stable output.
 *
 * - Fixed element and attribute order, 2-space indentation, `\n` line endings, no generationDateAndTime.
 * - Numbers are written as stored in the document, i.e. as originally read.
 * - Each OSMP port becomes three `ssc:Integer` connectors and each connection three SSD connections, in the order
 *   base.lo, base.hi, size.
 * - FMU sources and path parameters are written relative to the SSD folder with forward slashes, those
 *   outside it as absolute paths if SsdDocument::absolute_outside_paths is set;
 *   built-in nodes get their type and URN source; Vecosim's settings go into `de.persival.vecosim`
 *   annotations, among them the end type and the pacing mode of the default experiment.
 * - Content kept from other tools (ForeignContent) is written back at fixed places: attributes
 *   after Vecosim's own, connector, parameter and connection children inside their element, other tools' annotations
 *   after Vecosim's annotation, and further elements where the SSP schema puts them (e.g. `ssd:SystemGeometry` after the
 *   connections), otherwise at the end of their parent. The first save of another tool's file reformats it; the result
 *   is stable from then on.
 *
 * The document is not validated, so an unfinished system can be saved.
 *
 * @param document The document.
 * @param ssd_directory The absolute folder the SSD is written to (generic format, see SsdDirectory()).
 * @param source Report source for errors, usually the SSD file.
 * @return The file content (UTF-8).
 * @throws cosim::ConfigurationError if a path that is written relative has no relative form, e.g. because it is on
 * another drive.
 */
std::string FormatSsd(const SsdDocument& document, std::string_view ssd_directory, const std::string& source);

/**
 * @brief Writes a document to an SSD file.
 *
 * The content is written to a temporary file next to the target first and then renamed, so an existing file is not
 * left half-written.
 *
 * @param document The document.
 * @param ssd The SSD file.
 * @throws cosim::ConfigurationError as FormatSsd().
 * @throws cosim::ReportedError if the file cannot be written.
 */
void WriteSsdDocument(const SsdDocument& document, const std::filesystem::path& ssd);

}  // namespace vecosim::ssp

#endif  // VECOSIM_SSP_SSD_WRITER_H_
