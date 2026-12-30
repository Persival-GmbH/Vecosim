<!-- SPDX-FileCopyrightText: 2026 Persival GmbH -->
<!-- SPDX-License-Identifier: MPL-2.0 -->

# Documentation versions

The documentation website <https://persival-gmbh.github.io/Vecosim/> has one version per minor release of Vecosim and
the unreleased version `dev`. One build of `.github/workflows/docs.yml` publishes all of them.

## Versions

| Version | Built from | Shown as |
|---|---|---|
| `X.Y` | the release tag `vX.Y.Z` with the highest `Z` (a patch release replaces the documentation of its minor version) | `X.Y`; the highest is the latest release and the default |
| `dev` | `main` on the website; the working tree in a local build; the pull request in its CI build | `dev (unreleased)`, with a caution note on every page, never the latest version |

Only tags of the form `vX.Y.Z` count as releases; tags such as `v1.2.0-rc.1` are ignored. Pages of an older release
have a note that links to the same page in the latest release.

The version comes from the tag name, not from `docs/antora.yml`, which has no `version` key. This is done by the
Antora extension `docs/extensions/release-versions.js`, because `v1.0.0` was tagged with `version: ~` (one unversioned
site) and tags are never rewritten. The extension also replaces the Git LFS pointers of the screenshots in the tags
with the real files (`git lfs smudge`), because Antora reads tags from the Git objects.

## URL scheme

The URLs are stable; links from Vecosim (e.g. the Help menu) and from elsewhere may rely on them:

| Link to | URL |
|---|---|
| a page of release `X.Y` (e.g. Vecosim 1.0.2 links to `1.0`) | `https://persival-gmbh.github.io/Vecosim/vecosim/X.Y/<page>.html` |
| a page of the latest release | `https://persival-gmbh.github.io/Vecosim/vecosim/latest/<page>.html` |
| a page of the unreleased version (builds that are not a release) | `https://persival-gmbh.github.io/Vecosim/vecosim/dev/<page>.html` |
| the start page of the latest release | `https://persival-gmbh.github.io/Vecosim/` |

`<page>` is the name of the AsciiDoc file in `docs/modules/ROOT/pages` without `.adoc`, e.g. `installation`; the start
page is `index`. The pages of a release are at `X.Y`; `latest` and the site root are static redirects to the latest
release, so a link to `latest` keeps working across releases and a link to `X.Y` keeps showing that release. A page
added after the latest release has no `latest` URL until it is released. The unversioned URLs that `v1.0.0` was first
published with (`.../vecosim/<page>.html`) redirect to the latest release too. A page that the latest release renamed
(with `:page-aliases:` naming the old file) keeps these URLs under its old name; a page that the latest release removed
loses its `latest` and unversioned URLs, but keeps those of the releases that have it.

Antora's own `urls.latest_version_segment` is not used: with the static redirect facility, the only one GitHub Pages
supports, it publishes the latest release under either `latest` or its version number, never both. The extension adds
the `latest` redirects instead.

## Cutting the documentation for a release

Nothing beyond the release itself: pushing the tag `vX.Y.Z` (see "Releases" in the README) runs the workflow, which
publishes `X.Y` from the tag, makes it the latest release if it is the highest, and rebuilds `dev` from `main`.
Before tagging, check that the documentation on `main` describes the release, since the tag freezes it. To correct the
documentation of a release, release a patch version; the documentation of a tag cannot be changed afterwards.

A push to `main` that changes `docs/` republishes the site with the new `dev`; the released versions stay as they were.

**Patch releases from a branch:** a tag push runs the `docs.yml` of the tagged commit. A patch release `v1.0.Z` tagged
on a branch made from `v1.0.0` would run the old, unversioned workflow and replace the whole site with one unversioned
version. Before tagging on such a branch, bring this versioned documentation setup onto it (`.github/workflows/docs.yml`,
`.github/actions/lfs-pull`, `docs/antora-playbook.yml`, `docs/extensions`, `docs/supplemental-ui`); afterwards, or if
it went wrong, run the workflow by hand on `main` (Actions > Documentation > Run workflow), which always publishes every
version. Tags made on `main` after this setup was merged need nothing.

## Building locally

From the repository root, with Node.js 20 and Git LFS:

```bash
git fetch --tags
git lfs pull --include "docs/**"
npx antora@3 docs/antora-playbook.yml
```

The site in `docs/build/site` has the working tree as `dev` and every local release tag; the screenshots of the tags
are downloaded from Git LFS if they are not in the local LFS store yet. The build fails if a screenshot is still a
Git LFS pointer, and warns if there is no release tag.
