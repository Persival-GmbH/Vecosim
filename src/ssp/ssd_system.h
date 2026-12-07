// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_SSP_SSD_SYSTEM_H_
#define VECOSIM_SSP_SSD_SYSTEM_H_

#include <filesystem>
#include <string>

#include "cosim/rational.h"
#include "cosim/system_model.h"
#include "report/reporter.h"
#include "ssp/ssd_document.h"

namespace vecosim::ssp {

/**
 * @brief Derives the model the scheduler runs from a document: numbers are parsed, paths become filesystem paths.
 * @param document The document.
 * @param source Report source for errors, usually the SSD file.
 * @return The system model.
 * @throws cosim::ConfigurationError with the first Error of ValidateDocument(), if any.
 */
cosim::SystemModel ToSystemModel(const SsdDocument& document, const std::string& source);

/**
 * @brief Creates a document from a system model, e.g. for a system built in code.
 *
 * Each node gets the ports its connections use, in connection order. Numbers are formatted canonically: step sizes as
 * rationals ("1/30"), times as exact decimals where possible ("0.05"), other numbers in their shortest form that
 * reads back to the same double.
 *
 * @param model The system model.
 * @return The document.
 */
SsdDocument FromSystemModel(const cosim::SystemModel& model);

/**
 * @brief Formats a time for an `xs:double` attribute: exact if the number has a finite decimal form ("1/4" ->
 * "0.25"), else the shortest double text ("1/3" -> "0.3333333333333333").
 * @param value The time.
 * @return The text.
 */
std::string FormatDecimal(const cosim::Rational& value);

/**
 * @brief Formats a double in its shortest form that reads back to the same value, e.g. "135" or "0.1".
 * @param value A finite value.
 * @return The text.
 */
std::string FormatDouble(double value);

/**
 * @brief Reads an SSD file into a system model; see ReadSsdDocument() and ToSystemModel().
 * @param ssd The SSD file.
 * @param reporter Receives the problems.
 * @return The system model with absolute paths.
 * @throws cosim::ConfigurationError if the file cannot be read or has Errors.
 */
cosim::SystemModel ReadSsd(const std::filesystem::path& ssd, report::Reporter& reporter);

/**
 * @brief Writes a system model to an SSD file; see FromSystemModel() and WriteSsdDocument().
 *
 * Unlike WriteSsdDocument(), the system is validated first, so that a model built in code cannot produce a file that
 * cannot be read back (e.g. with an infinite number or two nodes of the same name).
 *
 * @param model The system model.
 * @param ssd The SSD file.
 * @throws cosim::ConfigurationError with the first Error of ValidateDocument(), or if a path has no relative form.
 * @throws cosim::ReportedError if the file cannot be written.
 */
void WriteSsd(const cosim::SystemModel& model, const std::filesystem::path& ssd);

}  // namespace vecosim::ssp

#endif  // VECOSIM_SSP_SSD_SYSTEM_H_
