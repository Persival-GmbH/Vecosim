// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_TESTS_SSP_FOREIGN_CONTENT_CHECK_H_
#define VECOSIM_TESTS_SSP_FOREIGN_CONTENT_CHECK_H_

#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "pugixml.hpp"

namespace vecosim::test {

namespace detail {

inline std::string_view LocalName(const std::string_view name) {
    const std::size_t colon = name.find(':');
    return colon == std::string_view::npos ? name : name.substr(colon + 1);
}

// Whether the subtree contains an element with the local name.
inline bool Contains(const pugi::xml_node& node, const std::string_view local_name) {
    return !node.find_node([local_name](const pugi::xml_node& child) { return child.type() == pugi::node_element && LocalName(child.name()) == local_name; }).empty();
}

// Counts every element by its path of local names and every attribute by "<path>@<name>"; left out are what the reader
// drops on purpose: system parameter bindings without parameters, namespace declarations, prefixed attributes,
// generationDateAndTime, and the type of FMU components (the SSP default, which Vecosim does not write).
inline void CountContent(const pugi::xml_node& node, const std::string& parent, std::map<std::string, int>& counts) {
    const std::string path = parent + "/" + std::string(LocalName(node.name()));
    if (path == "/SystemStructureDescription/System/ParameterBindings" && !Contains(node, "Parameter") && !Contains(node, "ParameterMapping")) {
        return;
    }
    ++counts[path];
    for (const pugi::xml_attribute attribute : node.attributes()) {
        const std::string_view name = attribute.name();
        const bool is_fmu_type = name == "type" && LocalName(node.name()) == "Component" && std::string_view(attribute.value()) == "application/x-fmu-sharedlibrary";
        if (name.find(':') == std::string_view::npos && name != "xmlns" && name != "generationDateAndTime" && !is_fmu_type) {
            ++counts[path + "@" + std::string(name)];
        }
    }
    for (const pugi::xml_node child : node.children()) {
        if (child.type() == pugi::node_element) {
            CountContent(child, path, counts);
        }
    }
}

}  // namespace detail

/**
 * @brief Lists the elements and attributes of an SSD that are missing after Vecosim wrote it: each path whose count in
 * the written file is lower than in the original (other tools' content is kept).
 * @param original The original file.
 * @param written The file as written.
 * @return Descriptions of the missing content; empty if nothing is missing.
 */
inline std::vector<std::string> MissingContent(const std::string& original, const std::string& written) {
    pugi::xml_document original_xml;
    pugi::xml_document written_xml;
    if (!original_xml.load_string(original.c_str()) || !written_xml.load_string(written.c_str())) {
        return {"a file is not valid XML"};
    }
    std::map<std::string, int> original_counts;
    std::map<std::string, int> written_counts;
    detail::CountContent(original_xml.document_element(), "", original_counts);
    detail::CountContent(written_xml.document_element(), "", written_counts);
    std::vector<std::string> missing;
    for (const auto& [path, count] : original_counts) {
        const int kept = written_counts[path];
        if (kept < count) {
            missing.push_back(path + ": " + std::to_string(kept) + " of " + std::to_string(count));
        }
    }
    return missing;
}

}  // namespace vecosim::test

#endif  // VECOSIM_TESTS_SSP_FOREIGN_CONTENT_CHECK_H_
