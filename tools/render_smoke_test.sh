#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0
#
# Render smoke test: renders a trace headless under Xvfb with Mesa llvmpipe and fails if the 3D
# view stays blank.
#
# Usage: tools/render_smoke_test.sh <vecosim> <image_check> <trace> [output_dir]

set -euo pipefail

readonly VECOSIM="$1"
readonly IMAGE_CHECK="$2"
readonly TRACE="$3"
readonly OUTPUT_DIR="${4:-$(mktemp -d)}"

mkdir -p "${OUTPUT_DIR}"
# Only relevant for sanitizer builds: ignore leaks inside third-party desktop libraries.
# use_tls=0: the leak checker of GCC 11's sanitizers crashes from time to time ("Tracer caught signal 11") while it
# scans the thread-local storage of the main thread, which holds entries of the dynamically loaded OpenGL driver (Mesa,
# glibc 2.39). Whether it crashes depends on the binary's layout, not on a leak; without the TLS scan it is stable and
# still reports leaks.
export LSAN_OPTIONS="${LSAN_OPTIONS:-suppressions=$(dirname "$0")/lsan_suppressions.txt:use_tls=0}"
readonly SCREENSHOT="${OUTPUT_DIR}/render_smoke_test.png"
rm -f "${SCREENSHOT}"

LIBGL_ALWAYS_SOFTWARE=1 xvfb-run -a -s "-screen 0 1280x1024x24" \
    "${VECOSIM}" --screenshot "${SCREENSHOT}" --log-file "${OUTPUT_DIR}/render_smoke_test.log" "${TRACE}"

"${IMAGE_CHECK}" "${SCREENSHOT}"
