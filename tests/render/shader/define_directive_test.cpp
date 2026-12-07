// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/shader/define_directive.h"

#include <map>
#include <string>

#include <gtest/gtest.h>

namespace vecosim::render {
namespace {

TEST(DefineDirectiveTest, ProcessNullptrInput) {
    const std::map<std::string, std::string> defines;
    EXPECT_TRUE(DefineDirective::Process(nullptr, defines).empty());
}

TEST(DefineDirectiveTest, ProcessEmptyShaderCode) {
    const std::map<std::string, std::string> defines;
    EXPECT_EQ(DefineDirective::Process("", defines), "");
}

TEST(DefineDirectiveTest, ProcessShaderWithoutVersionPutsDefinesFirst) {
    const auto* const shader_code = "uniform float time;\nvoid main() {\n    gl_Position = vec4(0.0);\n}";
    const std::map<std::string, std::string> defines = {{"MAX_LIGHTS", "8"}, {"USE_SHADOWS", "1"}};

    const std::string result = DefineDirective::Process(shader_code, defines);

    EXPECT_NE(result.find("uniform float time;"), std::string::npos);
    EXPECT_NE(result.find("void main() {"), std::string::npos);
    EXPECT_LT(result.find("#define MAX_LIGHTS 8"), result.find("uniform float time;"));
    EXPECT_LT(result.find("#define USE_SHADOWS 1"), result.find("uniform float time;"));
}

TEST(DefineDirectiveTest, ProcessShaderWithVersion) {
    const auto* shader_code = "#version 330 core\nuniform float time;\nvoid main() {\n    gl_Position = vec4(0.0);\n}";
    const std::map<std::string, std::string> defines = {{"MAX_LIGHTS", "8"}, {"USE_SHADOWS", "1"}};

    const std::string result = DefineDirective::Process(shader_code, defines);

    const size_t version_pos = result.find("#version 330 core");
    const size_t define1_pos = result.find("#define MAX_LIGHTS 8");
    const size_t define2_pos = result.find("#define USE_SHADOWS 1");
    const size_t uniform_pos = result.find("uniform float time;");
    ASSERT_NE(version_pos, std::string::npos);
    ASSERT_NE(define1_pos, std::string::npos);
    ASSERT_NE(define2_pos, std::string::npos);
    ASSERT_NE(uniform_pos, std::string::npos);
    EXPECT_LT(version_pos, define1_pos);
    EXPECT_LT(version_pos, define2_pos);
    EXPECT_LT(define1_pos, uniform_pos);
    EXPECT_LT(define2_pos, uniform_pos);
}

TEST(DefineDirectiveTest, ProcessWithEmptyDefines) {
    const auto* const shader_code = "#version 330 core\nuniform float time;\nvoid main() {\n    gl_Position = vec4(0.0);\n}";
    const std::map<std::string, std::string> defines;

    const std::string result = DefineDirective::Process(shader_code, defines);

    EXPECT_NE(result.find("#version 330 core"), std::string::npos);
    EXPECT_NE(result.find("uniform float time;"), std::string::npos);
    EXPECT_NE(result.find("void main() {"), std::string::npos);
    EXPECT_EQ(result.find("#define"), std::string::npos);
}

TEST(DefineDirectiveTest, ProcessWithSingleDefine) {
    const std::map<std::string, std::string> defines = {{"PI", "3.14159"}};
    EXPECT_NE(DefineDirective::Process("#version 330 core\nvoid main() {}", defines).find("#define PI 3.14159"), std::string::npos);
}

TEST(DefineDirectiveTest, ProcessWithMultipleDefines) {
    const std::map<std::string, std::string> defines = {{"MAX_LIGHTS", "8"}, {"USE_SHADOWS", "1"}, {"PI", "3.14159"}, {"EPSILON", "0.001"}};

    const std::string result = DefineDirective::Process("#version 330 core\nvoid main() {}", defines);

    EXPECT_NE(result.find("#define MAX_LIGHTS 8"), std::string::npos);
    EXPECT_NE(result.find("#define USE_SHADOWS 1"), std::string::npos);
    EXPECT_NE(result.find("#define PI 3.14159"), std::string::npos);
    EXPECT_NE(result.find("#define EPSILON 0.001"), std::string::npos);
}

TEST(DefineDirectiveTest, ProcessWithDefinesContainingSpaces) {
    const std::map<std::string, std::string> defines = {{"LIGHT_COLOR", "vec3(1.0, 1.0, 1.0)"}, {"TRANSFORM", "mat4(1.0)"}};

    const std::string result = DefineDirective::Process("#version 330 core\nvoid main() {}", defines);

    EXPECT_NE(result.find("#define LIGHT_COLOR vec3(1.0, 1.0, 1.0)"), std::string::npos);
    EXPECT_NE(result.find("#define TRANSFORM mat4(1.0)"), std::string::npos);
}

TEST(DefineDirectiveTest, ProcessComplexShader) {
    const auto* const shader_code =
        "#version 330 core\n"
        "layout (location = 0) in vec3 aPos;\n"
        "layout (location = 1) in vec3 aNormal;\n"
        "\n"
        "uniform mat4 model;\n"
        "uniform mat4 view;\n"
        "uniform mat4 projection;\n"
        "\n"
        "void main() {\n"
        "    gl_Position = projection * view * model * vec4(aPos, 1.0);\n"
        "}";
    const std::map<std::string, std::string> defines = {{"MAX_LIGHTS", "16"}, {"USE_NORMAL_MAPPING", "1"}};

    const std::string result = DefineDirective::Process(shader_code, defines);

    const size_t version_pos = result.find("#version 330 core");
    const size_t define1_pos = result.find("#define MAX_LIGHTS 16");
    const size_t define2_pos = result.find("#define USE_NORMAL_MAPPING 1");
    const size_t layout_pos = result.find("layout (location = 0)");
    ASSERT_NE(version_pos, std::string::npos);
    ASSERT_NE(define1_pos, std::string::npos);
    ASSERT_NE(define2_pos, std::string::npos);
    ASSERT_NE(layout_pos, std::string::npos);
    EXPECT_LT(version_pos, define1_pos);
    EXPECT_LT(version_pos, define2_pos);
    EXPECT_LT(define1_pos, layout_pos);
    EXPECT_LT(define2_pos, layout_pos);
}

TEST(DefineDirectiveTest, ProcessShaderWithVersionInComment) {
    const char* shader_code =
        "// This shader requires #version 330 or higher\n"
        "#version 330 core\n"
        "void main() {}";
    const std::map<std::string, std::string> defines = {{"TEST", "1"}};

    const std::string result = DefineDirective::Process(shader_code, defines);

    const size_t comment_pos = result.find("// This shader requires #version 330 or higher");
    const size_t version_pos = result.find("#version 330 core");
    const size_t define_pos = result.find("#define TEST 1");
    ASSERT_NE(comment_pos, std::string::npos);
    ASSERT_NE(version_pos, std::string::npos);
    ASSERT_NE(define_pos, std::string::npos);
    EXPECT_LT(comment_pos, version_pos);
    EXPECT_LT(version_pos, define_pos);
}

TEST(DefineDirectiveTest, SpdxHeaderCommentsBeforeTheVersionArePreserved) {
    const char* shader_code =
        "// SPDX-License-Identifier: MPL-2.0\n"
        "\n"
        "#version 450\n"
        "void main() {}";

    const std::string result = DefineDirective::Process(shader_code, {{"USE_INSTANCING", "1"}});

    EXPECT_EQ(result.find("// SPDX-License-Identifier: MPL-2.0"), 0U);
    EXPECT_LT(result.find("#version 450"), result.find("#define USE_INSTANCING 1"));
}

}  // namespace
}  // namespace vecosim::render
