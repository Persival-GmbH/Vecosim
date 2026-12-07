// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_EDITOR_SYSTEM_EDITOR_H_
#define VECOSIM_EDITOR_SYSTEM_EDITOR_H_

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "editor/edit_history.h"
#include "editor/system_view.h"
#include "fmi/fmu_interface.h"
#include "report/reporter.h"
#include "ssp/ssd_document.h"
#include "ssp/ssd_validation.h"

namespace vecosim::editor {

/// Name of a system that has not been saved yet.
inline constexpr std::string_view kUntitledName = "Untitled";

/**
 * @brief The Qt-free model of one open system: the document with its undo history, its file, the
 * FMU interfaces read so far and the problems derived from them (CheckSystem(), run after every change).
 *
 * The GUI changes the document only through Apply() with an edit of system_edits.h, so every change is one undo step.
 * Paths are absolute in memory, so Save As into another folder rewrites relative paths.
 */
class SystemEditor {
   public:
    /// An untitled empty system named "Untitled", without end time and with the default end type.
    SystemEditor();

    /**
     * @brief Opens a system file.
     * @param ssd The SSD file; a relative path is made absolute.
     * @param reporter Receives the problems of reading it.
     * @return The editor, unmodified.
     * @throws cosim::ConfigurationError as ssp::ReadSsdDocument().
     */
    static SystemEditor Open(const std::filesystem::path& ssd, report::Reporter& reporter);

    /**
     * @brief Returns the system file.
     * @return The file; no value for an untitled system.
     */
    [[nodiscard]] const std::optional<std::filesystem::path>& Path() const { return path_; }

    /**
     * @brief Returns the name for the window title: the file name, or "Untitled".
     * @return The name.
     */
    [[nodiscard]] std::string DisplayName() const;

    /**
     * @brief Saves the system to its file and marks it unmodified. Paths keep the file's style: files outside its
     * folder by absolute path if the file was read or saved that way (ssp::SsdDocument::absolute_outside_paths), otherwise
     * relative. The first save of a file that had XML
     * comments reports once, as an Info, that they were not kept.
     * @param reporter Receives that Info.
     * @throws std::logic_error for an untitled system (use SaveAs()).
     * @throws cosim::ConfigurationError or cosim::ReportedError as ssp::WriteSsdDocument(); the system stays modified.
     */
    void Save(report::Reporter& reporter);

    /**
     * @brief Saves the system to a new file, which becomes its file; paths are written relative to it, or, if asked for,
     * files outside its folder by absolute path, which later saves keep (ssp::SsdDocument::absolute_outside_paths). An untitled
     * system still named "Untitled" is named after the file, and every trace writer without an output folder gets the
     * file's folder "output" (DefaultOutputFolder()); trace writers with a folder keep it. These changes are one
     * undo step ("Name System", "Set Output Folders" or both), made only once the file is written and saved with it, so
     * the system is unmodified afterwards and Undo brings back the state before Save As as a modified system.
     * @param ssd The SSD file; a relative path is made absolute.
     * @param reporter Receives the Info of Save().
     * @param absolute_outside_paths Write files outside the new file's folder by absolute path, e.g. for a copy of an
     * example system; false writes every path relative, also for a file that used absolute paths.
     * @throws cosim::ConfigurationError or cosim::ReportedError as ssp::WriteSsdDocument(); file and state stay as they were.
     */
    void SaveAs(const std::filesystem::path& ssd, report::Reporter& reporter, bool absolute_outside_paths = false);

    /**
     * @brief Applies an edit as one undo step and checks the system again.
     * @tparam Edit A callable `ssp::SsdDocument(const ssp::SsdDocument&)`, usually a lambda around a function of
     * system_edits.h.
     * @param edit The edit.
     * @param label Text for the Undo menu entry, e.g. "Connect".
     * @param merge_key Key of edits that form one undo step (EditHistory::Apply()).
     * @return False if the edit changed nothing.
     * @throws EditError from the edit; the document stays as it was.
     */
    template <typename Edit>
    bool Apply(Edit&& edit, std::string label, std::optional<std::string> merge_key = std::nullopt) {
        ssp::SsdDocument next = std::forward<Edit>(edit)(history_.Current());
        if (!history_.Apply(std::move(next), std::move(label), std::move(merge_key))) {
            return false;
        }
        Check();
        return true;
    }

    /**
     * @brief Reverts the last step.
     * @return False if there is nothing to undo.
     */
    bool Undo();

    /**
     * @brief Repeats the last reverted step.
     * @return False if there is nothing to redo.
     */
    bool Redo();

    /**
     * @brief Returns the label of the step Undo() reverts, for the menu.
     * @return The label; no value if there is nothing to undo.
     */
    [[nodiscard]] std::optional<std::string> UndoLabel() const { return history_.UndoLabel(); }

    /**
     * @brief Returns the label of the step Redo() repeats, for the menu.
     * @return The label; no value if there is nothing to redo.
     */
    [[nodiscard]] std::optional<std::string> RedoLabel() const { return history_.RedoLabel(); }

    /**
     * @brief Tells whether the system differs from its file (or, untitled, from the empty system).
     * @return True if modified.
     */
    [[nodiscard]] bool IsModified() const { return history_.IsModified(); }

    /**
     * @brief Returns the current document.
     * @return The document.
     */
    [[nodiscard]] const ssp::SsdDocument& Document() const { return history_.Current(); }

    /**
     * @brief Returns the FMU interfaces set so far.
     * @return The interfaces by FMU path.
     */
    [[nodiscard]] const InterfaceMap& Interfaces() const { return interfaces_; }

    /**
     * @brief Returns the problems of the current document (CheckSystem()), the state shown on the canvas.
     * @return The problems.
     */
    [[nodiscard]] const std::vector<ssp::ValidationIssue>& Issues() const { return issues_; }

    /**
     * @brief Sets the interface of an FMU file, e.g. when FmuInterfaceCache has read it, and checks the system again.
     * @param fmu The FMU path as in ssp::SsdComponent::source.
     * @param fmu_interface The interface; null forgets it (the file cannot be read).
     */
    void SetInterface(const std::string& fmu, std::shared_ptr<const fmi::FmuInterface> fmu_interface);

    /**
     * @brief Returns the FMU files of the system, each once in component order, to request their interfaces.
     * @return The paths as in ssp::SsdComponent::source.
     */
    [[nodiscard]] std::vector<std::string> FmuFiles() const;

    /**
     * @brief Returns the report source of the system's problems: the file, or "Untitled".
     * @return The source.
     */
    [[nodiscard]] std::string Source() const;

   private:
    SystemEditor(ssp::SsdDocument document, std::optional<std::filesystem::path> path);

    void Check();
    void ReportDroppedComments(report::Reporter& reporter);

    bool comments_pending_ = false;        ///< The opened file had comments, and no save has said yet that they are dropped.
    bool absolute_outside_paths_ = false;  ///< Saves write files outside the folder by absolute path.
    EditHistory history_;
    std::optional<std::filesystem::path> path_;
    InterfaceMap interfaces_;
    std::vector<ssp::ValidationIssue> issues_;
};

}  // namespace vecosim::editor

#endif  // VECOSIM_EDITOR_SYSTEM_EDITOR_H_
