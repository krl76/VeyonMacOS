#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
# SPDX-License-Identifier: GPL-2.0-or-later

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
INSTALL_DIR="${1:-${ROOT_DIR}/dist/install}"
OUT_DIR="${2:-${ROOT_DIR}/dist/macos}"
VERSION="${VEYON_VERSION:-4.11.6}"
ARCH="$(uname -m)"

BREW_PREFIX="$(brew --prefix)"
MACDEPLOYQT="${BREW_PREFIX}/bin/macdeployqt"
QCA_CRYPTO_DIR="${BREW_PREFIX}/opt/qca/lib/qt/plugins/crypto"

if [[ ! -x "${MACDEPLOYQT}" ]]; then
    echo "Error: macdeployqt not found at ${MACDEPLOYQT}" >&2
    exit 1
fi

rm -rf "${OUT_DIR}"
mkdir -p "${OUT_DIR}"

generate_icns() {
    local svg_path="$1"
    local ico_fallback="$2"
    local out_icns="$3"

    local workdir
    workdir="$(mktemp -d)"
    local png1024="${workdir}/icon1024.png"

    if qlmanage -t -s 1024 -o "${workdir}" "${svg_path}" >/dev/null 2>&1 && [[ -f "${workdir}/$(basename "${svg_path}").png" ]]; then
        mv "${workdir}/$(basename "${svg_path}").png" "${png1024}"
    else
        sips -s format png "${ico_fallback}" --out "${png1024}" >/dev/null
    fi

    local iconset="${workdir}/icon.iconset"
    mkdir -p "${iconset}"

    for size in 16 32 128 256 512; do
        sips -z "${size}" "${size}" "${png1024}" --out "${iconset}/icon_${size}x${size}.png" >/dev/null
        local size2x=$((size * 2))
        sips -z "${size2x}" "${size2x}" "${png1024}" --out "${iconset}/icon_${size}x${size}@2x.png" >/dev/null
    done

    iconutil -c icns "${iconset}" -o "${out_icns}"
    rm -rf "${workdir}"
}

