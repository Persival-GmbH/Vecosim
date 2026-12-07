// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_EDITOR_PROPERTY_VALUES_H_
#define VECOSIM_EDITOR_PROPERTY_VALUES_H_

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "editor/parameter_table.h"
#include "ssp/ssd_document.h"

/**
 * @file
 * @brief What the properties panel accepts as text: the checks of step sizes and times, and
 * the rules that turn the text typed into a parameter's value field into an edit. Values are committed on Enter or focus
 * loss as one undo step; text that does not fit is not committed and the field shows why.
 */

namespace vecosim::editor {

/// The result of checking a step size text.
struct StepSizeCheck {
    bool valid = false;   ///< The text can be committed.
    std::string problem;  ///< Why not, for the field's tooltip; empty if valid.
    std::string rate;     ///< The rate of a valid non-empty step size, e.g. "10 Hz"; empty otherwise.
};

/**
 * @brief Checks the text of a step size field: seconds as a decimal or a fraction, or empty for the FMU's
 * default. Surrounding spaces are ignored.
 * @param text E.g. "0.1", "1/30" or "".
 * @return The check; "0", "-1" and "abc" are not valid.
 */
StepSizeCheck CheckStepSize(std::string_view text);

/**
 * @brief Checks the text of a time field of the system settings (start or end time): seconds as a number;
 * empty for none. Surrounding spaces are ignored.
 * @param text The text.
 * @return Why it is not a time; no value if it is.
 */
std::optional<std::string> TimeProblem(std::string_view text);

/**
 * @brief Removes spaces, tabs and line breaks at both ends of a text.
 * @param text The text.
 * @return The trimmed text.
 */
std::string Trimmed(std::string_view text);

/**
 * @brief Makes a path typed into a field absolute: an absolute path stays, a relative one is taken relative to the
 * system's folder; the result is in generic format with forward slashes, as paths are kept in memory.
 * @param text The path as typed, already trimmed; must not be empty.
 * @param base_directory The folder of the SSD file; empty for a system not saved yet.
 * @return The absolute path; no value for a relative path without a folder to resolve it against.
 */
std::optional<std::string> AbsolutePath(const std::string& text, const std::filesystem::path& base_directory);

/// What committing a parameter's text does.
enum class CommitAction : std::uint8_t {
    kNone,     ///< Nothing changes: the text is the value that applies already.
    kSet,      ///< Set the value (SetParameter(), and SetPathParameter() for a path).
    kReset,    ///< Remove the value, so that the FMU's default applies (ResetParameter()).
    kInvalid,  ///< The text does not fit the parameter; it is not committed.
};

/// The edit that committing a parameter's text makes.
struct ParameterCommit {
    CommitAction action = CommitAction::kNone;            ///< What to do.
    ssp::ParameterType type = ssp::ParameterType::kReal;  ///< kSet: the value type.
    std::string value;                                    ///< kSet: the value; a path is absolute (generic format).
    bool is_path = false;                                 ///< kSet: whether the value is a path.
    std::string problem;                                  ///< kInvalid: why, for the field's tooltip.
};

/**
 * @brief Decides what the text typed into a parameter's value field does:
 * - Real, Integer (also Enumeration) and Boolean: surrounding spaces are ignored; a text that is not of the type is
 *   invalid; empty text resets a set value (and changes nothing without one).
 * - String: the text is taken as typed; for a path parameter (set as path in the SSD, or, without a value yet,
 *   suggested by the FMU's name and default) it is made absolute (AbsolutePath()), and empty text resets it.
 * - Text equal to the value that applies changes nothing: a default is not turned into a set value by confirming it.
 * @param row The parameter's row.
 * @param text The text typed.
 * @param base_directory The folder of the SSD file; empty for a system not saved yet.
 * @return The commit.
 */
ParameterCommit CommitParameterText(const ParameterRow& row, std::string_view text, const std::filesystem::path& base_directory);

/**
 * @brief Tells whether a path parameter names a folder rather than a file, to choose the browse dialog: its name ends
 * in "folder", "dir" or "directory".
 * @param name The parameter name.
 * @return True for a folder.
 */
bool IsFolderParameter(std::string_view name);

}  // namespace vecosim::editor

#endif  // VECOSIM_EDITOR_PROPERTY_VALUES_H_
