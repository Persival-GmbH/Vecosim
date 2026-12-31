#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0
#
# Packaging test: installs the Debian package into a clean Ubuntu system and runs a smoke test: the version,
# the installed files (the bundled FMUs with the lidar's license, and the example systems), the desktop integration
# (.osi and .ssd files are offered to Vecosim), vecosim-cli
# on the PATH without a display, a headless run of a copy of the example system two_vehicles, and the example trace rendered off-screen under Xvfb with Mesa llvmpipe. The screenshot must not be blank,
# with the same criterion as the render smoke test (tests/smoke/image_check.cpp).
#
# Runs as root inside a throwaway container, e.g.:
#   docker run --rm -v "$PWD:/work" ubuntu:24.04 /work/tools/test_deb_package.sh /work/build-package/vecosim_1.0.0_amd64.deb

set -euo pipefail

readonly DEB="$1"
readonly EXPECTED_VERSION="${2:-}"
readonly TRACE=/usr/share/vecosim/examples/trace_files/20250501T084511Z_sd_370_2112_84_example.osi
readonly DATA=/usr/share/vecosim
readonly EXAMPLE="${DATA}/examples/systems/two_vehicles/two_vehicles.ssd"
readonly OUTPUT_DIR="$(mktemp -d)"

export DEBIAN_FRONTEND=noninteractive
export LANG=C.UTF-8
# Minimized container images skip /usr/share/doc on installation; desktop systems keep it, so test with it.
rm -f /etc/dpkg/dpkg.cfg.d/excludes
apt-get update -qq
apt-get install -y -qq --no-install-recommends "${DEB}" >/dev/null
# Test tools only: a virtual X server, Mesa's software OpenGL and an image library for the check; the MIME and
# desktop databases (recommended by the package, as on desktop systems, where they are always present) and GIO's
# command line tool for the desktop integration.
apt-get install -y -qq --no-install-recommends xvfb xauth libgl1-mesa-dri python3-pil \
    shared-mime-info desktop-file-utils libglib2.0-bin >/dev/null

echo "Installed files:"
test -x /usr/bin/vecosim
test -x /usr/bin/vecosim-cli
test -f "${TRACE}"
test -d /usr/share/vecosim/assets/sky
test -f /usr/share/doc/vecosim/THIRD-PARTY-NOTICES.txt
test -f /usr/share/doc/vecosim/QT-THIRD-PARTY-NOTICES.txt
test -f /usr/share/doc/vecosim/licenses/qt-LGPL-3.0-only.txt
test -f /usr/share/applications/de.persival.Vecosim.desktop
test -f /usr/share/mime/packages/de.persival.Vecosim.xml
# The bundled FMUs and the lidar's license next to it and among the license texts.
test -f "${DATA}/fmus/esmini.fmu"
test -f "${DATA}/fmus/lidar_32layer.fmu"
test -f "${DATA}/fmus/lidar_32layer_LICENSE.md"
test -f /usr/share/doc/vecosim/licenses/lidar_32layer_LICENSE.md
grep -q "licenses/lidar_32layer_LICENSE.md" /usr/share/doc/vecosim/THIRD-PARTY-NOTICES.txt
# The example systems with their scenario; never the test systems.
test -f "${EXAMPLE}"
test -f "${DATA}/examples/systems/two_vehicles_with_lidar/two_vehicles_with_lidar.ssd"
test -f "${DATA}/examples/xosc/two_vehicles.xosc"
test -f "${DATA}/examples/xosc/Catalogs/Vehicles/VehicleCatalog.xosc"
test -f "${DATA}/examples/xodr/environment_example.xodr"
test ! -e "${DATA}/examples/systems/dummy_sensor"
echo "  ok"

# Desktop integration: file managers recognize OSI traces and SSD systems by their extension and offer Vecosim under
# "Open with" (the desktop and MIME databases are updated by the triggers of their packages).
echo "Desktop integration:"
expect_content_type() {
    local file="$1" expected="$2" actual
    actual="$(gio info -a standard::content-type "${file}" | sed -n 's/^ *standard::content-type: //p')"
    if [[ "${actual}" != "${expected}" ]]; then
        echo "${file} has the content type ${actual}, expected ${expected}" >&2
        exit 1
    fi
    # Captured first: grep -q stops reading at the first match, and gio would fail with SIGPIPE under pipefail.
    local handlers
    handlers="$(gio mime "${expected}")"
    if ! grep -qF "de.persival.Vecosim.desktop" <<<"${handlers}"; then
        echo "Vecosim is not offered for ${expected}:" >&2
        echo "${handlers}" >&2
        exit 1
    fi
}
expect_content_type "${TRACE}" application/x-osi-trace
expect_content_type "${EXAMPLE}" application/x-ssp-ssd
echo "  ok"

# Only LGPL Qt modules may be shipped; nothing but Qt and ICU is bundled.
if find /usr/lib/vecosim -name "*.so*" | grep -E "Quick|Qml|Charts|DataVisualization|WaylandCompositor"; then
    echo "Unexpected Qt modules in the package" >&2
    exit 1
