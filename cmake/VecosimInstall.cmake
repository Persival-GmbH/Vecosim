# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# Install rules of the vecosim application with the Qt libraries, runtime assets, examples, license texts and desktop
# integration. The packages are built from these rules with CPack
# (cmake/VecosimPackaging.cmake).
#
# Layouts (the asset and example lookup in src/platform relies on them):
#
#   Linux (prefix /usr)                                Windows (prefix C:\Program Files\Vecosim)
#   bin/vecosim, bin/vecosim-cli                        vecosim.exe, Qt and C++ runtime DLLs
#                                                       bin\vecosim-cli.exe, C++ runtime DLLs (bin is put on PATH)
#   lib/vecosim/lib/      Qt and ICU libraries          platforms/, styles/, ... Qt plugins
#   lib/vecosim/plugins/  Qt plugins                    assets/, examples/, fmus/
#   share/vecosim/{assets,examples,fmus}                LICENSE, *THIRD-PARTY-NOTICES.txt, licenses/
#   share/doc/vecosim/    copyright, LICENSE, *THIRD-PARTY-NOTICES.txt, licenses/
#   share/applications, share/icons, share/mime: desktop entry, icon and the .osi, .mcap and .ssd MIME types
#
# On Linux, Qt lives in a private folder outside the linker's search path, so it never meets another Qt of the system;
# the executable finds it through its RUNPATH, Qt finds its plugins through the qt.conf embedded into the executable
# (packaging/linux/qt.conf, built in with VECOSIM_PACKAGE). Qt stays in separate, replaceable libraries.

include(GNUInstallDirs)
# Normalized install destinations (e.g. "." on Windows), the behavior of newer CMake versions.
if(POLICY CMP0177)
    cmake_policy(SET CMP0177 NEW)
endif()

if(WIN32)
    set(VECOSIM_INSTALL_BINDIR .)
    set(VECOSIM_INSTALL_DATADIR .)
    set(VECOSIM_INSTALL_DOCDIR .)
else()
    set(VECOSIM_INSTALL_BINDIR ${CMAKE_INSTALL_BINDIR})
    set(VECOSIM_INSTALL_DATADIR ${CMAKE_INSTALL_DATADIR}/vecosim)
    set(VECOSIM_INSTALL_DOCDIR ${CMAKE_INSTALL_DATADIR}/doc/vecosim)
    # Must match packaging/linux/qt.conf.
    set(VECOSIM_INSTALL_QT_LIBDIR lib/vecosim/lib)
    set(VECOSIM_INSTALL_QT_PLUGINSDIR lib/vecosim/plugins)
    set_target_properties(vecosim PROPERTIES INSTALL_RPATH "$ORIGIN/../${VECOSIM_INSTALL_QT_LIBDIR}")
endif()

install(TARGETS vecosim RUNTIME DESTINATION ${VECOSIM_INSTALL_BINDIR})
# vecosim-cli needs neither Qt nor the assets. On Linux it is in /usr/bin, on the PATH. On Windows it
# has a folder of its own, bin, which the installer adds to the PATH (cmake/VecosimPackaging.cmake): only the command-line
# tool is put on the PATH, not the Qt DLLs next to vecosim.exe.
if(WIN32)
    set(VECOSIM_INSTALL_CLI_BINDIR bin)
else()
    set(VECOSIM_INSTALL_CLI_BINDIR ${VECOSIM_INSTALL_BINDIR})
endif()
install(TARGETS vecosim-cli RUNTIME DESTINATION ${VECOSIM_INSTALL_CLI_BINDIR})
install(DIRECTORY ${PROJECT_SOURCE_DIR}/assets/ DESTINATION ${VECOSIM_INSTALL_DATADIR}/assets)
# The examples: the trace, the 3D models, the scenario with its road network and catalog, and the example
# systems, which reference the bundled FMUs as ../../../fmus: fmus and examples are siblings in every layout.
# The lidar example only where the lidar model is shipped (64-bit Linux and Windows).
if(VECOSIM_LIDAR_FMU)
    install(DIRECTORY ${PROJECT_SOURCE_DIR}/examples/ DESTINATION ${VECOSIM_INSTALL_DATADIR}/examples)
else()
    install(DIRECTORY ${PROJECT_SOURCE_DIR}/examples/ DESTINATION ${VECOSIM_INSTALL_DATADIR}/examples PATTERN two_vehicles_with_lidar EXCLUDE)
endif()
# The FMUs shipped with Vecosim, as staged in <build>/fmus: esmini, and on Linux and Windows the lidar model with its
# license next to it and among the other license texts.
set(VECOSIM_INSTALL_FMUDIR ${VECOSIM_INSTALL_DATADIR}/fmus)
if(VECOSIM_BUILD_ESMINI)
    install(FILES ${VECOSIM_ESMINI_FMU} DESTINATION ${VECOSIM_INSTALL_FMUDIR})
