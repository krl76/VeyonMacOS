#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
# SPDX-License-Identifier: GPL-2.0-or-later

set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
INSTALL_DIR="${1:-${ROOT_DIR}/dist/install}"
OUT_DIR="${2:-${ROOT_DIR}/dist/macos}"
VERSION="${VEYON_VERSION:-4.11.7}"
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

ASSETS_DIR="${ROOT_DIR}/packaging/macos/assets"
if [[ ! -f "${ASSETS_DIR}/VeyonMaster.png" || ! -f "${ASSETS_DIR}/VeyonConfigurator.png" || ! -f "${ASSETS_DIR}/dmg-bg.png" ]]; then
    swift "${ROOT_DIR}/packaging/macos/generate-assets.swift" "${ASSETS_DIR}" "${VERSION}"
fi

generate_icns() {
    local png1024="$1"
    local out_icns="$2"

    local workdir
    workdir="$(mktemp -d)"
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
    local icon_png="$5"
    local include_cli="$6"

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

    # Generate macOS .icns icon from 1024x1024 squircle asset
    generate_icns "${icon_png}" "${app_dir}/Contents/Resources/${icon_name}.icns"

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
	<key>NSScreenCaptureUsageDescription</key>
	<string>Veyon Master uses Screen Recording permission to broadcast your screen, window, or presentation to student computers during a classroom demo.</string>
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

    # Sign the bundle using CODESIGN_IDENTITY, auto-detected local "VeyonMacOS Self-Signed" cert,
    # or ad-hoc ("-") fallback for CI / other machines.
    local sign_id="${CODESIGN_IDENTITY:-}"
    if [[ -z "${sign_id}" ]]; then
        if security find-identity -v -p codesigning 2>/dev/null | grep -q '"VeyonMacOS Self-Signed"'; then
            sign_id="VeyonMacOS Self-Signed"
        else
            sign_id="-"
        fi
    fi

    if [[ "${sign_id}" != "-" ]]; then
        codesign --force --deep --sign "${sign_id}" --timestamp=none "${app_dir}"
        echo "==> Verified & signed (${sign_id}) ${app_dir}"
    else
        codesign --force --deep --sign - "${app_dir}"
        echo "==> Verified & signed (ad-hoc) ${app_dir}"
    fi
}

create_app_bundle \
    "Veyon Master" \
    "veyon-master" \
    "io.veyon.master" \
    "VeyonMaster" \
    "${ASSETS_DIR}/VeyonMaster.png" \
    "yes"

create_app_bundle \
    "Veyon Configurator" \
    "veyon-configurator" \
    "io.veyon.configurator" \
    "VeyonConfigurator" \
    "${ASSETS_DIR}/VeyonConfigurator.png" \
    "no"

# Create styled drag-and-drop DMG installer with custom Retina background
DMG_STAGING="${OUT_DIR}/dmg-staging"
DMG_RW="${OUT_DIR}/Veyon-${VERSION}-rw.dmg"
DMG_PATH="${OUT_DIR}/Veyon-${VERSION}-macos-${ARCH}.dmg"
VOL_NAME="Veyon ${VERSION}"
rm -rf "${DMG_STAGING}" "${DMG_RW}" "${DMG_PATH}"
mkdir -p "${DMG_STAGING}/.background"
cp -R "${OUT_DIR}/Veyon Master.app" "${DMG_STAGING}/"
cp -R "${OUT_DIR}/Veyon Configurator.app" "${DMG_STAGING}/"
ln -s /Applications "${DMG_STAGING}/Applications"

if [[ -f "${ASSETS_DIR}/dmg-bg.png" && -f "${ASSETS_DIR}/dmg-bg@2x.png" ]]; then
    tiffutil -cathidpicheck "${ASSETS_DIR}/dmg-bg.png" "${ASSETS_DIR}/dmg-bg@2x.png" -out "${DMG_STAGING}/.background/background.tiff"
elif [[ -f "${ASSETS_DIR}/dmg-bg.png" ]]; then
    cp "${ASSETS_DIR}/dmg-bg.png" "${DMG_STAGING}/.background/background.png"
fi

hdiutil create \
    -volname "${VOL_NAME}" \
    -srcfolder "${DMG_STAGING}" \
    -fs HFS+ \
    -fsargs "-c c=64,a=16,e=16" \
    -ov \
    -format UDRW \
    -size 400m \
    "${DMG_RW}"

# Style Finder window inside the DMG (best-effort; skipped gracefully on headless CI if Finder isn't running)
# Detach any existing mounts of the same volume name so the .DS_Store background alias resolves cleanly
for existing_vol in "/Volumes/${VOL_NAME}" "/Volumes/${VOL_NAME}"\ *; do
    if [[ -d "${existing_vol}" ]]; then
        hdiutil detach -force "${existing_vol}" >/dev/null 2>&1 || true
    fi
done

ATTACH_OUT="$(hdiutil attach -readwrite -noverify -noautoopen "${DMG_RW}")"
DMG_DEV="$(echo "${ATTACH_OUT}" | awk '/^\/dev\//{print $1; exit}')"
MOUNT_DIR="$(echo "${ATTACH_OUT}" | awk -F'\t' '/\/Volumes\//{print $NF; exit}')"
sleep 1

chflags hidden "${MOUNT_DIR}/.background" 2>/dev/null || true
chflags hidden "${MOUNT_DIR}/.fseventsd" 2>/dev/null || true

BG_FILE="background.tiff"
[[ ! -f "${MOUNT_DIR}/.background/${BG_FILE}" ]] && BG_FILE="background.png"

