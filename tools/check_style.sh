#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0
#
# Checks formatting (clang-format) and static analysis (clang-tidy) of Vecosim's own C++ sources in src/ and tests/;
# third-party code is neither formatted nor reported.
#
# Usage: tools/check_style.sh [--format-only | --tidy-only] [--base <git revision>] [build_dir]
#   build_dir   CMake build folder with compile_commands.json (default: build). It needs no full build: generated
#               headers and Qt's moc files are created here first. Configure with -DCMAKE_AUTOGEN_ORIGIN_DEPENDS=OFF
#               to generate them without compiling any libraries.
#   --base      Run clang-tidy only on the translation units affected by changes since this revision (see
#               tools/affected_sources.py), e.g. the target branch of a pull request.

set -euo pipefail

run_format=true
run_tidy=true
base=""
while [[ $# -gt 0 ]]; do
    case "$1" in
        --format-only) run_tidy=false ;;
        --tidy-only) run_format=false ;;
        --base) base="$2"; shift ;;
        *) break ;;
    esac
    shift
done

readonly BUILD_DIR="${1:-build}"
readonly JOBS="${JOBS:-$(nproc)}"
# Translation units that only compile third-party code; analyzing them takes long and finds nothing of ours.
readonly TIDY_EXCLUDE='src/assets/tiny_gltf_implementation\.cpp$'
cd "$(dirname "$0")/.."
ROOT="$(pwd)"
readonly ROOT

if "${run_format}"; then
    mapfile -t files < <(git ls-files --cached --others --exclude-standard 'src/*.cpp' 'src/*.h' 'tests/*.cpp' 'tests/*.h')
    echo "clang-format: checking ${#files[@]} files"
    clang-format --dry-run --Werror "${files[@]}"
fi

if "${run_tidy}"; then
    if [[ -n "${base}" ]]; then
        # Assigned first, so a failure (e.g. an unknown base revision) stops the check instead of selecting nothing.
        affected="$(tools/affected_sources.py "${base}")"
        mapfile -t sources < <(printf '%s\n' "${affected}" | grep -Ev "${TIDY_EXCLUDE}" | grep -v '^$' || true)
    else
        mapfile -t sources < <(git ls-files --cached --others --exclude-standard 'src/*.cpp' 'tests/*.cpp' | grep -Ev "${TIDY_EXCLUDE}")
    fi

    # Sources that this build does not compile have no compile command, e.g. the tests of the bundled lidar without
    # its Git LFS file or of the OSMP example FMUs without a static protobuf; clang-tidy would guess their flags and
    # report the build's missing definitions as errors. They are checked wherever the build compiles them.
    declare -A compiled=()
    while IFS= read -r path; do
        compiled["${path}"]=1
    done < <(python3 - "${BUILD_DIR}/compile_commands.json" "${ROOT}" << 'EOF'
import json, os, sys
with open(sys.argv[1], encoding="utf-8") as database:
    for entry in json.load(database):
        print(os.path.relpath(os.path.normpath(os.path.join(entry["directory"], entry["file"])), sys.argv[2]))
EOF
    )
    checked=()
    for source in "${sources[@]}"; do
        if [[ -n "${compiled[${source}]:-}" ]]; then
            checked+=("${source}")
        else
            echo "clang-tidy: skipping ${source}, which this build does not compile"
        fi
    done
    sources=("${checked[@]}")

    if [[ ${#sources[@]} -eq 0 ]]; then
        echo "clang-tidy: no affected files"
    else
        # Generated headers (protobuf, embedded shaders and schemas) and Qt's moc files, without the rest of the build.
        mapfile -t generated < <(ninja -C "${BUILD_DIR}" -t targets all | grep -Ev '^/' |
            grep -E '^[^ ]+\.h: CUSTOM_COMMAND|^(src|tests)/([^ ]*/)?[A-Za-z0-9_]+_autogen: phony' | cut -d: -f1)
        ninja -C "${BUILD_DIR}" "${generated[@]}" > /dev/null

        # Report only our own headers, not those of Qt or the libraries in lib/; the path is escaped for the regex.
        header_filter="^$(printf '%s' "${ROOT}" | sed 's/[][\.*^$+?(){}|]/\\&/g')/(src|tests)/"
        echo "clang-tidy: checking ${#sources[@]} files with ${JOBS} jobs"
        printf '%s\0' "${sources[@]}" | xargs -0 -n 1 -P "${JOBS}" clang-tidy -p "${BUILD_DIR}" --quiet --warnings-as-errors='*' --header-filter="${header_filter}"
    fi
fi

echo "Style check passed"