elseif(VECOSIM_PACKAGE)
    message(WARNING "VECOSIM_BUILD_ESMINI is OFF: the package ships no esmini FMU, and its example systems cannot run.")
endif()
if(VECOSIM_LIDAR_FMU)
    set(VECOSIM_LIDAR_LICENSE ${VECOSIM_BUNDLED_FMU_DIR}/lidar_32layer_LICENSE.md)
    install(FILES ${VECOSIM_LIDAR_FMU} ${VECOSIM_LIDAR_LICENSE} DESTINATION ${VECOSIM_INSTALL_FMUDIR})
    install(FILES ${VECOSIM_LIDAR_LICENSE} DESTINATION ${VECOSIM_INSTALL_DOCDIR}/licenses)
    set(vecosim_notices_options --with-bundled-sensor-models)
else()
    set(vecosim_notices_options "")
endif()

# License texts and the generated third-party notices.
add_executable(vecosim_third_party_notices ${PROJECT_SOURCE_DIR}/src/about/third_party_notices_main.cpp ${PROJECT_SOURCE_DIR}/src/about/third_party_notices.cpp
                                          ${PROJECT_SOURCE_DIR}/src/about/third_party_components.cpp ${PROJECT_SOURCE_DIR}/src/about/bundled_sensor_models.cpp)
