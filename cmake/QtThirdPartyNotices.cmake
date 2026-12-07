# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0

# Writes the notices of the third-party code compiled into the shipped Qt libraries and plugins: name,
# version, license and copyright of every component Qt's SBOM files attribute, followed by the texts of the licenses
# Qt's SBOM defines itself. The standard license texts are in licenses/spdx; the script fails if one is missing.
#
# Usage: cmake -DSBOM_FILES=<a.spdx.json;b.spdx.json> -DLICENSE_DIR=<source>/licenses -DOUTPUT=<file> -P QtThirdPartyNotices.cmake

cmake_minimum_required(VERSION 3.22)

# Components of Qt that the packages do not ship: build tools, test support, networking and SQL.
set(not_shipped_regex "^(Bootstrap|Test|TestInternalsPrivate|Network|QSQLiteDriverPlugin)_")

set(notices "Third-party code in the Qt libraries shipped with Vecosim\n\n")
string(APPEND notices "Taken from Qt's SBOM files (licenses/qt-sbom). The license texts are in licenses/spdx/<license>.txt;\n")
string(APPEND notices "licenses that Qt defines itself (LicenseRef-...) follow at the end. Where a component offers a choice of\n")
string(APPEND notices "licenses (OR), Vecosim uses it under the first license that is not a GPL.\n")
set(license_ids "")
set(extracted_texts "")

foreach(sbom_file IN LISTS SBOM_FILES)
    file(READ "${sbom_file}" sbom)
    string(JSON packages GET "${sbom}" packages)
    string(JSON package_count LENGTH "${packages}")
    math(EXPR last_package "${package_count} - 1")
    foreach(index RANGE ${last_package})
        string(JSON package GET "${packages}" ${index})
        string(JSON id GET "${package}" SPDXID)
        string(JSON name GET "${package}" name)
        # Attributions and bundled libraries only; the other third-party entries are system libraries Qt links to.
        if(NOT (name MATCHES "_Attribution_" OR id MATCHES "bundled-3rdparty") OR name MATCHES "${not_shipped_regex}")
            continue()
        endif()
        string(JSON version ERROR_VARIABLE no_version GET "${package}" versionInfo)
        string(JSON license ERROR_VARIABLE no_license GET "${package}" licenseConcluded)
        string(JSON copyright ERROR_VARIABLE no_copyright GET "${package}" copyrightText)
        string(REPLACE "\n" "\n    " copyright "${copyright}")
        string(APPEND notices "\n${name} ${version}\n  License: ${license}\n  Copyright:\n    ${copyright}\n")

        # License ids of the expression, without operators and exceptions; the GPL alternatives are not used.
        string(REGEX REPLACE "[()]" " " tokens "${license}")
        string(REGEX REPLACE " WITH [^ ]+" "" tokens "${tokens}")
        separate_arguments(tokens UNIX_COMMAND "${tokens}")
        foreach(token IN LISTS tokens)
            if(NOT token MATCHES "^(AND|OR|NOASSERTION|NONE|GPL-.*|LGPL-.*)$")
                list(APPEND license_ids "${token}")
            endif()
        endforeach()
    endforeach()

    string(JSON extracted ERROR_VARIABLE no_extracted GET "${sbom}" hasExtractedLicensingInfos)
    if(NOT no_extracted)
        string(JSON extracted_count LENGTH "${extracted}")
        math(EXPR last_extracted "${extracted_count} - 1")
        foreach(index RANGE ${last_extracted})
            string(JSON license_id GET "${extracted}" ${index} licenseId)
            string(JSON license_text GET "${extracted}" ${index} extractedText)
            set("extracted_${license_id}" "${license_text}")
        endforeach()
    endif()
endforeach()

list(REMOVE_DUPLICATES license_ids)
list(SORT license_ids)
set(missing "")
foreach(license_id IN LISTS license_ids)
    if(license_id MATCHES "^LicenseRef-")
        if(DEFINED "extracted_${license_id}")
            string(APPEND extracted_texts "\n========================================================================\n${license_id}\n\n${extracted_${license_id}}\n")
        else()
            list(APPEND missing "${license_id}")
        endif()
    elseif(NOT EXISTS "${LICENSE_DIR}/spdx/${license_id}.txt")
        list(APPEND missing "${license_id}")
    endif()
endforeach()
if(missing)
    message(FATAL_ERROR "No license text for ${missing} of the third-party code in Qt: add licenses/spdx/<license>.txt "
                        "from https://github.com/spdx/license-list-data/tree/main/text")
endif()

string(REPLACE ";" ", " license_list "${license_ids}")
string(APPEND notices "\nLicenses used: ${license_list}\n${extracted_texts}")
file(WRITE "${OUTPUT}" "${notices}")
