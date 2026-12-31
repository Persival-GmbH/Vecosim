# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# Installer packages with CPack: `cpack -G DEB` on Linux, `cpack -G NSIS` on Windows, from a
# build configured with VECOSIM_PACKAGE (presets package and windows-package). The installed files are defined in
# cmake/VecosimInstall.cmake.

# Values are written to the CPack configuration unchanged, so the NSIS commands below need no extra escaping.
set(CPACK_VERBATIM_VARIABLES ON)
set(CPACK_PACKAGE_NAME vecosim)
set(CPACK_PACKAGE_VENDOR "Persival GmbH")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Co-simulation and visualization of OSI sensor models")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://www.persival.de")
set(CPACK_PACKAGE_CONTACT "Persival GmbH <info@persival.de>")
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_RESOURCE_FILE_LICENSE ${PROJECT_SOURCE_DIR}/LICENSE)
set(CPACK_STRIP_FILES ON)
# Independent of the umask of the build machine.
set(CPACK_INSTALL_DEFAULT_DIRECTORY_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
set(CPACK_PACKAGE_CHECKSUM SHA256)
set(CPACK_PACKAGE_DIRECTORY ${PROJECT_BINARY_DIR})
# The package format of each platform, so that a plain `cpack` in the build folder creates it too; CMake's default
# would be archives (STGZ, TGZ, TZ on Linux).
# One package with everything, without a component selection: the installer would otherwise show an empty components
# page for the install components that third-party subprojects declare (KTX-Software, osi-cpp), although none of their
# files are installed.
set(CPACK_MONOLITHIC_INSTALL ON)
if(WIN32)
    set(CPACK_GENERATOR NSIS)
else()
    set(CPACK_GENERATOR DEB)
endif()

# Debian package for Ubuntu. Its dependencies are the system libraries the executable and the bundled Qt
# libraries and plugins link to (OpenGL, X11/xcb, Wayland, fontconfig, ...), found by dpkg-shlibdeps; the Qt and ICU
# libraries in Vecosim's private folder are not dependencies.
set(CPACK_DEBIAN_PACKAGE_SECTION science)
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS_PRIVATE_DIRS usr/lib/vecosim/lib)
# The desktop, MIME and icon caches are updated by the triggers of their packages.
set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "shared-mime-info, desktop-file-utils, hicolor-icon-theme")
set(CPACK_DEBIAN_PACKAGE_DESCRIPTION "Vecosim plays back ASAM OSI traces (GroundTruth, SensorView and SensorData)
and shows the scene with the sensor data of perception sensor models in 3D.
It can also receive OSI messages over TCP. It ships its own Qt libraries.
The command-line tool vecosim-cli runs co-simulation systems (SSP .ssd files
with OSMP sensor model FMUs) without a GUI, e.g. in CI pipelines.")

# Windows installer: unsigned, into Program Files\Vecosim, with Start menu entry, optional desktop
# shortcut and uninstaller. The registry keys differ from those of other Persival applications, so they can be
# installed side by side.
set(CPACK_PACKAGE_INSTALL_DIRECTORY Vecosim)
set(CPACK_PACKAGE_INSTALL_REGISTRY_KEY Vecosim)
set(CPACK_PACKAGE_EXECUTABLES vecosim Vecosim)
# The executable is in the installation folder itself, not in bin.
set(CPACK_NSIS_EXECUTABLES_DIRECTORY .)
set(CPACK_NSIS_PACKAGE_NAME Vecosim)
set(CPACK_NSIS_DISPLAY_NAME "Vecosim ${PROJECT_VERSION}")
set(CPACK_NSIS_INSTALL_ROOT "$PROGRAMFILES64")
set(CPACK_NSIS_INSTALLED_ICON_NAME vecosim.exe)
# Installer and uninstaller show the application icon (packaging/windows/app.ico).
set(CPACK_NSIS_MUI_ICON ${PROJECT_SOURCE_DIR}/packaging/windows/app.ico)
set(CPACK_NSIS_MUI_UNIICON ${PROJECT_SOURCE_DIR}/packaging/windows/app.ico)
set(CPACK_NSIS_URL_INFO_ABOUT ${CPACK_PACKAGE_HOMEPAGE_URL})
set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
set(CPACK_NSIS_MANIFEST_DPI_AWARE ON)
# The installer offers to put vecosim-cli on the PATH, for the current user by default (also in silent
# installs). CPack's NSIS template adds $INSTDIR\bin, the folder of vecosim-cli.exe, and removes it again on
# uninstallation. The options page comes from packaging/windows/NSIS.InstallOptions.ini.in, which CPack finds before its
# own through CMAKE_MODULE_PATH; it differs from CPack's in the default choice and has no desktop icon checkbox (the
# desktop shortcut is asked for below).
set(CPACK_NSIS_MODIFY_PATH ON)
list(PREPEND CMAKE_MODULE_PATH ${PROJECT_SOURCE_DIR}/packaging/windows)
# The template reads the process's PATH (system and user PATH together) into an NSIS string first. In the standard NSIS
# build, strings hold at most 1024 characters, and with a longer PATH, which is common, the installer only warns "PATH
# too long installer unable to modify PATH!" and leaves the PATH alone. So the installer is built with NSIS's "large
# strings" build (NSIS_MAX_STRLEN 8192, nsis-<version>-strlen_8192.zip, unpacked over the NSIS installation).
if(WIN32 AND VECOSIM_PACKAGE)
    # The PATH first, then the default installation; searched again on every configure run (NO_CACHE), and handed to
    # CPack, which would otherwise take the NSIS registered in the registry.
    set(vecosim_program_files_x86 "ProgramFiles(x86)")
    find_program(vecosim_makensis makensis PATHS "$ENV{${vecosim_program_files_x86}}/NSIS" "$ENV{ProgramFiles}/NSIS" NO_CACHE)
    if(vecosim_makensis)
        execute_process(COMMAND ${vecosim_makensis} /HDRINFO OUTPUT_VARIABLE vecosim_nsis_info ERROR_QUIET)
        string(REGEX MATCH "NSIS_MAX_STRLEN=([0-9]+)" vecosim_nsis_strlen "${vecosim_nsis_info}")
        if(NOT CMAKE_MATCH_1 OR CMAKE_MATCH_1 LESS 8192)
            message(FATAL_ERROR "${vecosim_makensis} is a standard NSIS build (NSIS_MAX_STRLEN ${CMAKE_MATCH_1}): its installer cannot "
                "add vecosim-cli to a PATH of more than 1024 characters. Unpack NSIS's large strings build over it "
                "(nsis-<version>-strlen_8192.zip from https://sourceforge.net/projects/nsis/files/NSIS%203/, see README.md).")
        endif()
        # The uninstaller's DeleteRegKey /ifempty keeps keys with values of other applications only from NSIS 3.06 on;
        # older versions check for subkeys only and would delete another application's .osi or .ssd default.
        execute_process(COMMAND ${vecosim_makensis} /VERSION OUTPUT_VARIABLE vecosim_nsis_version ERROR_QUIET)
        string(REGEX MATCH "[0-9]+\\.[0-9]+" vecosim_nsis_version "${vecosim_nsis_version}")
        if(NOT vecosim_nsis_version OR vecosim_nsis_version VERSION_LESS 3.06)
            message(FATAL_ERROR "${vecosim_makensis} is NSIS ${vecosim_nsis_version}; the installer needs NSIS 3.06 or later (see README.md).")
        endif()
        set(CPACK_NSIS_EXECUTABLE ${vecosim_makensis})
    else()
        message(WARNING "makensis was not found; cpack needs NSIS with its large strings build (see README.md).")
    endif()
endif()
# .osi and .ssd files: Vecosim is registered under "Open with" (OpenWithProgids and the application's
# SupportedTypes), but the default application of these extensions, if one is set, stays untouched. The uninstaller
# removes an extension's keys only if nothing else is left in them (/ifempty: no subkeys and no values), so the entries
# of other applications stay. Silent installs (/S) create no desktop shortcut. The keys are written to the 64-bit
# registry view, which Explorer reads. Escaping: CMake turns \\ into \ and \" into ", NSIS reads $\" as a quote.
set(vecosim_progid "Persival.Vecosim.osi")
set(vecosim_ssd_progid "Persival.Vecosim.ssd")
set(vecosim_classes "Software\\Classes")
set(vecosim_open_command "$\\\"$INSTDIR\\vecosim.exe$\\\" $\\\"%1$\\\"")
set(CPACK_NSIS_EXTRA_INSTALL_COMMANDS "
  SetRegView 64
  WriteRegStr SHCTX \"${vecosim_classes}\\${vecosim_progid}\" \"\" \"OSI trace\"
  WriteRegStr SHCTX \"${vecosim_classes}\\${vecosim_progid}\\DefaultIcon\" \"\" \"$INSTDIR\\vecosim.exe,0\"
  WriteRegStr SHCTX \"${vecosim_classes}\\${vecosim_progid}\\shell\\open\\command\" \"\" \"${vecosim_open_command}\"
  WriteRegStr SHCTX \"${vecosim_classes}\\.osi\\OpenWithProgids\" \"${vecosim_progid}\" \"\"
  WriteRegStr SHCTX \"${vecosim_classes}\\${vecosim_ssd_progid}\" \"\" \"SSP system structure description\"
  WriteRegStr SHCTX \"${vecosim_classes}\\${vecosim_ssd_progid}\\DefaultIcon\" \"\" \"$INSTDIR\\vecosim.exe,0\"
  WriteRegStr SHCTX \"${vecosim_classes}\\${vecosim_ssd_progid}\\shell\\open\\command\" \"\" \"${vecosim_open_command}\"
  WriteRegStr SHCTX \"${vecosim_classes}\\.ssd\\OpenWithProgids\" \"${vecosim_ssd_progid}\" \"\"
  WriteRegStr SHCTX \"${vecosim_classes}\\Applications\\vecosim.exe\" \"FriendlyAppName\" \"Vecosim\"
  WriteRegStr SHCTX \"${vecosim_classes}\\Applications\\vecosim.exe\\SupportedTypes\" \".osi\" \"\"
  WriteRegStr SHCTX \"${vecosim_classes}\\Applications\\vecosim.exe\\SupportedTypes\" \".ssd\" \"\"
  WriteRegStr SHCTX \"${vecosim_classes}\\Applications\\vecosim.exe\\shell\\open\\command\" \"\" \"${vecosim_open_command}\"
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
  MessageBox MB_YESNO|MB_ICONQUESTION \"Create a desktop shortcut for Vecosim?\" /SD IDNO IDNO vecosim_no_desktop_shortcut
    CreateShortCut \"$DESKTOP\\Vecosim.lnk\" \"$INSTDIR\\vecosim.exe\"
  vecosim_no_desktop_shortcut:
")
set(CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS "
  SetRegView 64
  Delete \"$DESKTOP\\Vecosim.lnk\"
  DeleteRegValue SHCTX \"${vecosim_classes}\\.osi\\OpenWithProgids\" \"${vecosim_progid}\"
  DeleteRegKey SHCTX \"${vecosim_classes}\\${vecosim_progid}\"
  DeleteRegValue SHCTX \"${vecosim_classes}\\.ssd\\OpenWithProgids\" \"${vecosim_ssd_progid}\"
  DeleteRegKey SHCTX \"${vecosim_classes}\\${vecosim_ssd_progid}\"
  DeleteRegKey /ifempty SHCTX \"${vecosim_classes}\\.osi\\OpenWithProgids\"
  DeleteRegKey /ifempty SHCTX \"${vecosim_classes}\\.osi\"
  DeleteRegKey /ifempty SHCTX \"${vecosim_classes}\\.ssd\\OpenWithProgids\"
  DeleteRegKey /ifempty SHCTX \"${vecosim_classes}\\.ssd\"
  DeleteRegKey SHCTX \"${vecosim_classes}\\Applications\\vecosim.exe\"
  System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'
")

include(CPack)
