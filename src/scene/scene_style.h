// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_SCENE_SCENE_STYLE_H_
#define VECOSIM_SCENE_SCENE_STYLE_H_

#include <array>
#include <cstddef>
#include <cstdint>

#include <glm/glm.hpp>

namespace vecosim::scene {

/**
 * @brief Central colors and lighting of the rendered 3D scene.
 *
 * The 3D scene keeps its own colors independent of the light/dark UI theme; all scene colors are defined
 * here and nowhere else.
 */
struct SceneStyle {
    static constexpr glm::vec4 kBackground {0.0F, 0.0F, 0.0F, 1.0F};           ///< Default background without sky; configurable in the settings.
    static constexpr glm::vec4 kHostVehicle {0.90F, 0.45F, 0.10F, 1.0F};       ///< Host vehicle of the ground truth.
    static constexpr glm::vec4 kMovingObject {0.20F, 0.45F, 0.80F, 1.0F};      ///< Other moving objects.
    static constexpr glm::vec4 kStationaryObject {0.55F, 0.55F, 0.55F, 1.0F};  ///< Stationary objects.
    static constexpr glm::vec3 kLightDirection {-0.4F, -0.3F, -1.0F};          ///< Direction of the directional light.
    static constexpr float kAmbient = 0.35F;                                   ///< Ambient light share.

    /// @name Lane boundaries, by the OSI classification color; drawn unlit.
    /// @{
    static constexpr glm::vec3 kLaneBoundaryWhite {1.0F, 1.0F, 1.0F};    ///< COLOR_WHITE, and boundaries without a known color.
    static constexpr glm::vec3 kLaneBoundaryYellow {1.0F, 1.0F, 0.0F};   ///< COLOR_YELLOW.
    static constexpr glm::vec3 kLaneBoundaryRed {1.0F, 0.1F, 0.1F};      ///< COLOR_RED.
    static constexpr glm::vec3 kLaneBoundaryBlue {0.2F, 0.4F, 1.0F};     ///< COLOR_BLUE.
    static constexpr glm::vec3 kLaneBoundaryGreen {0.1F, 0.8F, 0.1F};    ///< COLOR_GREEN.
    static constexpr glm::vec3 kLaneBoundaryViolet {0.6F, 0.1F, 0.8F};   ///< COLOR_VIOLET.
    static constexpr glm::vec3 kLaneBoundaryOrange {1.0F, 0.5F, 0.0F};   ///< COLOR_ORANGE.
    static constexpr glm::vec3 kLaneBoundaryNoColor {0.5F, 0.5F, 0.5F};  ///< COLOR_NONE.
    /// @}

    /// Lane centerlines: the base color glTF defines for primitives without a material.
    static constexpr glm::vec4 kLaneCenterline {1.0F, 1.0F, 1.0F, 1.0F};
    /// Bounding box wireframes of moving and stationary objects.
    static constexpr glm::vec4 kBoundingBoxWireframe {0.5F, 0.5F, 0.5F, 1.0F};
    /// Vertical line from a moving object up to its short information label.
    static constexpr glm::vec4 kInformationLine {1.0F, 1.0F, 1.0F, 1.0F};
    /// Text of the labels in the 3D view (short information, coordinate system names).
    static constexpr glm::vec4 kLabelText {1.0F, 1.0F, 1.0F, 1.0F};
    /// Outline around the label text, so it stays readable on light backgrounds.
    static constexpr glm::vec4 kLabelOutline {0.0F, 0.0F, 0.0F, 0.75F};

    /// @name Detected objects: translucent boxes with an outline, drawn unlit in display colors.
    /// @{
    /// Fill of the detected moving objects until the user chooses another color.
    static constexpr glm::vec3 kDetectedMovingObject {1.0F, 0.0F, 0.0F};
    /// Fill of the detected stationary objects until the user chooses another color.
    static constexpr glm::vec3 kDetectedStationaryObject {1.0F, 0.0F, 0.0F};
    /// Opacity of the fill, so that the wrapped ground truth object stays visible.
    static constexpr float kDetectedObjectOpacity = 0.5F;
    /// Outline along the edges of the boxes.
    static constexpr glm::vec4 kDetectedObjectOutline {0.0F, 0.0F, 0.0F, 1.0F};
    /// @}

