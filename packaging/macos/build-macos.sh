#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
# SPDX-License-Identifier: GPL-2.0-or-later

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BUILD_DIR="${ROOT_DIR}/build"
INSTALL_DIR="${ROOT_DIR}/dist/install"
OUT_DIR="${ROOT_DIR}/dist/macos"
BREW_PREFIX="$(brew --prefix)"

OPENSSL_PREFIX="${BREW_PREFIX}/opt/openssl@4"
if [[ ! -d "${OPENSSL_PREFIX}" ]]; then
    OPENSSL_PREFIX="${BREW_PREFIX}/opt/openssl@3"
fi

export PKG_CONFIG_PATH="${BREW_PREFIX}/opt/openldap/lib/pkgconfig:${BREW_PREFIX}/opt/cyrus-sasl/lib/pkgconfig:${OPENSSL_PREFIX}/lib/pkgconfig:${BREW_PREFIX}/opt/jpeg-turbo/lib/pkgconfig:${PKG_CONFIG_PATH:-}"

cmake -S "${ROOT_DIR}" -B "${BUILD_DIR}" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="${INSTALL_DIR}" \
    -DCMAKE_FIND_FRAMEWORK=LAST \
    -DCMAKE_IGNORE_PREFIX_PATH="/Library/Frameworks/Mono.framework" \
    -DWITH_BUNDLED_LIBVNC=ON \
    -DWITH_QT6=ON \
    -DWITH_LTO=OFF \
    -DOPENSSL_ROOT_DIR="${OPENSSL_PREFIX}" \
    -DCMAKE_PREFIX_PATH="${BREW_PREFIX}/opt/jpeg-turbo;${BREW_PREFIX}/opt/openldap;${BREW_PREFIX}/opt/cyrus-sasl;${OPENSSL_PREFIX};${BREW_PREFIX}"

cmake --build "${BUILD_DIR}" -j "$(sysctl -n hw.ncpu)"
cmake --install "${BUILD_DIR}"

"${ROOT_DIR}/packaging/macos/package-macos.sh" "${INSTALL_DIR}" "${OUT_DIR}"
