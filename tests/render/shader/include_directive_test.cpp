// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/shader/include_directive.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <stdexcept>
#include <string>

#include <gtest/gtest.h>

namespace vecosim::render {
namespace {

/// A small include tree: math.glsl includes add, multiply and pow; pow includes multiply again.
const std::map<std::string, std::string> kFiles {
    {"add.glsl", "int Add(int a, int b)\n{\n    return a + b;\n}\n"},
    {"multiply.glsl", "int multiply(int a, int b)\n{\n    return a * b;\n}\n"},
    {"pow.glsl", "#include \"multiply.glsl\"\n\nint pow(int x, int n)\n{\n    return multiply(x, n);\n}\n"},
    {"math.glsl", "#include \"add.glsl\"\n#include \"multiply.glsl\"\n#include \"pow.glsl\"\n\nint calc(int a, int b)\n{\n    return 1;\n}\n"},
    {"shading.glsl", "vec4 shade()\n{\n    return vec4(1.0, 0.0, 0.0, 1.0);\n}\n"},
};

constexpr const char* kIncludingShader =
    "#version 330 core\n"
    "out vec4 FragColor;\n"
    "#include \"math/math.glsl\"\n"
    "#include \"shade/shading.glsl\"\n"
    "void main()\n"
    "{\n"
    "    FragColor = shade();\n"
    "}";

constexpr const char* kExpectedShader =
    "#version 330 core\n"
    "out vec4 FragColor;\n"
    "int Add(int a, int b) { return a + b; }\n"
    "int multiply(int a, int b) { return a * b; }\n"
    "int pow(int x, int n) { return multiply(x, n); }\n"
    "int calc(int a, int b) { return 1; }\n"
    "vec4 shade() { return vec4(1.0, 0.0, 0.0, 1.0); }\n"
    "void main() { FragColor = shade(); }";

std::string WithoutWhitespace(std::string text) {
    text.erase(std::remove_if(text.begin(), text.end(), [](const unsigned char character) { return std::isspace(character) != 0; }), text.end());
    return text;
}

std::size_t Occurrences(const std::string& text, const std::string& part) {
    std::size_t count = 0;
    for (std::size_t position = text.find(part); position != std::string::npos; position = text.find(part, position + 1)) {
        ++count;
    }
    return count;
}

TEST(ShaderIncludeDirectiveTest, ResolvesNestedIncludes) { EXPECT_EQ(WithoutWhitespace(IncludeDirective::Process(kIncludingShader, kFiles)), WithoutWhitespace(kExpectedShader)); }

TEST(ShaderIncludeDirectiveTest, IncludesEveryFileOnlyOnce) {
    const std::string result = IncludeDirective::Process("#include \"pow.glsl\"\n#include \"multiply.glsl\"\n#include \"math.glsl\"\n", kFiles);

    EXPECT_EQ(Occurrences(result, "int multiply("), 1U);
    EXPECT_EQ(Occurrences(result, "int pow("), 1U);
    EXPECT_EQ(Occurrences(result, "int Add("), 1U);
}

TEST(ShaderIncludeDirectiveTest, MissingFileThrows) { EXPECT_THROW(IncludeDirective::Process("#include \"math/mat.glsl\"", kFiles), std::runtime_error); }

TEST(ShaderIncludeDirectiveTest, MalformedDirectiveThrows) { EXPECT_THROW(IncludeDirective::Process("#include <math.glsl>", kFiles), std::runtime_error); }

TEST(ShaderIncludeDirectiveTest, NullptrYieldsEmptyString) { EXPECT_EQ(IncludeDirective::Process(nullptr, kFiles), ""); }

TEST(ShaderIncludeDirectiveTest, CommentMentioningIncludeIsKept) {
    const std::string result = IncludeDirective::Process("// uses #include \"missing.glsl\" elsewhere\nvoid main() {}\n", kFiles);

    EXPECT_NE(result.find("// uses #include"), std::string::npos);
}

TEST(ShaderIncludeDirectiveTest, IndentedDirectiveIsResolved) { EXPECT_NE(IncludeDirective::Process("    #include \"add.glsl\"\n", kFiles).find("int Add("), std::string::npos); }

TEST(ShaderIncludeDirectiveTest, FileNameDropsDirectories) {
    EXPECT_EQ(IncludeDirective::IncludedFileName("#include \"../utils/gamma_correction.glsl\""), "gamma_correction.glsl");
    EXPECT_EQ(IncludeDirective::IncludedFileName("#include \"pbr.glsl\""), "pbr.glsl");
}

}  // namespace
}  // namespace vecosim::render
