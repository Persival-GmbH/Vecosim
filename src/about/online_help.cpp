// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "about/online_help.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>

#include "version.h"

namespace vecosim::about {
namespace {

bool IsNumber(const std::string_view text) {
    return !text.empty() && std::all_of(text.begin(), text.end(), [](const char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; });
}

// The page's AsciiDoc file name in docs/modules/ROOT/pages without ".adoc", which Antora turns into "<name>.html".
std::string_view PageName(const DocumentationPage page) {
    switch (page) {
        case DocumentationPage::kQuickStart:
            return "first-run";
        case DocumentationPage::kKeyboardShortcuts:
            return "keyboard-shortcuts";
        case DocumentationPage::kUserManual:
            break;
    }
    return "index";
}

}  // namespace

std::string DocumentationVersion(const std::string_view vecosim_version, const bool release_build) {
    const std::size_t first_dot = vecosim_version.find('.');
    const std::size_t second_dot = first_dot == std::string_view::npos ? std::string_view::npos : vecosim_version.find('.', first_dot + 1);
    if (second_dot == std::string_view::npos || !IsNumber(vecosim_version.substr(0, first_dot)) || !IsNumber(vecosim_version.substr(first_dot + 1, second_dot - first_dot - 1)) ||
        !IsNumber(vecosim_version.substr(second_dot + 1))) {
        return std::string(kLatestDocumentationVersion);
    }
    if (!release_build) {
        return std::string(kDevelopmentDocumentationVersion);
    }
    return std::string(vecosim_version.substr(0, second_dot));
}

std::string DocumentationUrl(const std::string_view documentation_version, const DocumentationPage page) {
    std::string url(kDocumentationBaseUrl);
    url.append(documentation_version).append("/").append(PageName(page)).append(".html");
    return url;
}

std::string DocumentationUrl(const DocumentationPage page) { return DocumentationUrl(DocumentationVersion(kVersion, kReleaseBuild), page); }

}  // namespace vecosim::about
