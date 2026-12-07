// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_VISUALIZATION_LANE_BOUNDARY_H_
#define VECOSIM_VISUALIZATION_LANE_BOUNDARY_H_

#include <vector>

#include "osi_groundtruth.pb.h"
#include "osi_lane.pb.h"
#include <glm/glm.hpp>

#include "render/overlay/overlay_geometry.h"

namespace vecosim::visualization {

/**
 * @brief Mesh geometry of an OSI lane boundary.
 *
 * The boundary is drawn as a ribbon along its `boundary_line` points, in the OSI world frame (z up). Dash states per
 * point are respected so that dashed markings are shown correctly, and the color follows the OSI classification color.
 */
class LaneBoundary {
   public:
    /**
     * @brief Reads an OSI lane boundary.
     * @param boundary The OSI lane boundary.
     */
    explicit LaneBoundary(const osi3::LaneBoundary& boundary);

    /**
     * @brief Replaces the boundary with a new OSI message.
     * @param boundary The OSI lane boundary.
     */
    void UpdateBoundaryInformation(const osi3::LaneBoundary& boundary);

    /**
     * @brief Appends the triangles of this boundary to a buffer.
     *
     * Every segment between two consecutive points becomes a top-face quad (two triangles) of the point widths (half
     * width = width / 2, or 0.05 m without a width) at the point heights; where a segment end is higher than 1 cm, the
     * left and right side faces down to the line are added as well. Segments shorter than 1 µm, and segments with a
     * DASH_GAP point at either end, are skipped.
     *
     * If the boundary is classified as a dashed line but none of its points carries dash information (all are
     * DASH_UNKNOWN), a default dash pattern with typical German/European road marking proportions (3 m paint, 6 m gap,
     * along the cumulative length of the line) is applied instead of a solid line. Boundaries longer than 4096 dashes
     * are drawn solid instead. Points with non-finite coordinates are skipped together with their segments, and
     * non-finite widths and heights fall back to the defaults.
     *
     * @param vertices Output buffer to which (x, y, z) float triples are appended, three vertices per triangle.
     */
    void AppendMeshData(std::vector<float>& vertices) const;

    /// @return The RGB color derived from the OSI classification color.
    [[nodiscard]] glm::vec3 GetColor() const { return color_; }

    /// @return The raw OSI classification color enum value; white for boundaries without classification.
    [[nodiscard]] int GetColorKey() const { return color_key_; }

    /**
     * @brief Maps an OSI classification color to an RGB color (colors from scene::SceneStyle).
     * @param color The OSI lane boundary classification color.
     * @return The color; unknown, other and unset values give white.
     */
    static glm::vec3 ColorFromOsiColor(osi3::LaneBoundary_Classification_Color color);

   private:
    [[nodiscard]] bool NeedsDefaultDashPattern() const;

    static void AppendSegmentMesh(std::vector<float>& vertices, const glm::vec3& p1, const glm::vec3& p2, float half_width1, float half_width2, float height1, float height2);

    static void AppendDefaultDashSegments(std::vector<float>& vertices, const glm::vec3& p1, const glm::vec3& p2, float half_width1, float half_width2, float height1,
                                          float height2, float segment_start_distance);

    google::protobuf::RepeatedPtrField<osi3::LaneBoundary_BoundaryPoint> boundary_line_;                 ///< The boundary points.
    glm::vec3 color_ {1.0F};                                                                             ///< Color from the classification.
    int color_key_ = 0;                                                                                  ///< Raw OSI color enum value.
    osi3::LaneBoundary_Classification_Type type_ = osi3::LaneBoundary_Classification_Type_TYPE_UNKNOWN;  ///< Detects dashed lines without dash data.
};

/**
 * @brief Builds one mesh of all lane boundaries of a ground truth, with a color per vertex, for a single draw call.
 * @param ground_truth The ground truth.
 * @return Three vertices per triangle.
 */
std::vector<render::FlatVertex> LaneBoundaryTriangles(const osi3::GroundTruth& ground_truth);

}  // namespace vecosim::visualization

#endif  // VECOSIM_VISUALIZATION_LANE_BOUNDARY_H_
