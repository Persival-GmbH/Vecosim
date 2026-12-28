// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "engine/trace_writer_node.h"

#include <exception>
#include <stdexcept>
#include <utility>

#include "cosim/cosim_error.h"
#include "osi/mcap_trace_writer.h"
#include "osi/trace_reader.h"
#include "ssp/ssd_document.h"

namespace vecosim::engine {

TraceWriterNode::TraceWriterNode(std::string name, TraceWriterSettings settings, report::Reporter& reporter)
    : name_(std::move(name)), settings_(std::move(settings)), reporter_(&reporter) {}

std::vector<cosim::PortDescriptor> TraceWriterNode::Inputs() const {
    return {cosim::PortDescriptor {std::string(ssp::kTraceWriterInput), std::string(osi::ToString(settings_.file_name.type))}};
}

void TraceWriterNode::Initialize(const cosim::InitContext& /*context*/) {
    try {
        writer_ = osi::CreateTraceFileWriter(settings_.folder, settings_.file_name, settings_.topic);
        trace_path_ = writer_->Path();
    } catch (const std::exception& error) {
        Fail(std::string("The trace file cannot be created: ") + error.what(), "Choose an output folder you can write to.");
    }
}

std::vector<cosim::OsiBufferPtr> TraceWriterNode::FinishInitialization(const std::vector<cosim::OsiBufferPtr>& /*inputs*/) { return {}; }

cosim::StepOutcome TraceWriterNode::Step(const std::vector<cosim::OsiBufferPtr>& /*inputs*/, const cosim::Rational& /*time*/, const cosim::Rational& /*step_size*/) {
    throw std::logic_error("A trace writer is event-driven and has no steps.");
}

void TraceWriterNode::OnMessage(const std::size_t /*input*/, const cosim::OsiBufferPtr& message) {
    if (!writer_ || !message) {
        return;
    }
    try {
        writer_->Write(message->Data(), message->Size());
        writer_->Flush();
    } catch (const std::exception& error) {
        Fail(error.what(), "Check that the output folder is writable and the disk is not full.");
    }
}

void TraceWriterNode::Shutdown() noexcept {
    if (!writer_) {
        return;
    }
    try {
        trace_path_ = writer_->Close();
        reporter_->Submit(report::Report {report::Severity::kInfo, name_, "Wrote " + std::to_string(writer_->FrameCount()) + " messages to " + trace_path_.u8string() + ".", ""});
    } catch (const std::exception& error) {
        reporter_->Submit(report::Report {report::Severity::kWarning, name_, error.what(), "The messages written so far stay readable in the file with the incomplete name."});
    }
    writer_.reset();
}

const std::filesystem::path& TraceWriterNode::TracePath() const { return trace_path_; }

void TraceWriterNode::Fail(const std::string& message, const std::string& hint) const {
    throw cosim::RuntimeError(report::Report {report::Severity::kError, name_, message, hint});
}

}  // namespace vecosim::engine
