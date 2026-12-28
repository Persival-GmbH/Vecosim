// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_ENGINE_TRACE_WRITER_NODE_H_
#define VECOSIM_ENGINE_TRACE_WRITER_NODE_H_

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "cosim/node.h"
#include "osi/trace_file_name.h"
#include "osi/trace_writer.h"
#include "report/reporter.h"

namespace vecosim::engine {

/// What a trace writer node records, and where.
struct TraceWriterSettings {
    std::filesystem::path folder;  ///< Output folder (absolute).
    /// Name of the trace file (OSI trace file naming convention): timestamp, message type, OSI version (of the
    /// producer), protobuf version, custom part and file format; `frames` is ignored.
    osi::TraceFileNameParts file_name;
    /// Channel name in an `.mcap` file, the recorded output, e.g. "Esmini.OSMPSensorViewOut"; unused for `.osi`.
    std::string topic;
};

/**
 * @brief The built-in trace writer: an event-driven node with exactly one input,
 * `OSMPIn`, that writes every message it receives to an OSI trace file: a binary trace (`.osi`) or a multi channel trace
 * (`.mcap`) with one channel.
 *
 * Initialize() creates the file with the incomplete name; every message is written and flushed at once (the writer
 * receives one message per step of its producer), so the file is readable up to the last message after a crash.
 * Shutdown() closes the file and renames it to the name with the frame count, also after a failed run, so
 * that a cleanly stopped run leaves a complete trace.
 */
class TraceWriterNode final : public cosim::Node {
   public:
    /**
     * @brief Creates the node; nothing is written before Initialize().
     * @param name Node name, the source of its reports.
     * @param settings Folder and file name.
     * @param reporter Receives the node's reports; must outlive the node.
     */
    TraceWriterNode(std::string name, TraceWriterSettings settings, report::Reporter& reporter);

    [[nodiscard]] std::string Name() const override { return name_; }

    [[nodiscard]] std::vector<cosim::PortDescriptor> Inputs() const override;

    [[nodiscard]] std::vector<cosim::PortDescriptor> Outputs() const override { return {}; }

    [[nodiscard]] std::optional<cosim::Rational> Period() const override { return std::nullopt; }

    /// Creates the trace file. @throws cosim::RuntimeError if it cannot be created or exists already.
    void Initialize(const cosim::InitContext& context) override;

    /// @return No outputs.
    std::vector<cosim::OsiBufferPtr> FinishInitialization(const std::vector<cosim::OsiBufferPtr>& inputs) override;

    /// Never called: the node has no period. @throws std::logic_error.
    cosim::StepOutcome Step(const std::vector<cosim::OsiBufferPtr>& inputs, const cosim::Rational& time, const cosim::Rational& step_size) override;

    /// Writes and flushes one message. @throws cosim::RuntimeError if writing fails.
    void OnMessage(std::size_t input, const cosim::OsiBufferPtr& message) override;

    /// Closes the trace file and renames it to the name with the frame count; reports the result (Info, or Warning).
    void Shutdown() noexcept override;

    /// @return The path of the trace file: the incomplete name while writing, the final name after Shutdown(); empty
    /// before Initialize().
    [[nodiscard]] const std::filesystem::path& TracePath() const;

   private:
    [[noreturn]] void Fail(const std::string& message, const std::string& hint) const;

    std::string name_;
    TraceWriterSettings settings_;
    report::Reporter* reporter_;
    std::unique_ptr<osi::TraceFileWriter> writer_;
    std::filesystem::path trace_path_;
};

}  // namespace vecosim::engine

#endif  // VECOSIM_ENGINE_TRACE_WRITER_NODE_H_
