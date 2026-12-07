// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "editor/system_layout.h"

#include <gtest/gtest.h>

#include "editor/editor_test_support.h"
#include "editor/system_edits.h"
#include "ssp/ssd_validation.h"

namespace vecosim::editor {
namespace {

using test::BuiltIn;
using test::FmuComponent;
using test::In;
using test::Link;
using test::Out;

TEST(SystemLayoutTest, SspYGrowsUpSoTheUpperEdgeIsTheLargerY) {
    // SSP 1.0: (x1, y1) lower-left, (x2, y2) upper-right, y up. Example from an easySSP file (esmini in the
    // esmini-lidar systems): x -704 .. -401, y -168 .. 51.
    const auto position = CanvasPosition(ssp::SsdGeometry {"-704.0", "-168.0", "-401.0", "51.0"});

    ASSERT_TRUE(position.has_value());
    EXPECT_EQ(*position, (CanvasPoint {-704.0, -51.0}));
}

TEST(SystemLayoutTest, FlippedGeometryUsesTheSameRectangle) { EXPECT_EQ(CanvasPosition(ssp::SsdGeometry {"10", "80", "-30", "-20"}), (CanvasPoint {-30.0, -80.0})); }

TEST(SystemLayoutTest, AHigherSspNodeIsDrawnAbove) {
    const auto low = CanvasPosition(ssp::SsdGeometry {"0", "0", "100", "50"});
    const auto high = CanvasPosition(ssp::SsdGeometry {"0", "200", "100", "250"});

    ASSERT_TRUE(low && high);
    EXPECT_LT(high->y, low->y);
}

TEST(SystemLayoutTest, InvalidCoordinatesGiveNoPosition) {
    EXPECT_FALSE(CanvasPosition(ssp::SsdGeometry {"a", "0", "1", "1"}).has_value());
    EXPECT_FALSE(CanvasPosition(ssp::SsdGeometry {"0", "0", "1", ""}).has_value());
}

TEST(SystemLayoutTest, SspGeometryIsTheInverseOfCanvasPosition) {
    const ssp::SsdGeometry geometry = SspGeometry(CanvasPoint {-704.0, -51.0}, CanvasSize {303.0, 219.0});

    EXPECT_EQ(geometry.x1, "-704");
    EXPECT_EQ(geometry.y1, "-168");
    EXPECT_EQ(geometry.x2, "-401");
    EXPECT_EQ(geometry.y2, "51");
    EXPECT_EQ(CanvasPosition(geometry), (CanvasPoint {-704.0, -51.0}));
    EXPECT_EQ(CanvasPosition(SspGeometry(CanvasPoint {12.5, 7.25}, CanvasSize {100.0, 60.0})), (CanvasPoint {12.5, 7.25}));
}

TEST(SystemLayoutTest, ColumnsFollowTheLongestChainAndBuiltInsComeLast) {
    const auto columns = LayoutColumns(test::EsminiLidarView());

    EXPECT_EQ(columns.at("esmini"), 0);
    EXPECT_EQ(columns.at("lidar"), 1);
    EXPECT_EQ(columns.at("view"), 2);
}

TEST(SystemLayoutTest, CyclesDoNotGrowColumnsForever) {
    ssp::SsdDocument document;
    document.components = {FmuComponent("a", "/a.fmu", {In("In"), Out("Out")}), FmuComponent("b", "/b.fmu", {In("In"), Out("Out")}),
                           BuiltIn("writer", cosim::NodeKind::kTraceWriter, {In("OSMPIn")})};
    document.connections = {Link("a", "Out", "b", "In"), Link("b", "Out", "a", "In"), Link("b", "Out", "writer", "OSMPIn")};

    const auto columns = LayoutColumns(document);

    EXPECT_LT(columns.at("a"), 3);
    EXPECT_LT(columns.at("b"), 3);
    EXPECT_GT(columns.at("writer"), std::max(columns.at("a"), columns.at("b")));
    EXPECT_EQ(LayoutColumns(document), columns);
}

TEST(SystemLayoutTest, AutoLayoutPlacesColumnsWithoutOverlap) {
    ssp::SsdDocument document = test::EsminiLidarView();
    document.components.push_back(BuiltIn("writer", cosim::NodeKind::kTraceWriter, {In("OSMPIn")}));
    const std::map<std::string, CanvasSize> sizes {{"esmini", {220, 90}}, {"lidar", {240, 120}}, {"view", {200, 110}}, {"writer", {180, 70}}};

    const auto positions = AutoLayout(document, sizes);

    ASSERT_EQ(positions.size(), 4U);
    const double column = 240.0 + kLayoutColumnGap;
    EXPECT_EQ(positions.at("esmini"), (CanvasPoint {0.0, 0.0}));
    EXPECT_EQ(positions.at("lidar"), (CanvasPoint {column, 0.0}));
    EXPECT_EQ(positions.at("view"), (CanvasPoint {2.0 * column, 0.0}));
    EXPECT_EQ(positions.at("writer"), (CanvasPoint {2.0 * column, 110.0 + kLayoutRowGap}));
    EXPECT_EQ(AutoLayout(document, sizes), positions);
}

TEST(SystemLayoutTest, AutoLayoutKeepsGeometryAndPlacesTheRestBelow) {
    ssp::SsdDocument document = test::EsminiLidarView();
    document.components[0].geometry = ssp::SsdGeometry {"100", "0", "300", "100"};   // canvas: top -100, bottom 0
    document.components[1].geometry = ssp::SsdGeometry {"400", "-50", "600", "50"};  // canvas: top -50, bottom 50 with size 100
    const std::map<std::string, CanvasSize> sizes {{"esmini", {200, 100}}, {"lidar", {200, 100}}, {"view", {200, 100}}};

    const auto laid_out = AutoLayout(document, sizes);
    const auto all = NodePositions(document, sizes);

    ASSERT_EQ(laid_out.size(), 1U);
    EXPECT_EQ(laid_out.at("view").x, 100.0);
    EXPECT_EQ(laid_out.at("view").y, 50.0 + 2.0 * kLayoutRowGap);
    ASSERT_EQ(all.size(), 3U);
    EXPECT_EQ(all.at("esmini"), (CanvasPoint {100.0, -100.0}));
    EXPECT_EQ(all.at("lidar"), (CanvasPoint {400.0, -50.0}));
}

TEST(SystemLayoutTest, InvalidGeometryIsLaidOut) {
    ssp::SsdDocument document = test::EsminiLidarView();
    for (auto& component : document.components) {
        component.geometry = ssp::SsdGeometry {"0", "0", "100", "100"};
    }
    document.components[2].geometry = ssp::SsdGeometry {"x", "0", "100", "100"};

    const auto laid_out = AutoLayout(document, {});

    ASSERT_EQ(laid_out.size(), 1U);
    EXPECT_EQ(laid_out.count("view"), 1U);
}

TEST(SystemLayoutTest, NothingToLayOutWhenEveryNodeIsPlaced) {
    ssp::SsdDocument document = test::EsminiLidarView();
    for (auto& component : document.components) {
        component.geometry = ssp::SsdGeometry {"0", "0", "100", "100"};
    }

    EXPECT_TRUE(AutoLayout(document, {}).empty());
    EXPECT_EQ(NodePositions(document, {}).size(), 3U);
}

// The geometry of an easySSP file (esmini -> lidar -> view in a row, large nodes with large gaps).
ssp::SsdDocument EasySspRow() {
    ssp::SsdDocument document = test::EsminiLidarView();
    document.components[0].geometry = ssp::SsdGeometry {"-704.0", "-168.0", "-401.0", "51.0"};
    document.components[1].geometry = ssp::SsdGeometry {"-133.5", "-167.5", "147.5", "44.5"};
    document.components[2].geometry = ssp::SsdGeometry {"838.927918", "-193.076269", "1038.927918", "-33.076269"};
    return document;
}

TEST(SystemLayoutTest, ZeroIsWrittenWithoutSign) {
    const ssp::SsdGeometry geometry = SspGeometry(CanvasPoint {0.0, 0.0}, CanvasSize {200.0, 100.0});

    EXPECT_EQ(geometry.y2, "0");
    EXPECT_EQ(geometry.x1, "0");
}

TEST(CanvasMappingTest, PacksALooseLayoutUntilTheClosestNodesKeepTheColumnGap) {
    const ssp::SsdDocument document = EasySspRow();
    const std::map<std::string, CanvasSize> sizes {{"esmini", {220, 90}}, {"lidar", {240, 120}}, {"view", {200, 110}}};

    const CanvasMapping mapping = ChooseCanvasMapping(document, sizes);

    // esmini and lidar are 570.5 apart and need 220 + the gap: they decide the scale.
    EXPECT_DOUBLE_EQ(mapping.scale, (220.0 + kLayoutColumnGap) / 570.5);
    const auto positions = NodePositions(document, sizes, mapping);
    EXPECT_DOUBLE_EQ(positions.at("lidar").x - (positions.at("esmini").x + 220.0), kLayoutColumnGap);
    EXPECT_GT(positions.at("view").x, positions.at("lidar").x + 240.0 + kLayoutColumnGap);
    // The proportions stay: positions are the geometry's, scaled uniformly (y up in SSP, down on the canvas).
    EXPECT_DOUBLE_EQ(positions.at("esmini").x, -704.0 * mapping.scale);
    EXPECT_DOUBLE_EQ(positions.at("esmini").y, -51.0 * mapping.scale);
    EXPECT_DOUBLE_EQ(positions.at("view").y, 33.076269 * mapping.scale);
}

TEST(CanvasMappingTest, NeverEnlarges) {
    ssp::SsdDocument document = test::EsminiLidarView();
    // Vecosim's own geometry: nodes at their drawn size with small gaps.
    document.components[0].geometry = SspGeometry(CanvasPoint {0, 0}, CanvasSize {200, 100});
    document.components[1].geometry = SspGeometry(CanvasPoint {210, 0}, CanvasSize {200, 100});
    document.components[2].geometry = SspGeometry(CanvasPoint {420, 0}, CanvasSize {200, 100});

    EXPECT_EQ(ChooseCanvasMapping(document, {}).scale, 1.0);
}

TEST(CanvasMappingTest, ScaleOneWithoutTwoPlacedNodesOrForNodesAtOnePlace) {
    ssp::SsdDocument document = test::EsminiLidarView();
    EXPECT_EQ(ChooseCanvasMapping(document, {}).scale, 1.0);
    document.components[0].geometry = ssp::SsdGeometry {"0", "0", "5000", "5000"};
    EXPECT_EQ(ChooseCanvasMapping(document, {}).scale, 1.0);
    document.components[1].geometry = ssp::SsdGeometry {"0", "0", "5000", "5000"};
    EXPECT_EQ(ChooseCanvasMapping(document, {}).scale, 1.0);
}

TEST(CanvasMappingTest, NodesAboveEachOtherNeedOnlyTheRowGap) {
    ssp::SsdDocument document = test::EsminiLidarView();
    document.components.pop_back();
    document.components[0].geometry = ssp::SsdGeometry {"0", "0", "300", "300"};
    document.components[1].geometry = ssp::SsdGeometry {"0", "-1000", "300", "-700"};

    // 1000 apart vertically, 100 high + the row gap needed.
    EXPECT_DOUBLE_EQ(ChooseCanvasMapping(document, {}).scale, (kDefaultNodeSize.height + kLayoutRowGap) / 1000.0);
}

TEST(CanvasMappingTest, HasALowerBound) {
    ssp::SsdDocument document = test::EsminiLidarView();
    document.components.pop_back();
    document.components[0].geometry = ssp::SsdGeometry {"0", "0", "1", "1"};
    document.components[1].geometry = ssp::SsdGeometry {"1e9", "1e9", "1.1e9", "1.1e9"};

    EXPECT_EQ(ChooseCanvasMapping(document, {}).scale, kMinimumCanvasScale);
}

TEST(CanvasMappingTest, ToDocumentIsTheInverseOfToCanvas) {
    const CanvasMapping mapping {0.4};
    const CanvasPoint point {-281.6, 20.4};

    const CanvasPoint back = mapping.ToCanvas(mapping.ToDocument(point));

    EXPECT_DOUBLE_EQ(back.x, point.x);
    EXPECT_DOUBLE_EQ(back.y, point.y);
    EXPECT_DOUBLE_EQ(mapping.ToDocument(CanvasSize {200, 100}).width, 500.0);
    EXPECT_DOUBLE_EQ(mapping.ToDocument(CanvasSize {200, 100}).height, 250.0);
}

TEST(CanvasMappingTest, AMovedNodeGetsGeometryInTheUnitsOfTheFileAndOthersKeepTheirText) {
    const ssp::SsdDocument document = EasySspRow();
    const std::map<std::string, CanvasSize> sizes {{"esmini", {220, 90}}, {"lidar", {240, 120}}, {"view", {200, 110}}};
    const CanvasMapping mapping = ChooseCanvasMapping(document, sizes);
    const CanvasPoint dragged = NodePositions(document, sizes, mapping).at("lidar");
    const CanvasPoint target {dragged.x + 40.0, dragged.y - 20.0};

    const ssp::SsdDocument moved = Move(document, {{"lidar", mapping.ToDocument(target)}}, {{"lidar", mapping.ToDocument(sizes.at("lidar"))}});

    EXPECT_TRUE(moved.components[0].geometry == document.components[0].geometry);
    EXPECT_TRUE(moved.components[2].geometry == document.components[2].geometry);
    const CanvasPoint shown = NodePositions(moved, sizes, mapping).at("lidar");
    EXPECT_NEAR(shown.x, target.x, 1e-9);
    EXPECT_NEAR(shown.y, target.y, 1e-9);
    // SSD units: the drag of 40 canvas units is 40 / scale in the file, and the node covers its drawn area.
    EXPECT_NEAR(*ssp::ParseReal(moved.components[1].geometry->x1), -133.5 + 40.0 / mapping.scale, 1e-6);
    EXPECT_NEAR(*ssp::ParseReal(moved.components[1].geometry->x2) - *ssp::ParseReal(moved.components[1].geometry->x1), 240.0 / mapping.scale, 1e-6);
}

}  // namespace
}  // namespace vecosim::editor
