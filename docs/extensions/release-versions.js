// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

'use strict'

// Antora extension that turns the content sources of docs/antora-playbook.yml into one documentation version per
// release plus the unreleased development version:
//
// - Every release tag vX.Y.Z becomes version "X.Y". The version comes from the tag name, not from docs/antora.yml,
//   so that old tags (v1.0.0 has `version: ~`) need no change and no tag is ever rewritten. Of several patch releases
//   of one minor version only the highest is published, e.g. v1.0.2 replaces v1.0.1 as version 1.0.
// - Content from a branch or the working tree (the source with `version: dev` in the playbook) is marked as a
//   prerelease, so Antora never treats it as the latest version, and is shown as "dev (unreleased)".
// - Screenshots are stored with Git LFS. Antora reads tags from the Git objects, where an LFS file is only a small
//   pointer, so the pointers of release tags are replaced with the real files through `git lfs smudge`, which also
//   downloads missing objects.
// - Every page of the latest release is also reachable under the version segment "latest" (vecosim/latest/<page>.html),
//   as a static redirect to vecosim/<version>/<page>.html, so a link to the latest documentation keeps working across
//   releases. Antora's own urls.latest_version_segment does not fit: with the static redirect facility, the only one
//   GitHub Pages supports, it publishes the pages under either "latest" or the version number, never both.
// - The pages of the unversioned documentation that v1.0.0 was first published with (e.g. vecosim/installation.html)
//   redirect to the latest release too, so old links keep working.
// - Tags whose docs/antora.yml has the same version (several patch releases of 1.0 with `version: ~`) are merged by
//   Antora into one bucket before this extension runs; they are split up again by origin.

const { execFileSync } = require('node:child_process')

const RELEASE_TAG_RX = /^v(\d+)\.(\d+)\.(\d+)$/
const LFS_POINTER_PREFIX = 'version https://git-lfs.github.com/spec/v1'
// An LFS pointer file is about 130 bytes; larger files are never pointers.
const LFS_POINTER_MAX_SIZE = 1024
const DEV_DISPLAY_VERSION = 'dev (unreleased)'
const LATEST_VERSION_SEGMENT = 'latest'

/**
 * Parses a release tag.
 * @param {string} tag - The tag name, e.g. "v1.0.2".
 * @returns {{version: string, patch: number} | undefined} The documentation version, e.g. "1.0", and the patch number;
 *   undefined if the tag is not a release tag vX.Y.Z.
 */
function parseReleaseTag (tag) {
  const match = RELEASE_TAG_RX.exec(tag)
  if (!match) return undefined
  return { version: `${Number(match[1])}.${Number(match[2])}`, patch: Number(match[3]) }
}

/**
 * Returns the tag a component version bucket was read from, or undefined for a branch or the working tree.
 * @param {object} bucket - A component version bucket of the aggregated content.
 * @returns {string | undefined} The tag name.
 */
function tagOf (bucket) {
  const origin = (bucket.origins || [])[0]
  return origin && origin.reftype === 'tag' ? origin.refname : undefined
}

/**
 * Tells whether a file is published content, i.e. in a module. Antora collects every file below the start path, also
 * e.g. a git-ignored local build output in docs/build, but publishes only the files in modules/.
 * @param {object} file - A file of a component version bucket.
 * @returns {boolean} True for a file in a module.
 */
function isModuleFile (file) {
  return file.path.startsWith('modules/')
}

/**
 * Tells whether a file is a Git LFS pointer instead of the real file.
 * @param {Buffer | undefined} contents - The contents of the file.
 * @returns {boolean} True for an LFS pointer.
 */
function isLfsPointer (contents) {
  return Boolean(contents) && contents.length <= LFS_POINTER_MAX_SIZE && contents.toString('utf8').startsWith(LFS_POINTER_PREFIX)
}

/**
 * Replaces Git LFS pointer files with the files they point to.
 * @param {object} bucket - A component version bucket read from a tag.
 * @param {object} logger - The extension's logger.
 */
function resolveLfsPointers (bucket, logger) {
  const origin = bucket.origins[0]
  // A pointer must become the real file, so smudging must not be skipped by the caller's environment.
  const env = { ...process.env, GIT_DIR: origin.gitdir }
  delete env.GIT_LFS_SKIP_SMUDGE
  let count = 0
  for (const file of bucket.files) {
    if (!isModuleFile(file) || !isLfsPointer(file.contents)) continue
    let contents
    try {
      contents = execFileSync('git', ['lfs', 'smudge', '--', file.path], {
        cwd: origin.gitdir,
        env,
        input: file.contents,
        maxBuffer: 256 * 1024 * 1024,
        stdio: ['pipe', 'pipe', 'pipe'],
      })
    } catch (err) {
      const detail = err.stderr ? err.stderr.toString().trim() : err.message
      throw new Error(
        `Could not get the Git LFS file ${file.path} of ${origin.refname}: ${detail}. ` +
          'Install Git LFS (git lfs install) and make sure the remote is reachable.'
      )
    }
    if (isLfsPointer(contents)) {
      throw new Error(`Git LFS returned only the pointer of ${file.path} of ${origin.refname}; check the Git LFS setup.`)
    }
    file.contents = contents
    if (file.stat) file.stat.size = contents.length
    count++
  }
  if (count) logger.info('Resolved %d Git LFS files of %s', count, origin.refname)
}

/**
 * Fails if the working tree still has Git LFS pointers, which would be published as broken images.
 * @param {object} bucket - A component version bucket read from a branch or the working tree.
 */
function checkNoLfsPointers (bucket) {
  const pointer = bucket.files.find((file) => isModuleFile(file) && isLfsPointer(file.contents))
  if (pointer) {
    throw new Error(`${pointer.path} is a Git LFS pointer, not the real file. Run git lfs pull --include "docs/**" first.`)
  }
}

