// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_TESTS_CLI_CLI_TEST_SUPPORT_H_
#define VECOSIM_TESTS_CLI_CLI_TEST_SUPPORT_H_

#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "cosim/system_model.h"
#include "engine/engine_test_support.h"
#include "osi/trace_file_name.h"
#include "ssp/ssd_system.h"

namespace vecosim::cli::test {

/**
 * @brief Writes an SSD of Vecosim's test FMUs: TestSource (10 Hz) -> TestSensor (10 Hz) -> trace writer "writer" with
 * the output folder `<folder>/output`.
 * @param folder Folder of the SSD.
 * @param stop_time Stop time of the DefaultExperiment; none: no stop time.
 * @param sensor_parameters Parameters of the sensor, e.g. error_at.
 * @return The SSD file.
 */
inline std::filesystem::path WriteTestSystem(const std::filesystem::path& folder, const std::optional<std::string>& stop_time,
                                             std::vector<cosim::ParameterValue> sensor_parameters = {}) {
    using engine::test::Connect;
    using engine::test::FmuNode;
    using engine::test::Record;
    cosim::SystemModel system = engine::test::System({FmuNode("source", "TestSource", "1/10"), FmuNode("sensor", "TestSensor", "1/10", std::move(sensor_parameters)),
                                                      engine::test::TraceWriterNode("writer", folder / "output")},
                                                     {Connect("source", "OSMPSensorViewOut", "sensor", "OSMPSensorViewIn"), Record("sensor", "OSMPSensorDataOut", "writer")}, "1");
    system.stop_time.reset();
    if (stop_time) {
        system.stop_time = engine::test::Step(*stop_time);
    }
    std::filesystem::create_directories(folder);
    const std::filesystem::path ssd = folder / "system.ssd";
    ssp::WriteSsd(system, ssd);
    return ssd;
}

/**
 * @brief Writes an SSD of Vecosim's test FMUs with a visualizer: TestSource (10 Hz) -> TestSensor (10 Hz) ->
 * trace writer "writer" (output folder `<folder>/output`); the source's SensorView goes to the visualizer's OSMPIn[1],
 * the sensor's SensorData to OSMPIn[2].
 * @param folder Folder of the SSD.
 * @param stop_time Stop time of the DefaultExperiment.
 * @param sensor_parameters Parameters of the sensor, e.g. error_at.
 * @return The SSD file.
 */
inline std::filesystem::path WriteVisualizerSystem(const std::filesystem::path& folder, const std::string& stop_time, std::vector<cosim::ParameterValue> sensor_parameters = {}) {
    using engine::test::Connect;
    using engine::test::FmuNode;
    using engine::test::Record;
    const cosim::SystemModel system =
        engine::test::System({FmuNode("source", "TestSource", "1/10"), FmuNode("sensor", "TestSensor", "1/10", std::move(sensor_parameters)),
                              engine::test::TraceWriterNode("writer", folder / "output"), engine::test::VisualizerNode("view")},
                             {Connect("source", "OSMPSensorViewOut", "sensor", "OSMPSensorViewIn"), Record("sensor", "OSMPSensorDataOut", "writer"),
                              Connect("source", "OSMPSensorViewOut", "view", "OSMPIn[1]"), Connect("sensor", "OSMPSensorDataOut", "view", "OSMPIn[2]")},
                             stop_time);
    std::filesystem::create_directories(folder);
    const std::filesystem::path ssd = folder / "system.ssd";
    ssp::WriteSsd(system, ssd);
    return ssd;
}

/// @return The trace files in a folder, sorted by name.
inline std::vector<std::filesystem::path> Traces(const std::filesystem::path& folder) {
    std::vector<std::filesystem::path> traces;
    for (const std::filesystem::path& path : engine::test::FilesIn(folder)) {
        if (path.extension() == ".osi") {
            traces.push_back(path);
        }
    }
    return traces;
}

/// @return The frame count in the name of a closed trace; none for an incomplete one.
inline std::optional<std::size_t> FramesInName(const std::filesystem::path& trace) {
    const auto parts = osi::ParseTraceFileName(trace.filename().u8string());
    return parts ? parts->frames : std::nullopt;
}

}  // namespace vecosim::cli::test

#endif  // VECOSIM_TESTS_CLI_CLI_TEST_SUPPORT_H_
