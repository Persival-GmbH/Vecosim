// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_ABOUT_ONLINE_HELP_H_
#define VECOSIM_ABOUT_ONLINE_HELP_H_

#include <cstdint>
#include <string>
#include <string_view>

/// The web addresses of Vecosim's online documentation and issue tracker, used by the Help menu. All of them are
/// defined here, so that a move of the website needs a change in this one place only.
namespace vecosim::about {

/// The address under which each version of the documentation has its own folder: `<base><version>/<page>.html`.
inline constexpr std::string_view kDocumentationBaseUrl = "https://persival-gmbh.github.io/Vecosim/vecosim/";

/// Where users report problems: GitHub's choice of the issue templates (bug report, feature request).
inline constexpr std::string_view kReportProblemUrl = "https://github.com/Persival-GmbH/Vecosim/issues/new/choose";

/// The documentation version of the unreleased development state on `main`.
inline constexpr std::string_view kDevelopmentDocumentationVersion = "dev";

/// The documentation version that always redirects to the latest release.
inline constexpr std::string_view kLatestDocumentationVersion = "latest";

/// The pages of the documentation the Help menu links to.
enum class DocumentationPage : std::uint8_t {
    kQuickStart,         ///< Installation and the first run of an example system.
    kUserManual,         ///< The start page of the documentation.
    kKeyboardShortcuts,  ///< The reference of the keyboard shortcuts and mouse controls.
};

/**
 * @brief Returns the documentation version that describes a Vecosim version.
 *
 * Each minor release has its documentation under `X.Y`, without the patch number, since patch releases do not change
 * the documented behavior. A build that is not a release, e.g. from `main` after the last release, still carries the
 * version of the last release, but may have features that only the unreleased `dev` documentation describes, so it
 * links there. A version that is not `X.Y.Z` (CMake's project version always is) links to the latest release.
 *
 * @param vecosim_version The Vecosim version, `X.Y.Z`.
 * @param release_build Whether the build is the release of this version (`kReleaseBuild` in version.h).
 * @return `X.Y` for a release, `dev` for any other build, `latest` for a version that is not `X.Y.Z`.
 */
std::string DocumentationVersion(std::string_view vecosim_version, bool release_build);

/**
 * @brief Returns the address of a page of a documentation version.
 *
 * @param documentation_version The documentation version, e.g. from DocumentationVersion().
 * @param page The page.
 * @return The address, e.g. `https://persival-gmbh.github.io/Vecosim/vecosim/1.0/first-run.html`.
 */
std::string DocumentationUrl(std::string_view documentation_version, DocumentationPage page);

/**
 * @brief Returns the address of a page of the documentation of the running Vecosim.
 *
 * @param page The page.
 * @return The address for the version and the release state of this build.
 */
std::string DocumentationUrl(DocumentationPage page);

}  // namespace vecosim::about

#endif  // VECOSIM_ABOUT_ONLINE_HELP_H_
