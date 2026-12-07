// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/shader/shader_library.h"

#include <string>

#include <gtest/gtest.h>

#include "render/shader/define_directive.h"
#include "render/shader/include_directive.h"

namespace vecosim::render {
namespace {

TEST(ShaderLibraryTest, EmbedsTheForwardShadingShaders) {
    for (const char* file : {"forward.vs.glsl", "solid_pass.fs.glsl", "screen.vs.glsl", "screen.fs.glsl", "pbr.glsl", "shade.glsl", "regular_pass_uniforms.glsl"}) {
        EXPECT_NE(EmbeddedShaderSource(file), nullptr) << file;
    }
}

TEST(ShaderLibraryTest, UnknownFileIsNull) { EXPECT_EQ(EmbeddedShaderSource("does_not_exist.glsl"), nullptr); }

TEST(ShaderLibraryTest, EmbeddedContentMatchesTheSourceFile) {
    const std::string source = EmbeddedShaderSource("constants.glsl");

    EXPECT_NE(source.find("SPDX-License-Identifier: MPL-2.0"), std::string::npos);
    EXPECT_NE(source.find("const float M_PI"), std::string::npos);
}

// Every stage must preprocess without missing includes, and the result must keep #version as its first directive.
TEST(ShaderLibraryTest, AllShaderStagesResolveTheirIncludes) {
    for (const char* stage : {"forward.vs.glsl", "solid_pass.fs.glsl", "transparent.fs.glsl", "screen.vs.glsl", "screen.fs.glsl", "atmospheric_haze.vs.glsl",
                              "atmospheric_haze.fs.glsl", "rain_streak.vs.glsl", "rain_streak.fs.glsl"}) {
        std::string processed;
        ASSERT_NO_THROW(processed = IncludeDirective::Process(EmbeddedShaderSource(stage), EmbeddedShaderFiles())) << stage;
        processed = DefineDirective::Process(processed.c_str(), {{"TEST_DEFINE", "1"}});

        EXPECT_EQ(processed.find("#include"), std::string::npos) << stage;
        const std::size_t version = processed.find("#version");
        ASSERT_NE(version, std::string::npos) << stage;
        EXPECT_LT(version, processed.find("#define TEST_DEFINE 1")) << stage;
    }
}

// The solid pass includes pbr.glsl directly and through shade.glsl; a second copy would not compile.
TEST(ShaderLibraryTest, SolidPassContainsEachFunctionOnce) {
    const std::string processed = IncludeDirective::Process(EmbeddedShaderSource("solid_pass.fs.glsl"), EmbeddedShaderFiles());

    const std::string definition = "float DistributionGGX(";
    const std::size_t first = processed.find(definition);
    ASSERT_NE(first, std::string::npos);
    EXPECT_EQ(processed.find(definition, first + 1), std::string::npos);
}

}  // namespace
}  // namespace vecosim::render
