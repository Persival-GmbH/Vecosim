// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_TESTS_SSP_SSD_TEST_SUPPORT_H_
#define VECOSIM_TESTS_SSP_SSD_TEST_SUPPORT_H_

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "report/report.h"

namespace vecosim::test {

/// Folder of the SSD fixtures.
inline std::filesystem::path SsdDataDirectory() { return {VECOSIM_SSP_TEST_DATA_DIR}; }

/// Content of a file, byte for byte.
inline std::string ReadText(const std::filesystem::path& file) {
    const std::ifstream stream(file, std::ios::binary);
    std::ostringstream text;
    text << stream.rdbuf();
    return text.str();
}

/// The content without the comment lines that follow the XML declaration (SPDX and provenance of a fixture).
inline std::string WithoutHeaderComments(const std::string& text) {
    const std::size_t declaration_end = text.find('\n') + 1;
    std::size_t position = declaration_end;
    while (text.compare(position, 4, "<!--") == 0) {
        position = text.find('\n', position) + 1;
    }
    return text.substr(0, declaration_end) + text.substr(position);
}

/// Three connectors of an OSMP port.
inline std::string Triple(const std::string& port, const std::string& kind) {
    std::string connectors;
    for (const char* suffix : {".base.lo", ".base.hi", ".size"}) {
        connectors += R"(<ssd:Connector name=")";
        connectors += port;
        connectors += suffix;
        connectors += R"(" kind=")";
        connectors += kind;
        connectors += R"("><ssc:Integer/></ssd:Connector>)";
    }
    return connectors;
}

/// An FMU component with the given connectors and further content.
inline std::string Fmu(const std::string& name, const std::string& connectors, const std::string& content = "") {
    return "<ssd:Component name=\"" + name + "\" source=\"" + name + ".fmu\"><ssd:Connectors>" + connectors + "</ssd:Connectors>" + content + "</ssd:Component>";
}

/// One SSD connection.
inline std::string Connection(const std::string& from, const std::string& from_connector, const std::string& to, const std::string& to_connector) {
    return "<ssd:Connection startElement=\"" + from + "\" startConnector=\"" + from_connector + "\" endElement=\"" + to + "\" endConnector=\"" + to_connector + "\"/>";
}

/// The three SSD connections of an OSMP connection.
inline std::string Link(const std::string& from, const std::string& from_port, const std::string& to, const std::string& to_port) {
    std::string connections;
    for (const char* suffix : {".base.lo", ".base.hi", ".size"}) {
        connections += Connection(from, from_port + suffix, to, to_port + suffix);
    }
    return connections;
}

/// A complete SSD with the given elements, connections and content after the system.
inline std::string Ssd(const std::string& elements, const std::string& connections = "", const std::string& after_system = "") {
    return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
           "<ssd:SystemStructureDescription version=\"1.0\" name=\"test\" xmlns:ssd=\"http://ssp-standard.org/SSP1/SystemStructureDescription\" "
           "xmlns:ssc=\"http://ssp-standard.org/SSP1/SystemStructureCommon\" xmlns:ssv=\"http://ssp-standard.org/SSP1/SystemStructureParameterValues\" "
           "xmlns:vc=\"http://persival.de/vecosim/ssd/1\"><ssd:System name=\"test\"><ssd:Elements>" +
           elements + "</ssd:Elements><ssd:Connections>" + connections + "</ssd:Connections></ssd:System>" + after_system + "</ssd:SystemStructureDescription>";
}

/// Whether a report of the severity contains the text in its message.
inline bool HasReport(const std::vector<report::Report>& reports, const report::Severity severity, const std::string_view text) {
    return std::any_of(reports.begin(), reports.end(), [&](const report::Report& item) { return item.severity == severity && item.message.find(text) != std::string::npos; });
}

/// Number of reports of a severity.
inline std::size_t CountReports(const std::vector<report::Report>& reports, const report::Severity severity) {
    return static_cast<std::size_t>(std::count_if(reports.begin(), reports.end(), [severity](const report::Report& item) { return item.severity == severity; }));
}

/// Whether every report has a source, a message and a hint.
inline bool AllComplete(const std::vector<report::Report>& reports) {
    return std::all_of(reports.begin(), reports.end(), [](const report::Report& item) { return !item.source.empty() && !item.message.empty() && !item.hint.empty(); });
}

}  // namespace vecosim::test

#endif  // VECOSIM_TESTS_SSP_SSD_TEST_SUPPORT_H_