# Recursively copy any non-system dylibs referenced by Mach-O files in the bundle
# into Contents/Frameworks and rewrite their load commands to @rpath/<basename>.
bundle_non_system_dylibs() {
    local app_dir="$1"
    local frameworks_dir="${app_dir}/Contents/Frameworks"

    # Collect Mach-O binaries & dylibs inside the bundle
    local changed=1
    local pass=0
    while [[ ${changed} -eq 1 && ${pass} -lt 10 ]]; do
        changed=0
        pass=$((pass + 1))

        while IFS= read -r -d '' macho; do
            local deps
            deps="$(otool -L "${macho}" | tail -n +2 | awk '{print $1}')"
            while IFS= read -r dep; do
                [[ -z "${dep}" ]] && continue
                case "${dep}" in
                    /System/*|/usr/lib/*|@executable_path/*|@loader_path/*|@rpath/*)
                        continue
                        ;;
                esac

                local resolved_dep="${dep}"
                if [[ ! -f "${resolved_dep}" ]]; then
                    # Try finding inside install dir
                    if [[ -f "${INSTALL_DIR}/lib/veyon/$(basename "${dep}")" ]]; then
                        resolved_dep="${INSTALL_DIR}/lib/veyon/$(basename "${dep}")"
                    else
                        continue
                    fi
                fi

                # Handle framework paths like /opt/homebrew/.../Foo.framework/Versions/A/Foo
                if [[ "${resolved_dep}" == *".framework/"* ]]; then
                    local fw_root="${resolved_dep%%.framework/*}.framework"
                    local fw_name
                    fw_name="$(basename "${fw_root}")"
                    local rel_inside_fw="${resolved_dep#*"${fw_name}/"}"
                    local target_fw="${frameworks_dir}/${fw_name}"
                    if [[ ! -d "${target_fw}" ]]; then
                        ditto "${fw_root}" "${target_fw}"
                        chmod -R u+w "${target_fw}"
                        changed=1
                    fi
                    local new_ref="@rpath/${fw_name}/${rel_inside_fw}"
                    chmod u+w "${macho}" 2>/dev/null || true
                    install_name_tool -change "${dep}" "${new_ref}" "${macho}"
                else
                    local base
                    base="$(basename "${resolved_dep}")"
                    local target_dylib="${frameworks_dir}/${base}"
                    if [[ ! -f "${target_dylib}" ]]; then
                        cp -L "${resolved_dep}" "${target_dylib}"
                        chmod u+w "${target_dylib}"
                        install_name_tool -id "@rpath/${base}" "${target_dylib}"
                        changed=1
                    fi
                    chmod u+w "${macho}" 2>/dev/null || true
                    install_name_tool -change "${dep}" "@rpath/${base}" "${macho}"
                fi
            done <<< "${deps}"
        done < <(find "${app_dir}/Contents/MacOS" "${app_dir}/Contents/PlugIns" "${frameworks_dir}" \
            \( -type f -perm +111 -o -name "*.dylib" \) -print0 2>/dev/null)
    done

    # Fix LC_ID_DYLIB on any framework/dylib in Contents/Frameworks that still has an absolute ID
    while IFS= read -r -d '' fw_bin; do
        if ! file "${fw_bin}" | grep -q "Mach-O"; then
            continue
        fi
        local cur_id
        cur_id="$(otool -D "${fw_bin}" | tail -n +2 | head -n 1)"
        if [[ "${cur_id}" == /opt/homebrew/* || "${cur_id}" == /usr/local/* || "${cur_id}" == /Users/* ]]; then
            chmod u+w "${fw_bin}" 2>/dev/null || true
            local rel_path="${fw_bin#"${frameworks_dir}/"}"
            install_name_tool -id "@rpath/${rel_path}" "${fw_bin}"
        fi
    done < <(find "${frameworks_dir}" -type f -print0 2>/dev/null)

    # Clean up any leftover absolute rpaths (e.g. /opt/homebrew/lib or build/install dirs)
    while IFS= read -r -d '' macho; do
        # Skip non-Mach-O files (like shell scripts or plists)
        if ! file "${macho}" | grep -q "Mach-O"; then
            continue
        fi
        chmod u+w "${macho}" 2>/dev/null || true

        local rpaths
        rpaths="$(otool -l "${macho}" | awk '/cmd LC_RPATH/{f=1} f && /path /{print $2; f=0}')"
        local has_fw_rpath=0
        while IFS= read -r rp; do
            [[ -z "${rp}" ]] && continue
            if [[ "${rp}" == "@executable_path/../Frameworks" ]]; then
                has_fw_rpath=1
            elif [[ "${rp}" == /* ]]; then
                install_name_tool -delete_rpath "${rp}" "${macho}" 2>/dev/null || true
            fi
        done <<< "${rpaths}"

        if [[ ${has_fw_rpath} -eq 0 ]]; then
            install_name_tool -add_rpath "@executable_path/../Frameworks" "${macho}" 2>/dev/null || true
        fi
    done < <(find "${app_dir}/Contents/MacOS" "${app_dir}/Contents/PlugIns" "${frameworks_dir}" \
        -type f -print0 2>/dev/null)
}

create_app_bundle() {
    local app_name="$1"
    local main_bin="$2"
    local bundle_id="$3"
    local icon_name="$4"
    local svg_icon="$5"
    local ico_icon="$6"
    local include_cli="$7"

    local app_dir="${OUT_DIR}/${app_name}.app"
    echo "==> Creating ${app_name}.app"

    mkdir -p \
        "${app_dir}/Contents/MacOS" \
        "${app_dir}/Contents/Frameworks" \
        "${app_dir}/Contents/PlugIns/veyon" \
        "${app_dir}/Contents/PlugIns/crypto" \
        "${app_dir}/Contents/Resources/translations"

    # Copy main executable (+ optional CLI)
    cp "${INSTALL_DIR}/bin/${main_bin}" "${app_dir}/Contents/MacOS/${main_bin}"
    chmod +x "${app_dir}/Contents/MacOS/${main_bin}"
    if [[ "${include_cli}" == "yes" ]]; then
        cp "${INSTALL_DIR}/bin/veyon-cli" "${app_dir}/Contents/MacOS/veyon-cli"
        chmod +x "${app_dir}/Contents/MacOS/veyon-cli"
    fi

    # Copy Veyon shared libraries
    for lib in libveyon-core.dylib libvncclient.1.dylib libvncserver.1.dylib libkldap-light.dylib; do
        if [[ -f "${INSTALL_DIR}/lib/veyon/${lib}" ]]; then
            cp -L "${INSTALL_DIR}/lib/veyon/${lib}" "${app_dir}/Contents/Frameworks/${lib}"
            chmod u+w "${app_dir}/Contents/Frameworks/${lib}"
            install_name_tool -id "@rpath/${lib}" "${app_dir}/Contents/Frameworks/${lib}"
        fi
    done

    # Copy Veyon plugins
    for plugin in "${INSTALL_DIR}"/lib/veyon/*.dylib; do
        local base
        base="$(basename "${plugin}")"
        case "${base}" in
            lib*) continue ;;
        esac
        cp -L "${plugin}" "${app_dir}/Contents/PlugIns/veyon/${base}"
        chmod u+w "${app_dir}/Contents/PlugIns/veyon/${base}"
        install_name_tool -id "@rpath/${base}" "${app_dir}/Contents/PlugIns/veyon/${base}"
    done

    # Copy QCA OpenSSL plugin (provides RSA key generation & auth)
    if [[ -f "${QCA_CRYPTO_DIR}/libqca-ossl.dylib" ]]; then
        cp -L "${QCA_CRYPTO_DIR}/libqca-ossl.dylib" "${app_dir}/Contents/PlugIns/crypto/libqca-ossl.dylib"
        chmod u+w "${app_dir}/Contents/PlugIns/crypto/libqca-ossl.dylib"
        install_name_tool -id "@rpath/libqca-ossl.dylib" "${app_dir}/Contents/PlugIns/crypto/libqca-ossl.dylib"
    else
        echo "Warning: libqca-ossl.dylib not found at ${QCA_CRYPTO_DIR}" >&2
    fi

    # Copy Veyon translations and build CFBundleLocalizations entries
    local localizations_xml=$'\t\t<string>en</string>\n'
    if [[ -d "${INSTALL_DIR}/share/veyon/translations" ]]; then
        cp "${INSTALL_DIR}/share/veyon/translations/"*.qm "${app_dir}/Contents/Resources/translations/" 2>/dev/null || true
        for qm in "${app_dir}/Contents/Resources/translations"/veyon_*.qm; do
            [[ -f "${qm}" ]] || continue
            local lang
            lang="$(basename "${qm}")"
            lang="${lang#veyon_}"
            lang="${lang%.qm}"
            localizations_xml+=$'\t\t<string>'"${lang}"$'</string>\n'
        done
    fi

    # Generate macOS .icns icon
    generate_icns "${svg_icon}" "${ico_icon}" "${app_dir}/Contents/Resources/${icon_name}.icns"

    # Write Info.plist
    cat > "${app_dir}/Contents/Info.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>CFBundleDevelopmentRegion</key>
	<string>en</string>
	<key>CFBundleLocalizations</key>
	<array>
${localizations_xml}	</array>
	<key>CFBundleDisplayName</key>
	<string>${app_name}</string>
	<key>CFBundleExecutable</key>
	<string>${main_bin}</string>
	<key>CFBundleIconFile</key>
	<string>${icon_name}</string>
	<key>CFBundleIdentifier</key>
	<string>${bundle_id}</string>
	<key>CFBundleInfoDictionaryVersion</key>
	<string>6.0</string>
	<key>CFBundleName</key>
	<string>${app_name}</string>
	<key>CFBundlePackageType</key>
	<string>APPL</string>
	<key>CFBundleShortVersionString</key>
	<string>${VERSION}</string>
	<key>CFBundleVersion</key>
	<string>${VERSION}</string>
	<key>LSMinimumSystemVersion</key>
	<string>13.0</string>
	<key>NSHighResolutionCapable</key>
	<true/>
	<key>NSPrincipalClass</key>
	<string>NSApplication</string>
	<key>NSLocalNetworkUsageDescription</key>
	<string>Veyon requires local network access to monitor and manage classroom computers.</string>
</dict>
</plist>
EOF

    # Deploy Qt frameworks & plugins
    local deploy_args=("${app_dir}" "-always-overwrite" "-libpath=${INSTALL_DIR}/lib/veyon")
    if [[ "${include_cli}" == "yes" ]]; then
        deploy_args+=("-executable=${app_dir}/Contents/MacOS/veyon-cli")
    fi
    if [[ -f "${app_dir}/Contents/PlugIns/veyon/webapi.dylib" ]]; then
        deploy_args+=("-executable=${app_dir}/Contents/PlugIns/veyon/webapi.dylib")
    fi
    if [[ -f "${app_dir}/Contents/PlugIns/crypto/libqca-ossl.dylib" ]]; then
        deploy_args+=("-executable=${app_dir}/Contents/PlugIns/crypto/libqca-ossl.dylib")
    fi

    "${MACDEPLOYQT}" "${deploy_args[@]}"

    # Ensure qt.conf isolates Qt plugin discovery strictly to the app bundle
    cat > "${app_dir}/Contents/Resources/qt.conf" <<'EOF'
[Paths]
Prefix = .
Plugins = PlugIns
EOF

    # Bundle any remaining Homebrew/install dylibs and clean up absolute paths
    bundle_non_system_dylibs "${app_dir}"

    # Verify no stray /opt/homebrew or /Users references remain
    local stray_refs=""
    while IFS= read -r -d '' macho; do
        if ! file "${macho}" | grep -q "Mach-O"; then
            continue
        fi
        local bad
        bad="$(otool -L "${macho}" | tail -n +2 | awk '{print $1}' | grep -E '^(/opt/homebrew|/usr/local|/Users)' || true)"
        if [[ -n "${bad}" ]]; then
            stray_refs+="${macho}: ${bad}"$'\n'
        fi
    done < <(find "${app_dir}/Contents/MacOS" "${app_dir}/Contents/PlugIns" "${app_dir}/Contents/Frameworks" -type f -print0)

    if [[ -n "${stray_refs}" ]]; then
        echo "Error: found unbundled library references in ${app_name}.app:" >&2
        echo "${stray_refs}" >&2
        exit 1
    fi

    # Ad-hoc code sign the bundle (required on Apple Silicon)
    codesign --force --deep --sign - "${app_dir}"
    echo "==> Verified & signed ${app_dir}"
}

create_app_bundle \
    "Veyon Master" \
    "veyon-master" \
    "io.veyon.master" \
    "VeyonMaster" \
    "${ROOT_DIR}/master/data/veyon-master.svg" \
    "${ROOT_DIR}/master/data/veyon-master.ico" \
    "yes"

create_app_bundle \
    "Veyon Configurator" \
    "veyon-configurator" \
    "io.veyon.configurator" \
    "VeyonConfigurator" \
    "${ROOT_DIR}/configurator/data/veyon-configurator.svg" \
    "${ROOT_DIR}/configurator/data/veyon-configurator.ico" \
    "no"

# Create drag-and-drop DMG installer
DMG_STAGING="${OUT_DIR}/dmg-staging"
DMG_PATH="${OUT_DIR}/Veyon-${VERSION}-macos-${ARCH}.dmg"
rm -rf "${DMG_STAGING}" "${DMG_PATH}"
mkdir -p "${DMG_STAGING}"
cp -R "${OUT_DIR}/Veyon Master.app" "${DMG_STAGING}/"
cp -R "${OUT_DIR}/Veyon Configurator.app" "${DMG_STAGING}/"
ln -s /Applications "${DMG_STAGING}/Applications"

hdiutil create \
    -volname "Veyon ${VERSION}" \
    -srcfolder "${DMG_STAGING}" \
    -ov \
    -format UDZO \
    "${DMG_PATH}"

rm -rf "${DMG_STAGING}"

echo "==> Done! DMG created at: ${DMG_PATH}"
ls -lh "${DMG_PATH}"