/**
 * Splits a component version bucket that Antora merged from several origins back into one bucket per origin. Antora
 * merges buckets with the same version before this extension runs, e.g. all tags whose docs/antora.yml has
 * `version: ~`, as v1.0.0 has.
 * @param {object} bucket - A component version bucket.
 * @returns {object[]} One bucket per origin.
 */
function splitByOrigin (bucket) {
  const origins = bucket.origins || []
  if (origins.length <= 1) return [bucket]
  return origins.map((origin) => {
    const part = structuredClone(origin.descriptor)
    if (Array.isArray(part.nav)) Object.defineProperty(part.nav, 'origin', { configurable: true, value: origin, writable: true })
    part.files = bucket.files.filter((file) => file.src.origin === origin)
    part.origins = [origin]
    return part
  })
}

/**
 * Gives the release buckets their version from the tag, drops all but the highest patch release of each minor version
 * and marks everything that is not from a tag as the unreleased development version.
 * @param {object[]} contentAggregate - The component version buckets.
 * @param {object} logger - The extension's logger.
 * @returns {object[]} The buckets to publish.
 */
function assignReleaseVersions (contentAggregate, logger) {
  const newest = new Map() // "version@name" -> { bucket, tag, patch }
  const result = []
  for (const bucket of contentAggregate.flatMap(splitByOrigin)) {
    const tag = tagOf(bucket)
    if (tag === undefined) {
      bucket.prerelease = true
      bucket.displayVersion = DEV_DISPLAY_VERSION
      result.push(bucket)
      continue
    }
    const release = parseReleaseTag(tag)
    if (!release) {
      logger.warn('Skipping the tag %s, which is not a release tag vX.Y.Z', tag)
      continue
    }
    const key = `${release.version}@${bucket.name}`
    const previous = newest.get(key)
    if (previous && previous.patch > release.patch) {
      logger.info('Skipping %s: %s is published as version %s', tag, previous.tag, release.version)
      continue
    }
    if (previous) logger.info('Skipping %s: %s is published as version %s', previous.tag, tag, release.version)
    newest.set(key, { bucket, tag, patch: release.patch })
  }
  if (!newest.size) logger.warn('No release tag vX.Y.Z found (git fetch --tags); the site has only the unreleased version')
  for (const [, { bucket, tag }] of newest) {
    const { version } = parseReleaseTag(tag)
    bucket.version = version
    bucket.displayVersion = version
    delete bucket.prerelease
    result.push(bucket)
  }
  const versions = new Set()
  for (const bucket of result) {
    const key = `${bucket.version}@${bucket.name}`
    if (versions.has(key)) {
      throw new Error(`Two content sources produce version ${key}; the development version must not be named like a release`)
    }
    versions.add(key)
  }
  return result
}

/**
 * Registers an alias without making it the page's preferred alias, which Antora uses to follow renamed pages
 * across versions in the version menu.
 * @param {object} contentCatalog - The content catalog.
 * @param {string} spec - The resource ID of the alias.
 * @param {object} page - The page the alias redirects to.
 */
function registerRedirect (contentCatalog, spec, page) {
  const hadRel = 'rel' in page
  const rel = page.rel
  contentCatalog.registerPageAlias(spec, page)
  if (hadRel) page.rel = rel
  else delete page.rel
}

/**
 * Registers aliases for the pages of each component's latest release under the version segment "latest" and in the
 * unversioned URL space of v1.0.0, so these URLs redirect to the pages of the latest release. Pages that the latest
 * release renamed (with page-aliases) get these URLs under their old names too.
 * @param {object} contentCatalog - The content catalog, after the page aliases of the documents are registered.
 */
function registerLatestAliases (contentCatalog) {
  for (const component of contentCatalog.getComponents()) {
    const latest = component.latest
    if (!latest || latest.prerelease) continue
    const taken = new Set(component.versions.map((componentVersion) => componentVersion.version))
    if (taken.has(LATEST_VERSION_SEGMENT)) {
      throw new Error(`The component ${component.name} has a version named "${LATEST_VERSION_SEGMENT}", which is reserved for the latest release`)
    }
    // The unversioned URLs are only free if no version is unversioned.
    const aliasVersions = taken.has('') ? [LATEST_VERSION_SEGMENT] : [LATEST_VERSION_SEGMENT, '_']
    const query = { component: component.name, version: latest.version }
    const targets = []
    for (const page of contentCatalog.findBy({ ...query, family: 'page' })) if (page.out) targets.push([page.src, page])
    for (const alias of contentCatalog.findBy({ ...query, family: 'alias' })) {
      if (alias.rel && alias.rel.out && alias.rel.src.version === latest.version) targets.push([alias.src, alias.rel])
    }
    for (const [src, page] of targets) {
      for (const version of aliasVersions) {
        registerRedirect(contentCatalog, `${version}@${component.name}:${src.module}:${src.relative}`, page)
      }
    }
  }
}

module.exports.register = function () {
  const logger = this.getLogger('release-versions')

  this.on('contentAggregated', ({ contentAggregate }) => {
    const published = assignReleaseVersions(contentAggregate, logger)
    for (const bucket of published) {
      if (tagOf(bucket) === undefined) checkNoLfsPointers(bucket)
      else resolveLfsPointers(bucket, logger)
    }
    contentAggregate.splice(0, contentAggregate.length, ...published)
  })

  // After the conversion, so that the documents' own page-aliases are registered first and keep tracking renamed
  // pages across versions.
  this.on('documentsConverted', ({ contentCatalog }) => registerLatestAliases(contentCatalog))
}
