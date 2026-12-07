<!--
SPDX-FileCopyrightText: 2026 Persival GmbH
SPDX-License-Identifier: MPL-2.0
-->

# Security policy

## Supported versions

Security fixes are made for the latest release of Vecosim.

## Reporting a vulnerability

Please do not report security vulnerabilities in public issues, discussions or pull requests.

Report them privately through GitHub instead: on the repository's
[Security tab](https://github.com/Persival-GmbH/Vecosim/security), choose "Report a vulnerability". Describe the
problem, the affected version, and how to reproduce it; a proof of concept helps.

We aim to acknowledge your report within a week and will keep you informed about the fix. Once a fix is released, we
publish a security advisory and credit you, unless you prefer to stay anonymous.

## Scope

Vecosim runs simulation models (FMUs) as native code with the user's permissions. Opening a system file runs the FMUs
it references, so only run systems and FMUs from sources you trust. Vecosim's own network input (the TCP connection)
connects only to the address you configure, and the link between the user interface and its engine process listens
only on `127.0.0.1` and requires a random session token.