    /// @name Environmental effects; values as they appear after tone mapping, before gamma correction.
    /// @{
    /// Color distant geometry fades into while a sky is shown: a neutral, slightly cool overcast grey.
    static constexpr glm::vec3 kSkyHaze {0.74F, 0.76F, 0.80F};
    /// Color of the rain streaks. Rain is colorless, so this is a neutral highlight.
    static constexpr glm::vec3 kRainStreak {0.75F, 0.78F, 0.85F};
    /// Color of the road spray: fine droplets scatter all colors alike, so it is a light, neutral gray.
    static constexpr glm::vec3 kRoadSpray {0.80F, 0.82F, 0.85F};
    /// @}

    /// @name Tiles of the OpenMATERIAL 3D colorings: checkers of the dark color and a signal color.
    /// @{
    static constexpr glm::vec3 kOpenMaterialTileDark {0.0F, 0.0F, 0.0F};                  ///< Dark squares of both tile patterns.
    static constexpr glm::vec3 kOpenMaterialMissingTile {1.0F, 0.0F, 0.0F};               ///< Red: material without OpenMATERIAL 3D material.
    static constexpr glm::vec3 kOpenMaterialCorruptedTile {1.0F, 165.0F / 255.0F, 0.0F};  ///< Orange: invalid OpenMATERIAL 3D material.
    /// @}

    /// @name Sensor point clouds: display colors, shown unchanged on screen.
    /// @{
    /// Solid color of a sensor's detections and reflections until the user chooses another one.
    static constexpr glm::vec3 kSensorPointCloud {1.0F, 1.0F, 1.0F};

    /// Number of entries of kPointColormap.
    static constexpr std::size_t kPointColormapSize = 256;

