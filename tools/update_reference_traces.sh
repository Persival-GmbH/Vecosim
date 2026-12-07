#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0
#
# Regenerates the reference traces of the end-to-end tests in tests/data/e2e: builds the tests
# and runs the reference systems with VECOSIM_UPDATE_REFERENCE_TRACES=1, which copies their traces over the references
# instead of comparing. Review the change in the pull request: the sizes and frame counts of the traces, and why they
# changed (e.g. a new esmini version). The references are stored with Git LFS.
#
# Usage: tools/update_reference_traces.sh [build folder]   (default: build, the debug preset's folder)

set -euo pipefail

readonly ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
readonly BUILD="${1:-${ROOT}/build}"
readonly TESTS="${BUILD}/tests/e2e/vecosim_e2e_tests"

cmake --build "${BUILD}" --target vecosim_e2e_tests
VECOSIM_UPDATE_REFERENCE_TRACES=1 "${TESTS}" --gtest_filter='EndToEndTest.*MatchesItsReference'
echo "Reference traces in ${ROOT}/tests/data/e2e:"
for trace in "${ROOT}"/tests/data/e2e/*.osi; do
    echo "  $(basename "${trace}"): $(stat -c %s "${trace}") bytes"
done