fi
if find /usr/lib/vecosim/lib -name "*.so*" | grep -v -E "/lib(Qt6[A-Za-z]+|icu(data|i18n|uc))\.so"; then
    echo "Unexpected bundled libraries" >&2
    exit 1
fi

# No library may come from outside the system or Vecosim's private folder.
if ldd /usr/bin/vecosim | grep -E "not found|/usr/local/|/opt/"; then
    echo "Unresolved or unexpected shared libraries" >&2
    exit 1
fi

# vecosim-cli: on the PATH, without a display, with protobuf linked in statically (a shared libprotobuf
# could take the place of the copies inside OSMP FMUs) and no Qt.
if ldd /usr/bin/vecosim-cli | grep -E "not found|/usr/local/|/opt/|libprotobuf|libQt"; then
    echo "vecosim-cli links unexpected shared libraries" >&2
    exit 1
fi
cli_version="$(env -u DISPLAY -u WAYLAND_DISPLAY vecosim-cli --version)"
echo "${cli_version}"
if [[ -n "${EXPECTED_VERSION}" && "${cli_version}" != *"${EXPECTED_VERSION}"* ]]; then
    echo "Expected vecosim-cli version ${EXPECTED_VERSION}" >&2
    exit 1
fi
# A run of a missing system is a configuration error (exit code 2), reported with a hint on stderr.
cli_status=0
cli_errors="$(env -u DISPLAY vecosim-cli run /nonexistent.ssd --log-file "${OUTPUT_DIR}/cli.log" 2>&1 >/dev/null)" || cli_status=$?
if [[ "${cli_status}" -ne 2 || "${cli_errors}" != *"Hint:"* ]]; then
    echo "vecosim-cli run of a missing system: exit code ${cli_status}, stderr: ${cli_errors}" >&2
    exit 1
fi
# The example system two_vehicles, headless: the installed folder is read-only for users, so it runs as a copy in
# a temporary folder, with its relative paths pointing at the installed FMUs and scenario as Help > Open Example System
# writes them. It ends with the scenario's StopTrigger and writes its SensorView trace next to the copy.
readonly EXAMPLE_COPY="${OUTPUT_DIR}/two_vehicles"
mkdir -p "${EXAMPLE_COPY}"
sed -e "s|source=\"../../../fmus/|source=\"${DATA}/fmus/|" -e "s|value=\"../../xosc/|value=\"${DATA}/examples/xosc/|" "${EXAMPLE}" >"${EXAMPLE_COPY}/two_vehicles.ssd"
example_output="$(env -u DISPLAY -u WAYLAND_DISPLAY vecosim-cli run "${EXAMPLE_COPY}/two_vehicles.ssd" --log-file "${OUTPUT_DIR}/example.log")" || {
    echo "${example_output}" >&2
    cat "${OUTPUT_DIR}/example.log" >&2
    exit 1
}
if [[ "${example_output}" != *"esmini has finished at t = "* ]]; then
    echo "The example did not end with its StopTrigger: ${example_output}" >&2
    exit 1
fi
if ! compgen -G "${EXAMPLE_COPY}/output/*_sv_*.osi" >/dev/null; then
    echo "The example wrote no SensorView trace" >&2
    exit 1
fi
echo "  example system two_vehicles ok"
echo "  vecosim-cli ok"

# QApplication needs a display even for --version.
version="$(xvfb-run -a vecosim --version)"
echo "${version}"
if [[ -n "${EXPECTED_VERSION}" && "${version}" != *"${EXPECTED_VERSION}"* ]]; then
    echo "Expected version ${EXPECTED_VERSION}" >&2
    exit 1
fi

LIBGL_ALWAYS_SOFTWARE=1 xvfb-run -a -s "-screen 0 1280x1024x24" \
    vecosim --screenshot "${OUTPUT_DIR}/screenshot.png" --screenshot-timeout 300 --log-file "${OUTPUT_DIR}/vecosim.log" "${TRACE}" || {
    cat "${OUTPUT_DIR}/vecosim.log" >&2
    exit 1
}
grep -E "Warning|Error" "${OUTPUT_DIR}/vecosim.log" || true

python3 - "${OUTPUT_DIR}/screenshot.png" <<'EOF'
import sys
from PIL import Image

TOLERANCE = 16
MINIMUM_CONTENT_SHARE = 0.001
image = Image.open(sys.argv[1]).convert("RGB")
background = image.getpixel((0, 0))
pixels = list(image.getdata())
content = sum(1 for pixel in pixels if any(abs(a - b) > TOLERANCE for a, b in zip(pixel, background)))
share = content / len(pixels)
print(f"Content pixels: {content} ({share * 100:.2f} %)")
sys.exit(0 if share >= MINIMUM_CONTENT_SHARE else "The rendered image is blank.")
EOF
echo "Package test passed."