    /**
     * Colormap of the point values, as 0xRRGGBB, from violet (entry 0) over blue, cyan, green and yellow to red
     * (last entry); the established 256 x 1 detection colormap, taken over texel by texel. The smallest value of a
     * range is drawn red and the largest violet.
     */
    static constexpr std::array<std::uint32_t, kPointColormapSize> kPointColormap {
        0x7E06FFU, 0x7D00FFU, 0x7703FFU, 0x6C02FFU, 0x6E00FFU, 0x6600FFU, 0x6400FFU, 0x6100FFU, 0x5C00FFU, 0x5600FFU, 0x5100FFU, 0x4D00FFU, 0x4B00FFU, 0x4300FFU, 0x3E00FFU,
        0x3C00FFU, 0x3900FFU, 0x3400FFU, 0x2D00FFU, 0x2800FFU, 0x2800FFU, 0x1F00FFU, 0x1600FFU, 0x1500FFU, 0x1200FFU, 0x0C00FFU, 0x0800FFU, 0x0300FFU, 0x0000FFU, 0x0001FFU,
        0x0005FFU, 0x0108FFU, 0x020DFFU, 0x0112FFU, 0x0016FFU, 0x001CFFU, 0x001FFFU, 0x0323FFU, 0x002CFFU, 0x002BFFU, 0x0132FFU, 0x0137FFU, 0x003CFFU, 0x0041FFU, 0x0047FFU,
        0x0148FFU, 0x0050FFU, 0x0151FFU, 0x0156FFU, 0x005AFFU, 0x0061FFU, 0x0064FFU, 0x0069FFU, 0x016BFFU, 0x0074FFU, 0x0077FFU, 0x007BFFU, 0x0081FFU, 0x0085FFU, 0x008AFFU,
        0x008FFFU, 0x0191FFU, 0x0099FFU, 0x00A0FFU, 0x00A3FFU, 0x01A8FFU, 0x01ADFFU, 0x00B3FFU, 0x00B7FFU, 0x00BAFFU, 0x00C0FFU, 0x00C6FFU, 0x00C8FFU, 0x00CDFFU, 0x01D2FFU,
        0x00D8FFU, 0x00DDFFU, 0x00E1FFU, 0x02E3FFU, 0x01EDFFU, 0x00EDFFU, 0x00F2FFU, 0x00F7FFU, 0x00FBFFU, 0x00FFFEU, 0x00FFFDU, 0x01FFFFU, 0x00FFF4U, 0x00FFF4U, 0x00FFF1U,
        0x00FFEAU, 0x00FFE5U, 0x00FFE0U, 0x00FFDBU, 0x00FFDDU, 0x00FFD1U, 0x00FFCEU, 0x00FFCBU, 0x00FFC8U, 0x00FFC2U, 0x00FFBCU, 0x00FFB8U, 0x00FFB7U, 0x00FFB2U, 0x00FFAEU,
        0x00FFACU, 0x00FFA5U, 0x00FF9FU, 0x00FF98U, 0x00FF93U, 0x00FF8FU, 0x00FF8BU, 0x00FF85U, 0x00FF83U, 0x00FF80U, 0x00FF79U, 0x00FF73U, 0x00FF6EU, 0x00FF6BU, 0x01FF69U,
        0x00FF60U, 0x00FF5FU, 0x00FF5CU, 0x00FF56U, 0x00FF52U, 0x01FF4CU, 0x00FF48U, 0x00FF48U, 0x00FF3FU, 0x00FF3EU, 0x00FF3CU, 0x00FF35U, 0x00FF2FU, 0x01FF2BU, 0x01FF27U,
        0x00FF25U, 0x00FF1CU, 0x00FF19U, 0x01FF17U, 0x01FF11U, 0x01FF0DU, 0x00FF08U, 0x00FF03U, 0x00FF01U, 0x00FF00U, 0x01FF00U, 0x04FF00U, 0x09FF00U, 0x0FFF00U, 0x17FF00U,
        0x1DFF00U, 0x1FFF00U, 0x26FF01U, 0x2DFF00U, 0x2EFF00U, 0x33FF00U, 0x38FF00U, 0x3DFF00U, 0x42FF00U, 0x45FF00U, 0x47FF00U, 0x52FF00U, 0x52FF00U, 0x56FF00U, 0x5BFF00U,
        0x63FF00U, 0x67FF00U, 0x6BFF00U, 0x6BFF00U, 0x77FF00U, 0x77FF00U, 0x7BFF00U, 0x82FF00U, 0x86FF00U, 0x8BFF01U, 0x90FF00U, 0x90FF01U, 0x9BFF01U, 0x9EFF00U, 0xA2FF00U,
        0xA7FF01U, 0xACFF01U, 0xB0FF00U, 0xB5FF00U, 0xB6FF00U, 0xBDFF00U, 0xC2FF00U, 0xC5FF00U, 0xCAFF00U, 0xD2FF00U, 0xD7FF00U, 0xDEFF00U, 0xE2FF01U, 0xE7FF01U, 0xECFF00U,
        0xEEFF00U, 0xF2FF01U, 0xF7FF01U, 0xFBFF01U, 0xFFFF00U, 0xFFFD00U, 0xFFFB00U, 0xFFF400U, 0xFFF300U, 0xFFED00U, 0xFFE900U, 0xFFE300U, 0xFFDF01U, 0xFFD900U, 0xFFD700U,
        0xFFCF01U, 0xFFCD00U, 0xFFC800U, 0xFFC400U, 0xFFBE00U, 0xFFB800U, 0xFFB400U, 0xFFB300U, 0xFFAC03U, 0xFFA801U, 0xFFA500U, 0xFF9F01U, 0xFF9B00U, 0xFF9601U, 0xFF9101U,
        0xFF8F00U, 0xFF8701U, 0xFF8301U, 0xFF7E00U, 0xFF7A00U, 0xFF7501U, 0xFF7100U, 0xFF6C01U, 0xFF6A00U, 0xFF6101U, 0xFF5902U, 0xFF5601U, 0xFF5200U, 0xFF4C00U, 0xFF4701U,
        0xFF4200U, 0xFF3E01U, 0xFF3B00U, 0xFF3401U, 0xFF3100U, 0xFF2C00U, 0xFF2900U, 0xFF2401U, 0xFF1E02U, 0xFF1B01U, 0xFF1700U, 0xFF1001U, 0xFF1105U, 0xFF0602U, 0xFF0401U,
        0xFF0307U,
    };