osascript <<EOF || true
tell application "Finder"
    tell disk "${VOL_NAME}"
        open
        set current view of container window to icon view
        set toolbar visible of container window to false
        set statusbar visible of container window to false
        set the bounds of container window to {200, 140, 860, 592}
        set viewOptions to the icon view options of container window
        set arrangement of viewOptions to not arranged
        set icon size of viewOptions to 84
        set text size of viewOptions to 13
        set background picture of viewOptions to file ".background:${BG_FILE}"
        set position of item "Veyon Master.app" of container window to {120, 228}
        set position of item "Veyon Configurator.app" of container window to {255, 228}
        set position of item "Applications" of container window to {528, 228}
        try
            set position of item ".background" of container window to {1200, 1200}
        end try
        try
            set position of item ".fseventsd" of container window to {1200, 1200}
        end try
        update without registering applications
        delay 2
        close
        open
        delay 2
        close
    end tell
end tell
EOF

# Wait for Finder to flush .DS_Store to disk before detaching
for _ in 1 2 3 4 5 6 7 8 9 10; do
    if [[ -s "${MOUNT_DIR}/.DS_Store" ]]; then
        break
    fi
    sleep 0.5
done

bless --folder "${MOUNT_DIR}" --openfolder "${MOUNT_DIR}" 2>/dev/null || true
sync
sleep 1
hdiutil detach "${DMG_DEV}" >/dev/null 2>&1 || { sleep 1; hdiutil detach -force "${DMG_DEV}" >/dev/null; }
hdiutil convert "${DMG_RW}" -format UDZO -imagekey zlib-level=9 -o "${DMG_PATH}" >/dev/null
rm -rf "${DMG_STAGING}" "${DMG_RW}"

# Create native macOS .pkg installer wizard (double-click -> Continue -> Install)
PKG_ROOT="${OUT_DIR}/pkg-root"
PKG_COMPONENT="${OUT_DIR}/veyon-component.pkg"
PKG_PLIST="${OUT_DIR}/components.plist"
PKG_DIST="${OUT_DIR}/distribution.xml"
PKG_PATH="${OUT_DIR}/Veyon-${VERSION}-macos-${ARCH}.pkg"
rm -rf "${PKG_ROOT}" "${PKG_COMPONENT}" "${PKG_PLIST}" "${PKG_DIST}" "${PKG_PATH}"
mkdir -p "${PKG_ROOT}/Applications"
cp -R "${OUT_DIR}/Veyon Master.app" "${PKG_ROOT}/Applications/"
cp -R "${OUT_DIR}/Veyon Configurator.app" "${PKG_ROOT}/Applications/"
chmod +x "${ROOT_DIR}/packaging/macos/pkg-scripts/postinstall"

# Disable bundle relocation so macOS Installer always installs into /Applications
pkgbuild --analyze --root "${PKG_ROOT}" "${PKG_PLIST}"
/usr/libexec/PlistBuddy -c "Print" "${PKG_PLIST}" >/dev/null 2>&1 || true
python3 -c '
import plistlib, sys
p = sys.argv[1]
with open(p, "rb") as f:
    comps = plistlib.load(f)
for c in comps:
    c["BundleIsRelocatable"] = False
with open(p, "wb") as f:
    plistlib.dump(comps, f)
' "${PKG_PLIST}"

pkgbuild \
    --root "${PKG_ROOT}" \
    --component-plist "${PKG_PLIST}" \
    --identifier "io.veyon.macos.master" \
    --version "${VERSION}" \
    --install-location "/" \
    --scripts "${ROOT_DIR}/packaging/macos/pkg-scripts" \
    "${PKG_COMPONENT}"

cat > "${PKG_DIST}" <<EOF
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>Veyon ${VERSION} for macOS</title>
    <welcome file="welcome.html" mime-type="text/html"/>
    <license file="COPYING" mime-type="text/plain"/>
    <conclusion file="conclusion.html" mime-type="text/html"/>
    <options customize="never" require-scripts="false" hostArchitectures="${ARCH}"/>
    <domains enable_localSystem="true"/>
    <choices-outline>
        <line choice="default">
            <line choice="io.veyon.macos.master"/>
        </line>
    </choices-outline>
    <choice id="default"/>
    <choice id="io.veyon.macos.master" visible="false">
        <pkg-ref id="io.veyon.macos.master"/>
    </choice>
    <pkg-ref id="io.veyon.macos.master" version="${VERSION}" onConclusion="none">$(basename "${PKG_COMPONENT}")</pkg-ref>
</installer-gui-script>
EOF

PKG_RES_STAGING="${OUT_DIR}/pkg-res"
rm -rf "${PKG_RES_STAGING}"
mkdir -p "${PKG_RES_STAGING}"
cp "${ROOT_DIR}/packaging/macos/pkg-resources/welcome.html" "${PKG_RES_STAGING}/"
cp "${ROOT_DIR}/packaging/macos/pkg-resources/conclusion.html" "${PKG_RES_STAGING}/"
cp "${ROOT_DIR}/COPYING" "${PKG_RES_STAGING}/COPYING"

productbuild \
    --distribution "${PKG_DIST}" \
    --resources "${PKG_RES_STAGING}" \
    --package-path "${OUT_DIR}" \
    "${PKG_PATH}"

rm -rf "${PKG_ROOT}" "${PKG_COMPONENT}" "${PKG_PLIST}" "${PKG_DIST}" "${PKG_RES_STAGING}"

echo "==> Done! Installers created:"
ls -lh "${DMG_PATH}" "${PKG_PATH}"
