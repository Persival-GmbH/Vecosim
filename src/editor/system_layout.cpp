// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "editor/system_layout.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iomanip>
#include <limits>
#include <locale>
#include <set>
#include <sstream>
#include <vector>

#include "ssp/ssd_validation.h"

namespace vecosim::editor {

namespace {

std::string FormatCoordinate(const double value) {
    std::ostringstream text;
    text.imbue(std::locale::classic());  // a decimal point, whatever the global locale
    // A zero is written as "0", never "-0" (the canvas y of 0 is SSP's -0).
    text << std::setprecision(std::numeric_limits<double>::digits10) << (value == 0.0 ? 0.0 : value);
    return text.str();
}

CanvasSize SizeOf(const std::map<std::string, CanvasSize>& sizes, const std::string& name) {
    const auto found = sizes.find(name);
    return found == sizes.end() ? kDefaultNodeSize : found->second;
}

}  // namespace

std::optional<CanvasPoint> CanvasPosition(const ssp::SsdGeometry& geometry) {
    const auto x1 = ssp::ParseReal(geometry.x1);
    const auto y1 = ssp::ParseReal(geometry.y1);
    const auto x2 = ssp::ParseReal(geometry.x2);
    const auto y2 = ssp::ParseReal(geometry.y2);
    if (!x1 || !y1 || !x2 || !y2) {
        return std::nullopt;
    }
    // SSP: y up. The canvas: y down. The upper edge in SSP is the larger y, which becomes the smallest canvas y.
    return CanvasPoint {std::min(*x1, *x2), -std::max(*y1, *y2)};
}

ssp::SsdGeometry SspGeometry(const CanvasPoint& top_left, const CanvasSize& size) {
    const double left = top_left.x;
    const double top = -top_left.y;
    return ssp::SsdGeometry {FormatCoordinate(left), FormatCoordinate(top - size.height), FormatCoordinate(left + size.width), FormatCoordinate(top)};
}

CanvasMapping ChooseCanvasMapping(const ssp::SsdDocument& document, const std::map<std::string, CanvasSize>& sizes) {
    struct Placed {
        CanvasPoint position;
        CanvasSize size;
    };

    std::vector<Placed> placed;
    for (const auto& component : document.components) {
        if (const std::optional<CanvasPoint> position = component.geometry ? CanvasPosition(*component.geometry) : std::nullopt) {
            placed.push_back(Placed {*position, SizeOf(sizes, component.name)});
        }
    }
    // The scale at which one axis separates two nodes: the distance they need over the distance they have.
    const auto needed = [](const double first, const double second, const double first_extent, const double second_extent, const double gap) {
        const double distance = std::abs(second - first);
        if (distance <= 0.0) {
            return std::numeric_limits<double>::infinity();
        }
        return ((second >= first ? first_extent : second_extent) + gap) / distance;
    };
    double scale = kMinimumCanvasScale;
    for (std::size_t first = 0; first < placed.size(); ++first) {
        for (std::size_t second = first + 1; second < placed.size(); ++second) {
            const Placed& lhs = placed[first];
            const Placed& rhs = placed[second];
            const double horizontal = needed(lhs.position.x, rhs.position.x, lhs.size.width, rhs.size.width, kLayoutColumnGap);
            const double vertical = needed(lhs.position.y, rhs.position.y, lhs.size.height, rhs.size.height, kLayoutRowGap);
            scale = std::max(scale, std::min(horizontal, vertical));
        }
    }
    return CanvasMapping {placed.size() < 2 ? 1.0 : std::min(scale, 1.0)};
}

std::map<std::string, int> LayoutColumns(const ssp::SsdDocument& document) {
    std::map<std::string, int> columns;
    for (const auto& component : document.components) {
        columns[component.name] = 0;
    }
    // FMUs and trace players are stepped and can feed each other; trace writers and the visualizer only receive.
    const auto is_stepped = [](const std::optional<cosim::NodeKind> kind) { return kind == cosim::NodeKind::kFmu || kind == cosim::NodeKind::kTracePlayer; };
    const auto kind_of = [&document](const std::string& name) {
        const auto found = std::find_if(document.components.begin(), document.components.end(), [&name](const ssp::SsdComponent& component) { return component.name == name; });
        return found == document.components.end() ? std::optional<cosim::NodeKind>() : found->kind;
    };
    // Longest path by bounded relaxation: a chain is at most as long as the number of components, so a cycle stops
    // growing there instead of running forever, and the result is the same for every run.
    const int limit = static_cast<int>(document.components.size());
    for (int round = 0; round < limit; ++round) {
        bool changed = false;
        for (const auto& connection : document.connections) {
            if (!is_stepped(kind_of(connection.from.node)) || !is_stepped(kind_of(connection.to.node)) || connection.from.node == connection.to.node) {
                continue;
            }
            const int candidate = columns[connection.from.node] + 1;
            if (candidate < limit && candidate > columns[connection.to.node]) {
                columns[connection.to.node] = candidate;
                changed = true;
            }
        }
        if (!changed) {
            break;
        }
    }
    int last_fmu_column = -1;
    for (const auto& component : document.components) {
        if (is_stepped(component.kind)) {
            last_fmu_column = std::max(last_fmu_column, columns[component.name]);
        }
    }
    for (const auto& component : document.components) {
        if (!is_stepped(component.kind)) {
            columns[component.name] = last_fmu_column + 1;
        }
    }
    return columns;
}

std::map<std::string, CanvasPoint> AutoLayout(const ssp::SsdDocument& document, const std::map<std::string, CanvasSize>& sizes, const CanvasMapping& mapping) {
    std::vector<const ssp::SsdComponent*> unplaced;
    std::optional<double> placed_left;
    std::optional<double> placed_bottom;
    for (const auto& component : document.components) {
        std::optional<CanvasPoint> position = component.geometry ? CanvasPosition(*component.geometry) : std::nullopt;
        if (!position) {
            unplaced.push_back(&component);
            continue;
        }
        position = mapping.ToCanvas(*position);
        const double bottom = position->y + SizeOf(sizes, component.name).height;
        placed_left = std::min(placed_left.value_or(position->x), position->x);
        placed_bottom = std::max(placed_bottom.value_or(bottom), bottom);
    }
    std::map<std::string, CanvasPoint> positions;
    if (unplaced.empty()) {
        return positions;
    }
    // Only the columns of the laid-out components are used, without gaps between them.
    const std::map<std::string, int> columns = LayoutColumns(document);
    std::set<int> used_columns;
    double column_width = 0.0;
    for (const auto* component : unplaced) {
        column_width = std::max(column_width, SizeOf(sizes, component->name).width);
        used_columns.insert(columns.at(component->name));
    }
    const std::vector<int> column_order(used_columns.begin(), used_columns.end());
    const double origin_x = placed_left.value_or(0.0);
    const double origin_y = placed_bottom ? *placed_bottom + 2.0 * kLayoutRowGap : 0.0;
    std::vector<double> next_y(column_order.size(), origin_y);
    for (const auto* component : unplaced) {
        const auto column = static_cast<std::size_t>(std::lower_bound(column_order.begin(), column_order.end(), columns.at(component->name)) - column_order.begin());
        positions[component->name] = CanvasPoint {origin_x + static_cast<double>(column) * (column_width + kLayoutColumnGap), next_y[column]};
        next_y[column] += SizeOf(sizes, component->name).height + kLayoutRowGap;
    }
    return positions;
}

std::map<std::string, CanvasPoint> NodePositions(const ssp::SsdDocument& document, const std::map<std::string, CanvasSize>& sizes, const CanvasMapping& mapping) {
    std::map<std::string, CanvasPoint> positions = AutoLayout(document, sizes, mapping);
    for (const auto& component : document.components) {
        if (component.geometry) {
            if (const auto position = CanvasPosition(*component.geometry)) {
                positions[component.name] = mapping.ToCanvas(*position);
            }
        }
    }
    return positions;
}

}  // namespace vecosim::editor