    /// Number of entries of kDistinctColors.
    static constexpr std::size_t kDistinctColorCount = 40;

    /// Colors of the points colored by object ID: the object ID modulo kDistinctColorCount picks the entry.
    static constexpr std::array<glm::vec3, kDistinctColorCount> kDistinctColors {{
        {0.12156863F, 0.47058824F, 0.78431373F},  // steel blue
        {0.94509804F, 0.03137255F, 0.36078431F},  // carmine
        {0.2F, 0.62745098F, 0.17254902F},         // forest green
        {0.41568627F, 0.2F, 0.76078431F},         // royal purple
        {1.0F, 0.49803922F, 0.0F},                // orange
        {0.1333333F, 1.0F, 0.654901961F},         // aquamarine
        {0.99608F, 0.00000F, 0.80784F},           // magenta
        {1.0F, 0.84313725F, 0.0F},                // gold
        {0.78431373F, 0.18823529F, 0.54901961F},  // raspberry
        {0.3372549F, 0.3372549F, 0.3372549F},     // dark gray
        {0.176470588F, 0.976470588F, 1.0F},       // cyan
        {0.301960784F, 0.68627451F, 0.2901968F},  // green
        {0.65098039F, 0.80784314F, 0.89019608F},  // light blue
        {0.521568627F, 0.4F, 0.050980392F},       // ochre
        {0.98431373F, 0.39215686F, 0.58823529F},  // rose pink
        {0.69803922F, 0.8745098F, 0.54117647F},   // light green
        {0.0F, 0.0F, 0.51F},                      // navy blue
        {0.99215686F, 0.74901961F, 0.43529412F},  // light orange
        {0.0F, 1.0F, 0.0F},                       // lime
        {0.93333333F, 0.90196078F, 0.52156863F},  // light yellow
        {1.0F, 0.51372549F, 0.98039216F},         // pink
        {0.0F, 0.0F, 1.0F},                       // blue
        {0.46666667F, 0.54509804F, 0.0F},         // olive
        {0.21176471F, 0.39215686F, 0.54509804F},  // dark blue
        {0.85F, 0.69803922F, 0.83921569F},        // lilac
        {0.745098039F, 0.745098039F, 0.0F},       // dark khaki
        {0.0F, 0.7F, 0.9F},                       // dark aqua
        {1.0F, 0.0F, 0.0F},                       // red
        {0.54509804F, 0.23137255F, 0.0F},         // brown
        {0.109803922F, 1.0F, 0.807843137F},       // turquoise
        {0.949F, 0.952F, 0.094F},                 // bright yellow
        {0.0F, 0.278F, 0.619F},                   // ocean blue
        {0.8F, 0.01176F, 0.0F},                   // blood red
        {0.12156F, 0.58823F, 0.59607F},           // teal
        {0.78431373F, 0.07843137F, 0.98039216F},  // violet
        {0.98823F, 0.41176F, 0.33333333F},        // coral
        {0.5254901960F, 0.807843137F, 0.0F},      // yellow green
        {0.41569F, 0.46275F, 0.98824F},           // periwinkle
        {1.0F, 0.929411765F, 0.435294118F},       // pale yellow
        {0.6F, 0.6F, 0.6F},                       // gray
    }};
    /// @}
};

}  // namespace vecosim::scene

#endif  // VECOSIM_SCENE_SCENE_STYLE_H_
