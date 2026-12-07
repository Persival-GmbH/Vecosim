# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# SSD files without Qt: reading and writing the system structure with relative paths,
# and the conversion to the scheduler's system model. Uses pugixml (MIT, git submodule lib/pugixml), whose
# target is defined in src/fmi/CMakeLists.txt; no other third-party library.
add_library(vecosim_ssp STATIC
    model_directory.cpp
    ssd_document.cpp
    ssd_paths.cpp
    ssd_reader.cpp
    ssd_system.cpp
    ssd_validation.cpp
    ssd_writer.cpp
)
target_link_libraries(vecosim_ssp PUBLIC vecosim_core vecosim_cosim PRIVATE vecosim_pugixml)
