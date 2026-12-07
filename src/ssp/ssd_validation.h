// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_SSP_SSD_VALIDATION_H_
#define VECOSIM_SSP_SSD_VALIDATION_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "report/report.h"
#include "ssp/ssd_document.h"

namespace vecosim::ssp {

/**
 * @brief Parses an `xs:double` as written in an SSD, e.g. "135", "-1.5e3" or "+0.25".
 * @param text The text.
 * @return The finite value, or no value for other text, INF and NaN.
 */
std::optional<double> ParseReal(std::string_view text);

/**
 * @brief Parses an `xs:int` as written in an SSD.
 * @param text The text, e.g. "42" or "+42".
 * @return The value, or no value for other text or a value outside 32 bits.
 */
std::optional<std::int32_t> ParseInteger(std::string_view text);

/**
 * @brief Parses an `xs:boolean`.
 * @param text "true", "false", "1" or "0".
 * @return The value, or no value for other text.
 */
std::optional<bool> ParseBoolean(std::string_view text);

/**
 * @brief A validation problem with the part of the document it concerns, so that it can be shown there.
 *
 * The subject fields that do not apply are empty: a problem of the experiment has none; a problem of a component names
 * the component and, if it concerns one, its port or parameter; a problem of a connection gives its index and, for an
 * input with more than one connection, also the input's component and port.
 */
struct ValidationIssue {
    report::Report report;                  ///< The problem.
    std::string component;                  ///< Name of the component concerned; may be empty.
    std::string port;                       ///< Name of the port concerned; may be empty.
    std::string parameter;                  ///< Name of the parameter concerned; may be empty.
    std::optional<std::size_t> connection;  ///< Index into SsdDocument::connections, for problems of a connection.
};

/**
 * @brief Checks a document like ValidateDocument() and returns the problems with their subjects.
 * @param document The document.
 * @param source Report source, usually the SSD file.
 * @return The problems in document order; empty if the document can run.
 */
std::vector<ValidationIssue> ValidateDocumentIssues(const SsdDocument& document, const std::string& source);

/**
 * @brief Checks a document for everything that prevents running it as a Vecosim system.
 *
 * Every problem is an Error with a hint, except where noted:
 * - component names that are empty or not unique; FMUs without a source;
 * - ports: duplicate names; a trace writer with other ports than the input "OSMPIn" (no input at all is a
 *   Warning); a visualizer with other ports than inputs "OSMPIn[n]"; more than one visualizer; a ground-truth input that is
 *   not an input of the visualizer, or on another component;
 * - connections to unknown components or ports, from an input or to an output, and more than one connection into an
 *   input (fan-in);
 * - numbers that cannot be parsed: step sizes (also not positive), start and stop time (stop not after start), the
 *   geometry and parameter values; duplicate parameters; path parameters that are not String parameters.
 *
 * @param document The document.
 * @param source Report source, usually the SSD file.
 * @return The problems in document order; empty if the document can run.
 */
std::vector<report::Report> ValidateDocument(const SsdDocument& document, const std::string& source);

}  // namespace vecosim::ssp

#endif  // VECOSIM_SSP_SSD_VALIDATION_H_
