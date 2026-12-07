#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0
#
# Checks the Developer Certificate of Origin sign-off (https://developercertificate.org) of every commit in a range:
# each commit except merge commits needs a "Signed-off-by:" trailer with its author's name and email, as written by
# `git commit -s`.
#
# Usage: tools/check_dco.sh <base revision> [head revision]
#   Checks the commits reachable from head (default: HEAD) but not from base, e.g. the commits of a pull request:
#   tools/check_dco.sh origin/main

set -euo pipefail

if [[ $# -lt 1 || $# -gt 2 ]]; then
    echo "Usage: $0 <base revision> [head revision]" >&2
    exit 2
fi
readonly BASE="$1"
readonly HEAD="${2:-HEAD}"

missing=0
checked=0
while read -r commit; do
    checked=$((checked + 1))
    author="$(git log -1 --format='%an <%ae>' "${commit}")"
    if ! git log -1 --format='%(trailers:key=Signed-off-by,valueonly)' "${commit}" | grep -Fxq "${author}"; then
        echo "::error::Commit $(git log -1 --format='%h "%s"' "${commit}") has no sign-off by its author ${author}."
        missing=$((missing + 1))
    fi
done < <(git rev-list --no-merges "${BASE}..${HEAD}")

if [[ ${missing} -gt 0 ]]; then
    cat >&2 <<EOF

${missing} of ${checked} commits lack a Developer Certificate of Origin sign-off. Sign them off with:
    git rebase --signoff ${BASE}
    git push --force-with-lease
See CONTRIBUTING.md.
EOF
    exit 1
fi
echo "All ${checked} commits are signed off."