set_target_properties(vecosim_third_party_notices PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
target_include_directories(vecosim_third_party_notices PRIVATE ${PROJECT_SOURCE_DIR}/src ${PROJECT_BINARY_DIR}/src/generated)
set(VECOSIM_THIRD_PARTY_NOTICES ${PROJECT_BINARY_DIR}/THIRD-PARTY-NOTICES.txt)
add_custom_command(OUTPUT ${VECOSIM_THIRD_PARTY_NOTICES}
    COMMAND vecosim_third_party_notices ${VECOSIM_THIRD_PARTY_NOTICES} ${vecosim_notices_options}
    DEPENDS vecosim_third_party_notices
    COMMENT "Writing the third-party notices"
    VERBATIM)
add_custom_target(vecosim_third_party_notices_file ALL DEPENDS ${VECOSIM_THIRD_PARTY_NOTICES})

install(FILES ${PROJECT_SOURCE_DIR}/LICENSE DESTINATION ${VECOSIM_INSTALL_DOCDIR})
install(FILES ${VECOSIM_THIRD_PARTY_NOTICES} DESTINATION ${VECOSIM_INSTALL_DOCDIR})
install(DIRECTORY ${PROJECT_SOURCE_DIR}/licenses/ DESTINATION ${VECOSIM_INSTALL_DOCDIR}/licenses FILES_MATCHING PATTERN "*.txt")
# Third-party code compiled into Qt: notices generated from Qt's SBOM files of the shipped modules, which are
# installed as well. Windows installs only qtbase (tools/install_qt.ps1).
set(qt_sbom_files "")
foreach(qt_module IN ITEMS qtbase qtsvg qtwayland)
    set(qt_sbom ${QT6_INSTALL_PREFIX}/sbom/${qt_module}-${Qt6_VERSION})
    if(EXISTS ${qt_sbom}.spdx.json)
        list(APPEND qt_sbom_files ${qt_sbom}.spdx.json)
        install(FILES ${qt_sbom}.spdx DESTINATION ${VECOSIM_INSTALL_DOCDIR}/licenses/qt-sbom OPTIONAL)
    endif()
endforeach()
if(qt_sbom_files)
    set(VECOSIM_QT_THIRD_PARTY_NOTICES ${PROJECT_BINARY_DIR}/QT-THIRD-PARTY-NOTICES.txt)
    add_custom_command(OUTPUT ${VECOSIM_QT_THIRD_PARTY_NOTICES}
        COMMAND ${CMAKE_COMMAND} "-DSBOM_FILES=${qt_sbom_files}" -DLICENSE_DIR=${PROJECT_SOURCE_DIR}/licenses -DOUTPUT=${VECOSIM_QT_THIRD_PARTY_NOTICES}
                -P ${PROJECT_SOURCE_DIR}/cmake/QtThirdPartyNotices.cmake
        DEPENDS ${qt_sbom_files} ${PROJECT_SOURCE_DIR}/cmake/QtThirdPartyNotices.cmake
        COMMENT "Writing the notices of the third-party code in Qt"
        VERBATIM)
    add_custom_target(vecosim_qt_third_party_notices_file ALL DEPENDS ${VECOSIM_QT_THIRD_PARTY_NOTICES})
    install(FILES ${VECOSIM_QT_THIRD_PARTY_NOTICES} DESTINATION ${VECOSIM_INSTALL_DOCDIR})
elseif(VECOSIM_PACKAGE)
    message(FATAL_ERROR "Qt's SBOM files were not found in ${QT6_INSTALL_PREFIX}/sbom; the packages need them for the notices of the third-party code inside Qt.")
endif()

if(NOT WIN32)
    # Debian's copyright file: Vecosim's license and where the notices of the bundled components are.
    file(READ ${PROJECT_SOURCE_DIR}/LICENSE vecosim_license_text)
    file(WRITE ${PROJECT_BINARY_DIR}/copyright "Vecosim\nCopyright 2026 Persival GmbH\nLicense: MPL-2.0 (below)\n\n"
        "The package includes third-party components, among them Qt and ICU in /usr/lib/vecosim. Their licenses and\n"
        "copyright notices are in THIRD-PARTY-NOTICES.txt, QT-THIRD-PARTY-NOTICES.txt and the folder licenses next to\n"
        "this file.\n\n${vecosim_license_text}")
    install(FILES ${PROJECT_BINARY_DIR}/copyright DESTINATION ${VECOSIM_INSTALL_DOCDIR})
    # Desktop integration: Vecosim is registered for .osi, .mcap and .ssd files; a default application the user has
    # chosen for them is kept. The triggers of the desktop, MIME and icon packages update their caches.
    install(FILES ${PROJECT_SOURCE_DIR}/packaging/linux/de.persival.Vecosim.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES ${PROJECT_SOURCE_DIR}/packaging/linux/de.persival.Vecosim.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
    install(FILES ${PROJECT_SOURCE_DIR}/packaging/linux/de.persival.Vecosim.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/mime/packages)
endif()

# Qt libraries and plugins: file(GET_RUNTIME_DEPENDENCIES) on Linux, windeployqt on Windows. Not deployed:
# translations (the UI is English); plugins Vecosim does not use (Qt Quick and SQL; embedded Linux without a window
# system; network status and TLS); and on Windows the software OpenGL (Mesa llvmpipe) and the Direct3D shader
# compilers: Vecosim needs an OpenGL 4.5 driver.
if(WIN32)
    set(vecosim_deploy_settings "set(QT_DEPLOY_BIN_DIR .)\nset(QT_DEPLOY_LIB_DIR .)\nset(QT_DEPLOY_PLUGINS_DIR .)\n")
    set(vecosim_deploy_executable "${VECOSIM_INSTALL_BINDIR}/$<TARGET_FILE_NAME:vecosim>")
    set(vecosim_deploy_options "NO_COMPILER_RUNTIME DEPLOY_TOOL_OPTIONS --no-opengl-sw --no-system-d3d-compiler --no-system-dxc-compiler")
else()
    set(vecosim_deploy_settings "set(QT_DEPLOY_LIB_DIR ${VECOSIM_INSTALL_QT_LIBDIR})\nset(QT_DEPLOY_PLUGINS_DIR ${VECOSIM_INSTALL_QT_PLUGINSDIR})\n")
    # The executable in the build tree: its RUNPATH still points to the Qt installation, so the Qt libraries resolve.
    set(vecosim_deploy_executable "$<TARGET_FILE:vecosim>")
    # Platform plugins for X11 (default) and Wayland; Wayland only with its client plugins (no compositor plugins).
    set(vecosim_deploy_options "INCLUDE_PLUGINS qwayland
    EXCLUDE_PLUGINS dmabuf-server drm-egl-server shm-emulation-server vulkan-server fullscreen-shell-v1 ivi-shell qt-shell wl-shell-plugin")
endif()
# Forward the deploy options unchanged (Qt policy QTP0008).
qt_policy(SET QTP0008 NEW)
qt_generate_deploy_script(
    TARGET vecosim
    OUTPUT_SCRIPT vecosim_deploy_script
    CONTENT "${vecosim_deploy_settings}
qt_deploy_runtime_dependencies(
    EXECUTABLE \"${vecosim_deploy_executable}\"
    BIN_DIR \"\${QT_DEPLOY_BIN_DIR}\"
    LIB_DIR \"\${QT_DEPLOY_LIB_DIR}\"
    PLUGINS_DIR \"\${QT_DEPLOY_PLUGINS_DIR}\"
    NO_TRANSLATIONS
    EXCLUDE_PLUGIN_TYPES qmltooling qmllint qmlls sqldrivers designer help egldeviceintegrations generic networkinformation tls
    ${vecosim_deploy_options}
)")
install(SCRIPT ${vecosim_deploy_script})

if(WIN32)
    # The C++ runtime next to the executable, so no Visual C++ Redistributable has to be installed.
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION ${VECOSIM_INSTALL_BINDIR})
    include(InstallRequiredSystemLibraries)
    # And next to vecosim-cli.exe, which finds DLLs only in its own folder and on the PATH.
    if(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS)
        install(PROGRAMS ${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS} DESTINATION ${VECOSIM_INSTALL_CLI_BINDIR})
    endif()
endif()
