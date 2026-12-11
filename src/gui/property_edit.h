// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_GUI_PROPERTY_EDIT_H_
#define VECOSIM_GUI_PROPERTY_EDIT_H_

#include <cstdint>
#include <functional>

#include <QString>

#include "ssp/ssd_document.h"

namespace vecosim::gui {

/// An edit of the open system, usually a lambda around a function of editor/system_edits.h.
using DocumentEdit = std::function<ssp::SsdDocument(const ssp::SsdDocument& document)>;

/**
 * @brief Applies an edit as one undo step (the Orchestration tab's SystemEditor).
 * @return Empty on success; otherwise why the edit cannot be made, with its hint.
 */
using EditHandler = std::function<QString(const DocumentEdit& edit, const QString& label)>;

/// What a path dialog asks for.
enum class PathKind : std::uint8_t {
    kFile,    ///< Any existing file.
    kFolder,  ///< A folder.
    kFmu,     ///< An `.fmu` file.
    kTrace,   ///< An OSI trace file to play: `.osi` or `.mcap`.
};

/**
 * @brief Asks the user for a path, a native file dialog by default; replaced in tests.
 * @return The absolute path; empty if cancelled.
 */
using PathAsker = std::function<QString(PathKind kind, const QString& title, const QString& start)>;

}  // namespace vecosim::gui

#endif  // VECOSIM_GUI_PROPERTY_EDIT_H_
