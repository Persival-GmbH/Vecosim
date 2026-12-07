// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// Build tool: writes the third-party notices installed with the packages, generated from the list of
// third-party components, so the About dialog and the packages share one list. Runs at build time only, so its
// errors go to the build log rather than through the application's Reporter. With
// --with-bundled-sensor-models, the notices also list the sensor models shipped as FMUs (packages that ship them).

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>

#include "about/bundled_sensor_models.h"
#include "about/third_party_components.h"
#include "about/third_party_notices.h"
#include "version.h"

int main(int argc, char* argv[]) {
    const bool with_sensor_models = argc == 3 && std::string(argv[2]) == "--with-bundled-sensor-models";
    if (argc != 2 && !with_sensor_models) {
        std::cerr << "Usage: vecosim_third_party_notices <output file> [--with-bundled-sensor-models]\n";
        return EXIT_FAILURE;
    }
    std::ofstream file(argv[1], std::ios::binary);
    file << vecosim::about::FormatThirdPartyNotices(vecosim::about::ThirdPartyComponents(), vecosim::kVersion, vecosim::kQtBuildVersion);
    if (with_sensor_models) {
        file << vecosim::about::FormatBundledSensorModelNotices(vecosim::about::BundledSensorModels());
    }
    file.close();
    if (!file) {
        std::cerr << "Cannot write " << argv[1] << '\n';
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
