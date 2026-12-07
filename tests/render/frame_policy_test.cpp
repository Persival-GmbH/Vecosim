// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/frame_policy.h"

#include <cmath>

#include <gtest/gtest.h>

namespace vecosim::render {
namespace {

constexpr float kTolerance = 1e-5F;

TEST(RenderFramePolicyTest, MsaaOffIsOneSample) {
    const SampleLimits limits {8, 8};
    EXPECT_EQ(ClampSampleCount(0, limits), 1);
    EXPECT_EQ(ClampSampleCount(-3, limits), 1);
    EXPECT_EQ(ClampSampleCount(1, limits), 1);
}

TEST(RenderFramePolicyTest, SupportedRequestsAreKept) {
    const SampleLimits limits {32, 32};
    EXPECT_EQ(ClampSampleCount(2, limits), 2);
    EXPECT_EQ(ClampSampleCount(16, limits), 16);
    EXPECT_EQ(ClampSampleCount(32, limits), 32);
}

TEST(RenderFramePolicyTest, TooHighRequestsAreLoweredToEightIfSupported) { EXPECT_EQ(ClampSampleCount(64, SampleLimits {32, 32}), 8); }

TEST(RenderFramePolicyTest, TooHighRequestsAreLoweredToTheMaximumBelowEight) { EXPECT_EQ(ClampSampleCount(8, SampleLimits {4, 4}), 4); }

TEST(RenderFramePolicyTest, TheDepthLimitAlsoApplies) {
    EXPECT_EQ(ClampSampleCount(16, SampleLimits {16, 4}), 4);
    EXPECT_EQ(ClampSampleCount(4, SampleLimits {16, 4}), 4);
}

TEST(RenderFramePolicyTest, BrokenLimitsStillYieldOneSample) { EXPECT_EQ(ClampSampleCount(8, SampleLimits {0, 0}), 1); }

TEST(RenderFramePolicyTest, BackgroundIsLinearizedSoThatGammaCorrectionRestoresIt) {
    const glm::vec4 background {0.62F, 0.72F, 0.82F, 1.0F};

    const glm::vec4 clear_color = SolidPassClearColor(false, background);

    for (int channel = 0; channel < 3; ++channel) {
        EXPECT_NEAR(std::pow(clear_color[channel], 1.0F / 2.2F), background[channel], kTolerance);
    }
    EXPECT_FLOAT_EQ(clear_color.a, 1.0F);
}

TEST(RenderFramePolicyTest, TheSkyCoversTheBackground) { EXPECT_EQ(SolidPassClearColor(true, glm::vec4(0.5F)), glm::vec4(0.0F, 0.0F, 0.0F, 1.0F)); }

TEST(RenderFramePolicyTest, OnlyTheSkyIsToneMapped) {
    EXPECT_TRUE(ToneMappingEnabled(true, false, false));
    EXPECT_FALSE(ToneMappingEnabled(true, true, false));
    EXPECT_FALSE(ToneMappingEnabled(false, false, false));
    EXPECT_FALSE(ToneMappingEnabled(false, true, false));
}

TEST(RenderFramePolicyTest, FalseColorsAreNotToneMapped) { EXPECT_FALSE(ToneMappingEnabled(true, false, true)); }

TEST(RenderFramePolicyTest, FalseColorsDrawEverythingOpaqueWithoutInstancing) {
    EXPECT_TRUE(InstancingEnabled(false));
    EXPECT_FALSE(InstancingEnabled(true));
    EXPECT_TRUE(TransparencyPassEnabled(false));
    EXPECT_FALSE(TransparencyPassEnabled(true));
}

TEST(RenderFramePolicyTest, TranslucentBoxesAreBlendedEvenInFalseColorModes) {
    EXPECT_FALSE(TransparencyPassNeeded(false, false, false)) << "Nothing translucent";
    EXPECT_TRUE(TransparencyPassNeeded(false, true, false));
    EXPECT_FALSE(TransparencyPassNeeded(true, true, false)) << "BLEND primitives are drawn opaque in false color modes";
    EXPECT_TRUE(TransparencyPassNeeded(false, false, true));
    EXPECT_TRUE(TransparencyPassNeeded(true, false, true)) << "Detected objects keep their translucent colors";
}

TEST(RenderFramePolicyTest, WeatherEffectsAreOnOnlyWhenEnabledOnAnOsiSceneInANormalColoringMode) {
    EXPECT_TRUE(WeatherEffectsEnabled(true, false, true));

    EXPECT_FALSE(WeatherEffectsEnabled(false, false, true)) << "The user switched the effects off";
    EXPECT_FALSE(WeatherEffectsEnabled(true, true, true)) << "The haze would make the false colors unreadable";
    EXPECT_FALSE(WeatherEffectsEnabled(true, false, false)) << "A scene without OSI data carries no ground truth weather";
}

TEST(RenderFramePolicyTest, TheHazeFadesIntoTheSkyGreyOrIntoTheBackgroundColor) {
    const glm::vec4 background {0.62F, 0.72F, 0.82F, 1.0F};

    EXPECT_EQ(HazeColor(true, background), glm::vec3(0.74F, 0.76F, 0.80F));
    // Without a sky the geometry has to fade into the background it is drawn on, i.e. the linear clear color.
    EXPECT_EQ(HazeColor(false, background), glm::vec3(SolidPassClearColor(false, background)));
}

TEST(RenderFramePolicyTest, TheShadowPassRunsOnlyForASunThatCastsShadows) {
    EXPECT_TRUE(ShadowPassEnabled(ShadowQuality::kLow, false, false, false));
    EXPECT_TRUE(ShadowPassEnabled(ShadowQuality::kUltra, false, false, false));
    EXPECT_FALSE(ShadowPassEnabled(ShadowQuality::kOff, false, false, false)) << "shadows switched off";
    EXPECT_FALSE(ShadowPassEnabled(ShadowQuality::kMedium, true, false, false)) << "a light at the camera casts no visible shadows";
    EXPECT_FALSE(ShadowPassEnabled(ShadowQuality::kHigh, false, true, false)) << "the ambient mode has no directional light";
    EXPECT_FALSE(ShadowPassEnabled(ShadowQuality::kHigh, false, false, true)) << "false colors show no shading";
}

// Weaker than the pass condition by design: the shader skips the lookup in the ambient mode itself.
TEST(RenderFramePolicyTest, ShadowsAreReceivedUnlessOffOrLitFromTheCamera) {
    EXPECT_TRUE(ShadowsReceived(ShadowQuality::kLow, false));
    EXPECT_FALSE(ShadowsReceived(ShadowQuality::kOff, false));
    EXPECT_FALSE(ShadowsReceived(ShadowQuality::kLow, true));
}

TEST(RenderFramePolicyTest, DisplayToLinearKeepsBlackWhiteAndAlpha) {
    EXPECT_EQ(DisplayToLinear({0.0F, 1.0F, 0.0F, 0.5F}), glm::vec4(0.0F, 1.0F, 0.0F, 0.5F));
    EXPECT_NEAR(DisplayToLinear(glm::vec4(0.5F)).r, std::pow(0.5F, 2.2F), kTolerance);
}

constexpr int kMaxTextureSize = 16384;

TEST(RenderTargetAllocationTest, AFreshAllocationIsRoundedUpToTheGranularity) {
    EXPECT_EQ(RenderTargetAllocation(std::nullopt, PixelSize {1045, 730}, kMaxTextureSize), (PixelSize {1280, 768}));
    EXPECT_EQ(RenderTargetAllocation(std::nullopt, PixelSize {1, 1}, kMaxTextureSize), (PixelSize {kRenderTargetGranularity, kRenderTargetGranularity}));
    EXPECT_EQ(RenderTargetAllocation(std::nullopt, PixelSize {512, 256}, kMaxTextureSize), (PixelSize {512, 256})) << "exact multiples stay";
}

TEST(RenderTargetAllocationTest, ResizingWithinTheAllocationKeepsIt) {
    const PixelSize allocated {1280, 768};
    // Dragging a splitter or window edge step by step.
    for (int width = 1045; width <= 1280; width += 7) {
        EXPECT_EQ(RenderTargetAllocation(allocated, PixelSize {width, 730}, kMaxTextureSize), allocated) << width;
    }
    EXPECT_EQ(RenderTargetAllocation(allocated, PixelSize {900, 600}, kMaxTextureSize), allocated) << "slightly smaller";
}

TEST(RenderTargetAllocationTest, GrowingBeyondTheAllocationReallocates) {
    const PixelSize allocated {1280, 768};
    EXPECT_EQ(RenderTargetAllocation(allocated, PixelSize {1281, 700}, kMaxTextureSize), (PixelSize {1536, 768}));
    EXPECT_EQ(RenderTargetAllocation(allocated, PixelSize {1000, 769}, kMaxTextureSize), (PixelSize {1024, 1024}));
}

TEST(RenderTargetAllocationTest, AMuchSmallerViewportShrinksTheAllocation) {
    const PixelSize full_screen {3840, 2304};
    EXPECT_EQ(RenderTargetAllocation(full_screen, PixelSize {1920, 1080}, kMaxTextureSize), (PixelSize {2048, 1280}));
    // Within twice the pixels of a fresh allocation, the allocation is kept.
    EXPECT_EQ(RenderTargetAllocation(PixelSize {2048, 1280}, PixelSize {1600, 1000}, kMaxTextureSize), (PixelSize {2048, 1280}));
}

TEST(RenderTargetAllocationTest, TheRoundingStopsAtTheTextureSizeLimit) {
    EXPECT_EQ(RenderTargetAllocation(std::nullopt, PixelSize {4000, 2000}, 4096), (PixelSize {4096, 2048}));
    EXPECT_EQ(RenderTargetAllocation(std::nullopt, PixelSize {4000, 2000}, 4000), (PixelSize {4000, 2048}));
    // A request beyond the limit is passed on as is; its allocation then fails with a message.
    EXPECT_EQ(RenderTargetAllocation(std::nullopt, PixelSize {5000, 100}, 4096), (PixelSize {5000, 256}));
}

TEST(RenderTargetAllocationTest, PixelSizesCompareByValue) {
    EXPECT_EQ((PixelSize {1, 2}), (PixelSize {1, 2}));
    EXPECT_NE((PixelSize {1, 2}), (PixelSize {2, 1}));
}

}  // namespace
}  // namespace vecosim::render
