#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Persival GmbH
# SPDX-License-Identifier: MPL-2.0
#
# Installs the Qt version Vecosim is built with, using aqtinstall. No Qt account is needed: aqtinstall downloads the
# official open-source binaries from the public Qt mirrors. aqtinstall runs in its own virtual environment, so the
# system Python stays untouched (PEP 668).
#
# Usage: tools/install_qt.sh [output_dir]     (default output_dir: ~/Qt)
# CMake finds the result automatically in ~/Qt or /opt/Qt; for other locations set QT_DIR.

set -euo pipefail

readonly QT_VERSION="6.12.0"
readonly QT_ARCH="linux_gcc_64"
readonly OUTPUT_DIR="${1:-${HOME}/Qt}"
readonly VENV_DIR="${XDG_DATA_HOME:-${HOME}/.local/share}/vecosim/aqt-venv"

if [[ -d "${OUTPUT_DIR}/${QT_VERSION}/gcc_64" ]]; then
    echo "Qt ${QT_VERSION} is already installed in ${OUTPUT_DIR}/${QT_VERSION}/gcc_64"
    exit 0
fi

if [[ ! -x "${VENV_DIR}/bin/aqt" ]]; then
    echo "Creating virtual environment for aqtinstall in ${VENV_DIR}"
    python3 -m venv "${VENV_DIR}"
    "${VENV_DIR}/bin/pip" install --quiet "aqtinstall==3.*"
fi

"${VENV_DIR}/bin/aqt" install-qt linux desktop "${QT_VERSION}" "${QT_ARCH}" --outputdir "${OUTPUT_DIR}"

echo "Qt ${QT_VERSION} installed in ${OUTPUT_DIR}/${QT_VERSION}/gcc_64"
