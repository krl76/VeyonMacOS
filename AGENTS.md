# AGENTS.md — VeyonMacOS

Guidance for AI coding agents and contributors working in this repository.

---

## 1. Project Overview

**VeyonMacOS** is a native Apple Silicon (`arm64`) macOS port of [Veyon](https://veyon.io) (based on upstream `v4.11.6`), built with **C++20 / Objective-C++ / Qt 6** for teachers running macOS to monitor and manage Windows and Linux classrooms.

- **License**: GPLv2+ (`COPYING`). Preserve all upstream `Veyon Solutions / Tobias Junghans` copyright headers and SPDX tags.
- **Remotes**:
  - `origin`: `https://github.com/krl76/VeyonMacOS.git` (public fork, default branch `main`)
  - `upstream`: `https://github.com/veyon/veyon.git` (reference upstream)
- **Target platform**: macOS 13+ on Apple Silicon (`arm64`). Student PCs typically run official Windows/Linux Veyon builds — always keep wire protocol compatibility with upstream Veyon 4.x.

---

## 2. Repository Map (macOS-Relevant Areas)

| Path | Responsibility |
| --- | --- |
| `CMakeLists.txt` | Top-level CMake build, Qt 6 & macOS flags, bundled `libvncserver` config (`WITH_OPENSSL OFF` on Apple) |
| `core/src/VeyonMasterInterface.h` | Core virtual interface implemented by `VeyonMaster` and consumed by all plugins (**ABI-sensitive!**) |
| `core/src/VncViewWidget.cpp` | VNC framebuffer widget (includes `#ifdef Q_OS_MACOS` direct `QPainter::drawImage` Retina optimization) |
| `master/src/VeyonMaster.{h,cpp}` | Master controller, feature execution, selection-aware toolbar targeting, per-computer mode toggling |
| `master/src/MainWindow.{h,cpp}` | Main window toolbar, live Lock/Unlock mode sync for selected computers, sidebar wiring |
| `master/src/ComputerMonitoringWidget.{h,cpp}` | Monitoring grid, `Esc` selection clearing, right-click context menu with target header |
| `master/src/ComputerSelectPanel.{h,cpp}` | Left sidebar (`Locations & Computers`) with right-click context menu forwarding |
| `plugins/platform/macos/` | macOS platform plugin (`MacOsPlatformPlugin`, `MacOsFilesystemFunctions`, `MacOsNetworkFunctions`, `MacOsCoreFunctions`, etc.) |
| `plugins/demo/MacOsScreenCaptureVncServer.{h,mm}` | In-process `ScreenCaptureKit` + bundled `libvncserver` Demo VNC server (display/window/app, Retina scaling, 16:9 fit) |
| `plugins/demo/MacOsDemoSourceDialog.{h,cpp}` | Native source picker dialog for macOS Demo (Display / Window / Application, resolution & aspect presets) |
| `plugins/demo/DemoFeaturePlugin.{h,cpp}` | Demo server/client lifecycle, in-process macOS preview client, `Live`-mode protection |
| `plugins/remoteaccess/RemoteAccessWidget.{h,cpp}` | Remote Access window, pinned macOS toolbar, Lock/Demo/Actions controls |
| `packaging/macos/build-macos.sh` | Clean configure + full build + install + DMG/PKG packaging |
| `packaging/macos/package-macos.sh` | Bundles `dist/install` into signed `Veyon Master.app` & `Veyon Configurator.app`, builds styled HFS+ `.dmg` and `.pkg` |
| `packaging/macos/generate-assets.swift` | Generates app icons and DMG background assets |
| `.github/workflows/macos.yml` | Active GitHub Actions workflow (`Build macOS Installers`). Upstream `build.yml` and `release.yml` are disabled on this fork. |

---

## 3. Build, Packaging & Verification Commands

### Prerequisites (Homebrew on Apple Silicon)
Qt 6 (`qt`), `qca`, `openssl@3` or `openssl@4`, `jpeg-turbo`, `openldap`, `cyrus-sasl`, `cmake`, `ninja`, `pkg-config`.

### Full Build + Installers (`.dmg` and `.pkg`)
```bash
./packaging/macos/build-macos.sh
```
Outputs:
- `dist/macos/Veyon Master.app`
- `dist/macos/Veyon Configurator.app`
- `dist/macos/Veyon-4.11.6-macos-arm64.dmg`
- `dist/macos/Veyon-4.11.6-macos-arm64.pkg`

### Fast Incremental Rebuild + Repackaging
When `build/` is already configured and you only modified specific targets (e.g. `veyon-master`, `demo`, `remoteaccess`):
```bash
cmake --build build --target veyon-master demo remoteaccess -j8
cmake --install build --prefix dist/install
./packaging/macos/package-macos.sh
git checkout -- translations/
```
> **CRITICAL**: `packaging/macos/package-macos.sh` packages from `dist/install`, **NOT** directly from `build/`! Always run `cmake --install build --prefix dist/install` before running `package-macos.sh`, or your changes will not be included in the `.app`/`.dmg`/`.pkg`.

### Mandatory Post-Build Verification
Before handing an installer to the user or publishing a release:
```bash
# 1. Verify code signatures
codesign --verify --deep --strict "dist/macos/Veyon Master.app"
codesign --verify --deep --strict "dist/macos/Veyon Configurator.app"

# 2. Verify zero non-relocatable Homebrew / local paths leaked into binaries or plugins
otool -L -l "dist/macos/Veyon Master.app/Contents/MacOS/veyon-master" \
            "dist/macos/Veyon Master.app/Contents/PlugIns/veyon/"*.dylib \
  | grep -E '/opt/homebrew|/Users/' && echo "LEAK FOUND!" || echo "OK: relocatable"

# 3. Smoke-test plugin loading
"dist/macos/Veyon Master.app/Contents/MacOS/veyon-cli" plugin list

# 4. Ensure translations/*.ts wasn't dirtied by the build
git status --short
```
If manually patching a binary/dylib inside `dist/macos/*.app` without running `package-macos.sh`, **always** strip `/opt/homebrew` & `/Users/...` `LC_RPATH` entries with `install_name_tool -delete_rpath` and rewrite non-system `otool -L` dependencies to `@rpath/...` before re-signing, otherwise Qt loads duplicate frameworks and crashes immediately.

---

## 4. Critical Engineering Invariants & Known Gotchas

1. **ABI / vtable stability (`VeyonMasterInterface` & `core/`)**
   - Never insert a new `virtual` method in the middle of `VeyonMasterInterface` or any other `core/` virtual class — that shifts vtable slots and causes `EXC_BAD_ACCESS` crashes in plugins.
   - Prefer adding non-virtual `Q_SLOTS` / `Q_INVOKABLE` methods on `VeyonMaster` (invoked via `QMetaObject::invokeMethod`) when plugins need new master helpers.
   - If you **must** add a virtual method to a `core/` interface, append it strictly at the **end** of the class and rebuild **all** targets (`cmake --build build -j8`), not just `veyon-core` and one plugin.

2. **Bundled `libvncserver` + OpenSSL 4**
   - `CMakeLists.txt` forces `WITH_OPENSSL OFF` for the bundled `libvncserver` on Apple so it uses its built-in `d3des` and `sha1`.
   - Do **not** re-enable OpenSSL inside `libvncserver`: OpenSSL 4 disables single-DES by default, which breaks RFB VNCAuth (`VncClientProtocol: authentication failed!`) and leaves Demo stuck loading on student PCs.

3. **macOS 15 Sequoia TCC & Ad-Hoc Signatures**
   - Local and CI builds use ad-hoc signing (`codesign --sign -`). Every rebuild changes the app's `cdhash`.
   - On macOS Sequoia, simply toggling Screen Recording off/on in System Settings does **not** refresh TCC for a changed `cdhash`. Users must select `Veyon Master`, click `−` to remove the stale entry, and click `+` to re-add `/Applications/Veyon Master.app`.

4. **Windows `VncView` Scaling & Retina Capture (`MacOsScreenCaptureVncServer.mm`)**
   - Official Windows Veyon `VncView` never upscales frames smaller than the student monitor and left-aligns narrower aspect ratios (causing a black bar on the right for 16:10 MacBooks on 16:9 Windows screens).
   - `SCDisplay.width/height` are in logical points (`1440×900`), not Retina pixels (`2880×1800`) — always multiply by `NSScreen.backingScaleFactor`.
   - Keep `scalesToFit = YES`, `ignoreShadowsSingleWindow = YES`, and `preservesAspectRatio = NO` for `Fit16x9Stretch` mode so 16:9 student monitors fill cleanly edge-to-edge.
   - Keep `rfbProcessEvents(m_rfbScreen, 0)` non-blocking while holding `m_screenMutex`, and always call `m_macDemoServer->close()` before terminating the demo server.

5. **Retina VNC Rendering (`core/src/VncViewWidget.cpp`)**
   - On `#ifdef Q_OS_MACOS`, `VncViewWidget::paintEvent()` draws directly via `QPainter::drawImage(QRect(QPoint(0, 0), scaledSize()), image, source)` with `SmoothPixmapTransform` instead of rebuilding a full-frame CPU `QImage::scaled()` on every dirty rect. Keep this path intact to avoid severe lag with Windows student PCs.

6. **Demo + Remote Access `UpdateMode::Live` (`plugins/demo/DemoFeaturePlugin.cpp`)**
   - `DemoFeaturePlugin::controlDemoClient()` must **never** downgrade a computer whose `updateMode()` is `ComputerControlInterface::UpdateMode::Live` to `UpdateMode::Disabled`.
   - Overwriting `Live` with `Disabled` drops open Remote Access windows to `Quality::Lowest` (JPEG quality 0 color/block artifacts) and `UpdateIntervalDisabled` (1 frame per 10 seconds), and fails to restore `Live` when Demo stops.

7. **Styled DMG Packaging (`packaging/macos/package-macos.sh`)**
   - Keep `-fs HFS+` for the RW DMG, auto-detach stale `/Volumes/Veyon ...` mountpoints before mounting, wait for a non-empty `.DS_Store` flush, and run `bless --openfolder`. APFS DMGs do not reliably preserve Finder icon layout.

8. **Translations Churn**
   - Building runs `lupdate`/translation steps that may touch files in `translations/`. **Never** commit unintended `translations/*.ts` diffs — always revert them with `git checkout -- translations/` before committing.

9. **ObjC++ & C++20 Warnings (`-Werror`)**
   - Cast Apple enum/option bitmasks explicitly (`static_cast<uint32_t>(...)`) to avoid C++20 bitwise enum warnings under `-Werror`.
   - Use `CMSampleBufferGetSampleAttachmentsArray` (not `GetSampleBuffer...`).

---

## 5. Coding & UI Conventions

- **Formatting**: Follow `.clang-format` in repo root (tabs for indentation, Allman braces, Qt conventions).
- **Portability**: Guard macOS-specific changes with `#ifdef Q_OS_MACOS` where modifying shared `core/`, `master/`, or cross-platform `plugins/` files so Linux/Windows builds remain intact.
- **User-facing paths & config**: Store macOS user preferences (e.g. `DemoUi.ini`) in `VeyonCore::filesystem().personalAppDataPath()`, never hardcoded `/tmp` or bundle paths.
- **Localization**: Keep default strings in English with `tr()`. For macOS-only dialogs/labels not present in upstream `.qm` catalogs, provide clean Russian fallback via `QLocale().language() == QLocale::Russian` when appropriate.

---

## 6. Git & Release Workflow

- **Commit hygiene**: Keep commits focused and descriptive. Never commit `build/`, `dist/`, `.DS_Store`, or accidental `translations/*.ts` updates.
- **Testing before push**: Build and verify `.dmg` / `.pkg` locally (and let the user test on real classroom hardware when making UI/streaming changes) before pushing to `origin main` or tagging a release.
- **Tagging convention**: `v<upstream-version>-macos.<N>` (e.g., `v4.11.6-macos.3`).
- **Publishing a GitHub Release**:
  ```bash
  # 1. Push commit & annotated tag
  git push origin HEAD:main
  git tag -a v4.11.6-macos.<N> -m "VeyonMacOS v4.11.6-macos.<N>"
  git push origin v4.11.6-macos.<N>

  # 2. Compute SHA-256 checksums
  shasum -a 256 dist/macos/Veyon-4.11.6-macos-arm64.dmg dist/macos/Veyon-4.11.6-macos-arm64.pkg

  # 3. Create release (always specify -R krl76/VeyonMacOS)
  gh release create v4.11.6-macos.<N> \
    -R krl76/VeyonMacOS \
    dist/macos/Veyon-4.11.6-macos-arm64.dmg \
    dist/macos/Veyon-4.11.6-macos-arm64.pkg \
    --title "VeyonMacOS v4.11.6-macos.<N>" \
    --notes "<changelog + SHA-256 table>"
  ```
