// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "editor/system_editor.h"

#include <set>
#include <stdexcept>

#include "editor/system_checks.h"
#include "editor/system_edits.h"
#include "ssp/ssd_reader.h"
#include "ssp/ssd_writer.h"

namespace vecosim::editor {

namespace {

ssp::SsdDocument Untitled() {
    ssp::SsdDocument document;
    document.name = std::string(kUntitledName);
    return document;
}

std::string SaveAsLabel(const bool named, const bool filled) {
    if (named && filled) {
        return "Name System and Set Output Folders";
    }
    return named ? "Name System" : "Set Output Folders";
}

}  // namespace

SystemEditor::SystemEditor() : SystemEditor(Untitled(), std::nullopt) {}

SystemEditor::SystemEditor(ssp::SsdDocument document, std::optional<std::filesystem::path> path)
    : comments_pending_(document.had_comments), absolute_outside_paths_(document.absolute_outside_paths), history_(std::move(document)), path_(std::move(path)) {
    Check();
}

SystemEditor SystemEditor::Open(const std::filesystem::path& ssd, report::Reporter& reporter) {
    const std::filesystem::path file = std::filesystem::absolute(ssd);
    return {ssp::ReadSsdDocument(file, reporter), file};
}

std::string SystemEditor::DisplayName() const { return path_ ? path_->filename().u8string() : std::string(kUntitledName); }

std::string SystemEditor::Source() const { return path_ ? path_->u8string() : std::string(kUntitledName); }

void SystemEditor::Save(report::Reporter& reporter) {
    if (!path_) {
        throw std::logic_error("SystemEditor::Save: an untitled system is saved with SaveAs()");
    }
    ssp::SsdDocument document = Document();
    document.absolute_outside_paths = absolute_outside_paths_;
    ssp::WriteSsdDocument(document, *path_);
    history_.MarkClean();
    ReportDroppedComments(reporter);
}

void SystemEditor::SaveAs(const std::filesystem::path& ssd, report::Reporter& reporter, const bool absolute_outside_paths) {
    const std::filesystem::path file = std::filesystem::absolute(ssd);
    // A new system takes the name of its first file instead of "Untitled", and trace writers without an output folder
    // get the file's folder "output", as one undo step that is saved; nothing changes if the write fails.
    ssp::SsdDocument document = FillMissingOutputFolders(Document(), DefaultOutputFolder(file));
    const bool filled = document != Document();
    const std::string stem = file.stem().u8string();
    const bool named = !path_ && document.name == kUntitledName && !stem.empty();
    if (named) {
        document.name = stem;
    }
    document.absolute_outside_paths = absolute_outside_paths;
    ssp::WriteSsdDocument(document, file);
    absolute_outside_paths_ = absolute_outside_paths;
    if (named || filled) {
        history_.Apply(std::move(document), SaveAsLabel(named, filled));
    }
    path_ = file;
    history_.MarkClean();
    ReportDroppedComments(reporter);
    Check();  // The report source and the output folders changed.
}

bool SystemEditor::Undo() {
    if (!history_.Undo()) {
        return false;
    }
    Check();
    return true;
}

bool SystemEditor::Redo() {
    if (!history_.Redo()) {
        return false;
    }
    Check();
    return true;
}

void SystemEditor::SetInterface(const std::string& fmu, std::shared_ptr<const fmi::FmuInterface> fmu_interface) {
    if (fmu_interface) {
        interfaces_[fmu] = std::move(fmu_interface);
    } else {
        interfaces_.erase(fmu);
    }
    Check();
}

std::vector<std::string> SystemEditor::FmuFiles() const {
    std::vector<std::string> files;
    std::set<std::string> seen;
    for (const ssp::SsdComponent& component : Document().components) {
        if (component.kind == cosim::NodeKind::kFmu && !component.source.empty() && seen.insert(component.source).second) {
            files.push_back(component.source);
        }
    }
    return files;
}

void SystemEditor::Check() { issues_ = CheckSystem(Document(), interfaces_, Source()); }

void SystemEditor::ReportDroppedComments(report::Reporter& reporter) {
    if (!comments_pending_) {
        return;
    }
    comments_pending_ = false;
    reporter.Submit(report::Report {report::Severity::kInfo, Source(), "The XML comments of the system file were not kept: Vecosim writes systems in its own layout.",
                                    "Keep a copy of the original file if you need its comments; everything else of other tools is kept."});
}

}  // namespace vecosim::editor
