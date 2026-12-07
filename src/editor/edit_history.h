// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_EDITOR_EDIT_HISTORY_H_
#define VECOSIM_EDITOR_EDIT_HISTORY_H_

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "ssp/ssd_document.h"

namespace vecosim::editor {

/// Number of steps the history keeps; older ones are dropped.
inline constexpr std::size_t kMaxUndoSteps = 200;

/**
 * @brief The undo history of a system: whole document snapshots.
 *
 * Every edit is a pure function from document to document, so the history stores the documents themselves; undo can
 * never drift from redo. Consecutive edits with the same merge key (one drag, typing in one field) collapse into one
 * step, and a merged step that ends where it started (a drag back to its start) is no step. At most kMaxUndoSteps
 * steps are kept. A clean index marks the saved state: the document is modified when the current index differs from it, so
 * undoing back to the saved state makes it unmodified again.
 */
class EditHistory {
   public:
    /**
     * @brief Starts a history with an unmodified document.
     * @param initial The document as opened or created.
     */
    explicit EditHistory(ssp::SsdDocument initial);

    /**
     * @brief Records the result of an edit; the redo steps are discarded.
     *
     * A result equal to the current document is not recorded. If @p merge_key equals the key of the previous step and
     * nothing was undone, redone or saved in between, the previous step is replaced instead, so it keeps its label.
     *
     * @param next The edited document.
     * @param label Text for the Undo and Redo menu entries, e.g. "Move".
     * @param merge_key Key of edits that form one step, e.g. "move:3" for one drag; no value never merges.
     * @return True if the history changed.
     */
    bool Apply(ssp::SsdDocument next, std::string label, std::optional<std::string> merge_key = std::nullopt);

    /**
     * @brief Goes back one step.
     * @return False if there is nothing to undo.
     */
    bool Undo();

    /**
     * @brief Goes forward one step.
     * @return False if there is nothing to redo.
     */
    bool Redo();

    /**
     * @brief Returns the current document.
     * @return The document.
     */
    [[nodiscard]] const ssp::SsdDocument& Current() const;

    /**
     * @brief Returns the label of the step Undo() reverts.
     * @return The label; no value if there is nothing to undo.
     */
    [[nodiscard]] std::optional<std::string> UndoLabel() const;

    /**
     * @brief Returns the label of the step Redo() repeats.
     * @return The label; no value if there is nothing to redo.
     */
    [[nodiscard]] std::optional<std::string> RedoLabel() const;

    /// Marks the current document as saved.
    void MarkClean();

    /**
     * @brief Tells whether the current document differs from the saved one.
     * @return True if modified; also if the saved state was discarded by a new edit after undoing.
     */
    [[nodiscard]] bool IsModified() const;

   private:
    void DropOldest();

    /// One state of the document and the step that led to it.
    struct Entry {
        ssp::SsdDocument document;
        std::string label;                     ///< Label of the edit that produced the document; empty for the first entry.
        std::optional<std::string> merge_key;  ///< Merge key of that edit.
    };

    std::vector<Entry> entries_;
    std::size_t current_ = 0;
    std::optional<std::size_t> clean_ = 0;  ///< Index of the saved document; none once it is no longer reachable.
    bool can_merge_ = false;                ///< The last change was an Apply, so the next Apply may merge with it.
};

}  // namespace vecosim::editor

#endif  // VECOSIM_EDITOR_EDIT_HISTORY_H_
