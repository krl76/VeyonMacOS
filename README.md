# Veyon for macOS (VeyonMacOS)

[![Build macOS DMG](https://github.com/krl76/VeyonMacOS/actions/workflows/macos.yml/badge.svg)](https://github.com/krl76/VeyonMacOS/actions/workflows/macos.yml)
[![Upstream Veyon](https://img.shields.io/badge/upstream-Veyon%204.11.6-blue)](https://github.com/veyon/veyon)
[![Platform](https://img.shields.io/badge/platform-macOS%20(Apple%20Silicon)-black?logo=apple)](https://github.com/krl76/VeyonMacOS/releases)
[![License: GPLv2+](https://img.shields.io/badge/license-GPLv2%2B-green.svg)](COPYING)

**Native macOS port of [Veyon](https://veyon.io/) (Virtual Eye On Networks)** — enabling teachers to run **Veyon Master**, **Veyon Configurator**, and **Veyon CLI** natively on macOS to monitor and manage classrooms of Windows (and Linux) student computers.

> **Русская версия документации:** [README.ru.md](README.ru.md)

---

## Feature Support Matrix

This port is focused on the **Teacher / Master workstation on macOS** managing **Windows/Linux student PCs** running official Veyon Service (`4.11.x`).

| Feature | Status | Notes |
| --- | :---: | --- |
| **Veyon Master** (Live classroom monitoring) | ✅ Working | Native Qt 6 + `libjpeg-turbo` VNC client |
| **Veyon Configurator** (Rooms, computers, settings) | ✅ Working | Stores config in `~/Library/Application Support/Veyon/Veyon.conf` |
| **Built-in LAN Network Scanner** (Auto-discover PCs) | ✅ Working | Finds Veyon PCs on your subnet + resolves hostname & MAC |
| **Veyon CLI** (`veyon-cli`) | ✅ Working | Bundled inside `Veyon Master.app/Contents/MacOS/veyon-cli` |
| **Key File Authentication** (RSA 4096-bit) | ✅ Working | Recommended method for macOS Master ↔ Windows Clients |
| **Remote View & Remote Control** | ✅ Working | Full mouse & keyboard control of Windows/Linux PCs |
| **Lock / Unlock Student Screens** | ✅ Working | Executed on student machines |
| **Send Text Messages** | ✅ Working | Send messages to selected or all students |
| **Start Programs & Open Websites** | ✅ Working | Launch apps/URLs on student machines |
| **File Transfer** (Distribute & Collect) | ✅ Working | Send materials to students and collect work |
| **Take Screenshots** | ✅ Working | Saved to `~/Library/Application Support/Veyon/Screenshots` |
| **Power Control** (Wake-on-LAN, Reboot, Shutdown, Logoff) | ✅ Working | Native macOS default route detection for WoL |
| **Share Selected Student's Screen** (Student → Class) | ✅ Working | Uses DemoServer on the selected Windows/Linux PC |
| **Share Teacher's macOS Screen** (macOS → Class) | 🚧 Planned | Requires native macOS ScreenCaptureKit DemoServer |
| **macOS Student Client (`veyon-service`)** | 🚧 Planned | Future milestone |

---

## Installation (macOS)

### Option 1: Native Installer Wizard (`.pkg` — Recommended)
1. Download `Veyon-*-macos-arm64.pkg` from [GitHub Releases](https://github.com/krl76/VeyonMacOS/releases).
2. Double-click the `.pkg` *(if macOS says the developer is unidentified, right-click → **Open**)* and follow **Continue → Install**.
3. Both **Veyon Master.app** and **Veyon Configurator.app** are installed automatically into `/Applications` (and `veyon-cli` into `/usr/local/bin/veyon-cli`).

### Option 2: Drag-and-Drop Disk Image (`.dmg`)
1. Download `Veyon-*-macos-arm64.dmg` from [GitHub Releases](https://github.com/krl76/VeyonMacOS/releases).
2. Open the `.dmg` and drag **Veyon Master.app** and **Veyon Configurator.app** into **Applications**.
3. If macOS Gatekeeper warns on first launch (unsigned community build), run once in Terminal:
   ```bash
   xattr -cr "/Applications/Veyon Master.app" "/Applications/Veyon Configurator.app"
   ```

> When macOS prompts for **Local Network** permission on first launch, click **Allow** so Veyon can reach classroom computers.

---

## Quick Setup: macOS Teacher ↔ Windows Students (Key File Authentication)

### Step 1: On the macOS Teacher Computer
1. Open **Veyon Configurator.app**.
2. Go to **General → Authentication** and select **Key file authentication**.
3. Go to **Authentication keys**:
   - Click **Create key pair** and give it a name (e.g. `teacher`).
   - Select the **public** key (`teacher/public`) and click **Export key** to save `teacher_public_key.pem` (e.g. to a USB drive or shared folder).
4. Go to **Locations & computers**:
   - Add a location (classroom name, e.g. `Room 101`).
   - Click **Scan network...** to automatically discover all Windows/Linux PCs running Veyon on your local subnet (with hostname & MAC address), or add computers manually with `+`.
5. Click **Apply**.

### Step 2: On Each Windows Student Computer
1. Install official **Veyon 4.11.x for Windows** from [veyon.io/download](https://veyon.io/download/) (uncheck *Veyon Master* during installation — only the service is needed on student PCs).
2. Open **Veyon Configurator** on Windows:
   - Under **General → Authentication**, select **Key file authentication**.
   - Under **Authentication keys**, click **Import key** and select `teacher_public_key.pem` exported from the Mac.
   - Click **Apply** (this restarts the Veyon Service).
3. Ensure Windows Firewall allows Veyon Server (port `11100` TCP — configured automatically by the official Windows installer).

### Step 3: Start Monitoring
Open **Veyon Master.app** on your Mac, open the **Locations & computers** sidebar, and check your classroom — all student screens should appear immediately!

---

## Configuration & Data Paths on macOS

- **Configuration file:** `~/Library/Application Support/Veyon/Veyon.conf`
- **Authentication keys:** `~/Library/Application Support/Veyon/keys/{private,public}/`
- **Screenshots:** `~/Library/Application Support/Veyon/Screenshots/`
- **CLI tool:** `/Applications/Veyon Master.app/Contents/MacOS/veyon-cli`

*(If a system-wide `/Library/Application Support/Veyon/Veyon.conf` exists, Veyon uses `/Library/Application Support/Veyon` instead.)*

---

## Building from Source on macOS

### Prerequisites
- macOS 13+ (tested on macOS 15 Sequoia, Apple Silicon `arm64`)
- Xcode Command Line Tools (`xcode-select --install`)
- [Homebrew](https://brew.sh/)

### Install dependencies
```bash
brew install cmake ninja pkgconf qtbase qt5compat qttools qtsvg qthttpserver qca libpng jpeg-turbo lzo openldap cyrus-sasl
```

### Clone and build `.app` bundles + `.dmg`
```bash
git clone --recursive https://github.com/krl76/VeyonMacOS.git
cd VeyonMacOS
./packaging/macos/build-macos.sh
```

The resulting self-contained `.app` bundles and `.dmg` installer will be written to `dist/macos/`.

---

## Architecture & Upstream Attribution

This repository is a community macOS port based on official **[Veyon](https://github.com/veyon/veyon)** (`v4.11.6`), adding a native macOS platform plugin ([`plugins/platform/macos`](plugins/platform/macos)), macOS CMake & bundle integration, and automated `.dmg` packaging.

- Original project: **Veyon Solutions / Tobias Junghans** — [https://veyon.io/](https://veyon.io/)
- Official documentation: [https://docs.veyon.io/](https://docs.veyon.io/)

## License

Copyright (c) 2004-2026 Tobias Junghans / Veyon Solutions.
macOS port contributions (c) 2026 VeyonMacOS Contributors.

Licensed under the **GNU General Public License v2.0 or later (GPLv2+)**. See [COPYING](COPYING) for details.
