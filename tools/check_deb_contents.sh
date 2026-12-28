#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0
#
# Contents check of the Debian package, right after cpack and without installing it: the
# executables, the bundled FMUs with the lidar's license next to it and among the license texts, the third-party
# notices, the example systems with their scenario, road network and vehicle catalog, and the desktop integration
# (the desktop file offers Vecosim for the MIME types that the MIME package defines). The installed package is tested
# in a clean container by tools/test_deb_package.sh.
#
# Usage: tools/check_deb_contents.sh build-package/vecosim_<version>_amd64.deb

set -euo pipefail

readonly DEB="$1"
readonly REQUIRED=(
    ./usr/bin/vecosim
    ./usr/bin/vecosim-cli
    ./usr/share/vecosim/fmus/esmini.fmu
    ./usr/share/vecosim/fmus/lidar_32layer.fmu
    ./usr/share/vecosim/fmus/lidar_32layer_LICENSE.md
    ./usr/share/doc/vecosim/licenses/lidar_32layer_LICENSE.md
    ./usr/share/doc/vecosim/THIRD-PARTY-NOTICES.txt
    ./usr/share/vecosim/examples/systems/two_vehicles/two_vehicles.ssd
    ./usr/share/vecosim/examples/systems/two_vehicles_with_lidar/two_vehicles_with_lidar.ssd
    ./usr/share/vecosim/examples/xosc/two_vehicles.xosc
    ./usr/share/vecosim/examples/xosc/Catalogs/Vehicles/VehicleCatalog.xosc
    ./usr/share/vecosim/examples/xodr/environment_example.xodr
    ./usr/share/vecosim/examples/models/vehicles/vehicle_example/vehicle_example.xoma
    ./usr/share/vecosim/examples/models/vehicles/truck_example/truck_example.xoma
    ./usr/share/vecosim/examples/models/environments/environment_example/environment_example.xoma
    ./usr/share/applications/de.persival.Vecosim.desktop
    ./usr/share/mime/packages/de.persival.Vecosim.xml
)
# MIME types that the desktop file offers Vecosim for and that the MIME package defines.
readonly MIME_TYPES=(
    application/x-osi-trace
    application/x-mcap
    application/x-ssp-ssd
)
# Test fixtures that must never be shipped.
readonly FORBIDDEN='dummy_sensor|OSMPDummy|TestSensor|TestSource'

contents="$(dpkg-deb --contents "${DEB}" | awk '{print $NF}')"
missing=0
for path in "${REQUIRED[@]}"; do
    if ! grep -qxF "${path}" <<<"${contents}"; then
        echo "Missing in the package: ${path}" >&2
        missing=1
    fi
done
desktop_file="$(dpkg-deb --fsys-tarfile "${DEB}" | tar -xO ./usr/share/applications/de.persival.Vecosim.desktop 2>/dev/null || true)"
mime_package="$(dpkg-deb --fsys-tarfile "${DEB}" | tar -xO ./usr/share/mime/packages/de.persival.Vecosim.xml 2>/dev/null || true)"
for mime_type in "${MIME_TYPES[@]}"; do
    if ! grep -qE "^MimeType=(.*;)?${mime_type};" <<<"${desktop_file}"; then
        echo "The desktop file does not offer Vecosim for ${mime_type}" >&2
        missing=1
    fi
    if ! grep -qF "<mime-type type=\"${mime_type}\">" <<<"${mime_package}"; then
        echo "The MIME package does not define ${mime_type}" >&2
        missing=1
    fi
done
if grep -E "${FORBIDDEN}" <<<"${contents}"; then
    echo "Test fixtures in the package" >&2
    missing=1
fi
if [[ "${missing}" -ne 0 ]]; then
    exit 1
fi
echo "Package contents ok: $(wc -l <<<"${contents}") entries."
