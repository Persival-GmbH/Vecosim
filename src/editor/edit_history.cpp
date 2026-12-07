// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "editor/edit_history.h"

#include <cstddef>
#include <iterator>
#include <utility>

namespace vecosim::editor {

EditHistory::EditHistory(ssp::SsdDocument initial) { entries_.push_back(Entry {std::move(initial), {}, std::nullopt}); }

bool EditHistory::Apply(ssp::SsdDocument next, std::string label, std::optional<std::string> merge_key) {
    if (next == entries_.at(current_).document) {
        return false;
    }
    entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(current_) + 1, entries_.end());
    if (clean_ && *clean_ > current_) {
        clean_.reset();  // The saved state was undone and is replaced by a new branch.
    }
    const bool merge = can_merge_ && merge_key && current_ > 0 && entries_.at(current_).merge_key == merge_key && clean_ != current_;
    if (merge) {
        entries_.at(current_).document = std::move(next);
        if (entries_.at(current_).document == entries_.at(current_ - 1).document) {
            // E.g. a drag back to where it started: no step at all.
            entries_.pop_back();
            --current_;
            can_merge_ = false;
            return true;
        }
    } else {
        entries_.push_back(Entry {std::move(next), std::move(label), std::move(merge_key)});
        current_ = entries_.size() - 1;
        DropOldest();
    }
    can_merge_ = true;
    return true;
}

void EditHistory::DropOldest() {
    if (entries_.size() <= kMaxUndoSteps + 1) {
        return;
    }
    entries_.erase(entries_.begin());
    --current_;
    if (clean_) {
        clean_ = *clean_ == 0 ? std::nullopt : std::optional<std::size_t>(*clean_ - 1);
    }
}

bool EditHistory::Undo() {
    if (current_ == 0) {
        return false;
    }
    --current_;
    can_merge_ = false;
    return true;
}

bool EditHistory::Redo() {
    if (current_ + 1 >= entries_.size()) {
        return false;
    }
    ++current_;
    can_merge_ = false;
    return true;
}

const ssp::SsdDocument& EditHistory::Current() const { return entries_.at(current_).document; }

std::optional<std::string> EditHistory::UndoLabel() const { return current_ == 0 ? std::nullopt : std::optional<std::string>(entries_.at(current_).label); }

std::optional<std::string> EditHistory::RedoLabel() const { return current_ + 1 >= entries_.size() ? std::nullopt : std::optional<std::string>(entries_.at(current_ + 1).label); }

void EditHistory::MarkClean() {
    clean_ = current_;
    can_merge_ = false;
}

bool EditHistory::IsModified() const { return clean_ != current_; }

}  // namespace vecosim::editor
