<!--
SPDX-FileCopyrightText: 2026 Persival GmbH
SPDX-License-Identifier: MPL-2.0
-->

# Contributing to Vecosim

Thank you for your interest in Vecosim! Bug reports, ideas and pull requests are welcome. Vecosim is maintained by
Persival GmbH; support is provided through GitHub Issues on a best-effort basis.

## Reporting bugs and proposing features

- Search the [issues](https://github.com/Persival-GmbH/Vecosim/issues) first; maybe someone has reported it already.
- Open a bug report or a feature request with the issue templates. For a bug, include the Vecosim version
  (`vecosim --version`), your Ubuntu version and GPU, the steps to reproduce it and the log file
  (Help > Open Log Folder).
- Security vulnerabilities are not reported in public issues; see [SECURITY.md](SECURITY.md).
- Before you start on a larger change, open an issue to discuss it, so your work fits the project's direction.

## Development workflow

1. Fork the repository and create a feature branch from `main`.
2. Build and test as described in [README.md](README.md#building-on-linux) (Ubuntu 24.04).
3. Commit with a sign-off (see [below](#developer-certificate-of-origin)).
4. Open a pull request into `main`. CI builds and tests it (Linux, also with AddressSanitizer and
   UndefinedBehaviorSanitizer), checks formatting and static analysis, and checks the sign-offs. A failing check
   blocks the merge.
5. A maintainer reviews your pull request. Please keep pull requests focused on one topic.

`main` is the only long-lived branch; every change goes through a pull request.

## Conventions

The development conventions, the architecture overview and the build details are in [AGENTS.md](AGENTS.md). They apply
to human and AI contributors alike. In short:

- **C++17**, building with GCC 11 or newer; Qt 6 Widgets with LGPLv3 modules only; no new dependency without its
  version, license and purpose listed and a justification in the pull request.
- **Formatting and static analysis:** run `tools/check_style.sh build` (clang-format and clang-tidy) before you push;
  no new warnings.
- **Tests are mandatory** for added and changed code: GoogleTest for logic, Qt Test for widgets. Run them with
  `ctest --preset debug`. What automated tests cannot cover is listed in the
  [manual test checklist](docs/developer/manual-test-checklist.md); extend it when your change needs it.
- **Errors** go through Vecosim's common reporting mechanism (severity, source and a hint how to fix it), never through
  bare `std::cerr` or silent returns.
- **No telemetry:** Vecosim never collects or transmits usage data.
- **File headers:** every new source file starts with the SPDX header (`SPDX-FileCopyrightText` and
  `SPDX-License-Identifier: MPL-2.0`).
- **Commit messages:** `<type>: <description>`, with the types `feat`, `fix`, `refactor`, `docs`, `test`, `chore`,
  `perf` and `ci`.
- **Changelog:** record user-relevant changes in [CHANGELOG.md](CHANGELOG.md) under "Unreleased".
- American English in code, comments and documentation.

## Developer Certificate of Origin

Every commit needs a sign-off that certifies that you wrote the contribution or otherwise have the right to submit it
under the project's license, as stated in the [Developer Certificate of Origin](https://developercertificate.org)
(DCO). Sign off by committing with `-s`:

```bash
git commit -s -m "fix: keep the camera position when a trace is reopened"
```

This adds a line `Signed-off-by: Your Name <your.email@example.com>` with your author name and email. To sign off the
commits of a branch afterwards, run `git rebase --signoff main` and push with `--force-with-lease`. You can check a
branch locally with `tools/check_dco.sh main`.

Contributions made with AI tools are welcome; by signing off, you take responsibility for them as for any other
contribution.

## License

Vecosim is licensed under the [Mozilla Public License 2.0](LICENSE). By contributing, you agree that your contributions
are licensed under the same license.
