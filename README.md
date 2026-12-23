<div align="center">

<img src="packaging/macos/assets/VeyonMaster.png" width="112" height="112" alt="VeyonMacOS Icon" />

# Veyon for macOS (VeyonMacOS)

**Free, Open-Source Classroom Management & Computer Lab Monitoring for macOS**
*Community macOS port of [Veyon](https://veyon.io/) — manage Windows & Linux student PCs natively from a Mac.*

[![Build macOS Installers](https://github.com/krl76/VeyonMacOS/actions/workflows/macos.yml/badge.svg)](https://github.com/krl76/VeyonMacOS/actions/workflows/macos.yml)
[![Latest Release](https://img.shields.io/github/v/release/krl76/VeyonMacOS?label=download&color=0ea5e9)](https://github.com/krl76/VeyonMacOS/releases)
[![Downloads](https://img.shields.io/github/downloads/krl76/VeyonMacOS/total?label=downloads&color=16a34a)](https://github.com/krl76/VeyonMacOS/releases)
[![Upstream Veyon](https://img.shields.io/badge/upstream-Veyon%204.11.7-blue)](https://github.com/veyon/veyon)
[![Platform](https://img.shields.io/badge/platform-macOS%2013%2B%20(Apple%20Silicon)-black?logo=apple)](https://github.com/krl76/VeyonMacOS/releases)
[![License: GPLv2+](https://img.shields.io/badge/license-GPLv2%2B-green.svg)](COPYING)

[Download (.pkg / .dmg)](https://github.com/krl76/VeyonMacOS/releases) • [Screenshots](#screenshots) • [Quick Setup](#quick-setup-macos-teacher--windows-students-key-file-authentication) • [FAQ](#faq) • [Support the Project](#support-the-project) • **[Русская версия](README.ru.md)**

</div>

---

## Overview

**VeyonMacOS** is an unofficial, free, open-source **native macOS port of [Veyon](https://veyon.io/) (Virtual Eye On Networks)** — enabling teachers, instructors, and lab administrators to run **Veyon Master**, **Veyon Configurator**, and **Veyon CLI** natively on **macOS (Apple Silicon M1/M2/M3/M4)** to monitor and control classrooms of **Windows and Linux student computers**.

Looking for a **free, open-source alternative on macOS** to commercial classroom management tools like **LanSchool**, **NetSupport School**, **AB Tutor**, **Mythware**, or **Apple Classroom** (which cannot control Windows/Linux PCs)? **VeyonMacOS** connects directly to the official free **Veyon Service (`4.11.x`)** on Windows and Linux student machines — no paid licenses, no cloud subscriptions, and no virtualization required.

### Highlights of the macOS Port
- **Native macOS Demo Server (`ScreenCaptureKit`)** — broadcast your **entire display**, a **single window** (ideal for Keynote / PowerPoint / Google Slides **Presenter View** — students see only full-screen slides while speaker notes stay private on your Mac!), or a **specific application** to Windows & Linux students, with **16:9 full-screen fit (no black bars)**, selectable resolution presets (`720p` / `1080p` / `2K` / `Retina`), and automatic hiding of the `Veyon Master` window.
- **Modern Native macOS Look & Feel** — custom Dark & Light UI themes that follow macOS system appearance automatically, plus Apple HIG squircle app icons and Retina splash screens.
- **Built-in LAN Network Scanner** — automatically discovers all Windows/Linux computers running Veyon on your local subnet and fills in hostnames and MAC addresses in one click.
- **Fast Retina HiDPI Remote View & Control** — smooth HiDPI rendering and a pinned Remote Access toolbar on macOS (`Cmd+Shift+T` to toggle auto-hide).
- **Zero-Friction Installation** — native `.pkg` installer wizard + styled drag-and-drop `.dmg`, self-contained Qt 6 bundles with zero external Homebrew dependencies, and a built-in First-Run Quick Start guide.
- **100% Protocol-Compatible with Official Veyon** — student computers simply run standard official Veyon (`4.11.x`) from [veyon.io](https://veyon.io/).

---

## Screenshots

<p align="center">
  <img src="docs/screenshots/master.png" width="880" alt="Veyon Master on macOS Dark Mode" />
  <br />
  <em>Veyon Master on macOS — classroom monitoring grid and teacher toolbar</em>
</p>

<p align="center">
  <img src="docs/screenshots/configurator.png" width="49%" alt="Veyon Configurator on macOS" />
  <img src="docs/screenshots/dmg.png" width="49%" alt="VeyonMacOS Styled DMG Installer" />
  <br />
  <em>Veyon Configurator (macOS Dark UI) &amp; styled drag-and-drop DMG installer</em>
</p>

---

## Feature Support Matrix

Focused on the **Teacher / Master workstation on macOS** managing **Windows & Linux student PCs** running official Veyon Service (`4.11.x`).

| Feature | Status | Notes |
| --- | :---: | --- |
| **Veyon Master** (Live classroom screen monitoring) | ✅ Working | Native Qt 6 + `libjpeg-turbo` VNC client, Retina HiDPI |
| **Veyon Configurator** (Classrooms, computers, keys) | ✅ Working | Config stored in `~/Library/Application Support/Veyon/Veyon.conf` |
| **Built-in LAN Network Scanner** (Auto-discover PCs) | ✅ Working | Scans local subnet for Veyon port `11100`, resolves hostname & MAC |
| **Veyon CLI** (`veyon-cli`) | ✅ Working | Installed to `/usr/local/bin/veyon-cli` by `.pkg` |
| **Key File Authentication** (RSA 4096-bit) | ✅ Working | Recommended method for macOS Master ↔ Windows/Linux Clients |
| **Remote View & Remote Control** | ✅ Working | Full mouse & keyboard control + pinned macOS toolbar |
| **Lock / Unlock Student Screens** | ✅ Working | Executed on student Windows/Linux machines |
| **Send Text Messages** | ✅ Working | Broadcast messages to selected or all students |
| **Start Programs & Open Websites** | ✅ Working | Launch apps and URLs remotely on student PCs |
| **File Transfer** (Distribute & Collect) | ✅ Working | Distribute materials and collect student assignments |
| **Take Screenshots** | ✅ Working | Saved to `~/Library/Application Support/Veyon/Screenshots` |
| **Power Control** (Wake-on-LAN, Reboot, Shutdown, Logoff) | ✅ Working | Native macOS default route detection for WoL |
| **Share Selected Student's Screen** (Student → Class) | ✅ Working | Uses DemoServer on student PC + live preview window on Mac |
| **Share Teacher's macOS Screen** (macOS → Class) | ✅ Working | Native `ScreenCaptureKit` DemoServer (Display, Window, or App + resolution presets) |
| **macOS Student Client (`veyon-service`)** | 🚧 Planned | Future milestone based on community demand |

---

## Installation (macOS)

### Option 1: Native Installer Wizard (`.pkg` — Recommended)
1. Download `Veyon-*-macos-arm64.pkg` from [GitHub Releases](https://github.com/krl76/VeyonMacOS/releases).
2. Double-click the `.pkg` *(if macOS warns about an unidentified developer, right-click → **Open**)* and follow **Continue → Install**.
3. Installs **Veyon Master.app** and **Veyon Configurator.app** into `/Applications`, symlinks `veyon-cli` to `/usr/local/bin/veyon-cli`, and clears the quarantine attribute automatically.

### Option 2: Drag-and-Drop Disk Image (`.dmg`)
1. Download `Veyon-*-macos-arm64.dmg` from [GitHub Releases](https://github.com/krl76/VeyonMacOS/releases).
2. Open the `.dmg` and drag **Veyon Master** and **Veyon Configurator** into **Applications**.
3. On first launch (unsigned community build), remove Gatekeeper quarantine once in Terminal:
   ```bash
   xattr -cr "/Applications/Veyon Master.app" "/Applications/Veyon Configurator.app"
   ```

> **macOS Permissions Note:**
> - Click **Allow** when macOS asks for **Local Network** permission so Veyon can scan and connect to classroom PCs.
> - To broadcast your Mac screen/window/presentation to students, grant **Screen & System Audio Recording** permission to **Veyon Master** in *System Settings → Privacy & Security*.

---

## Quick Setup: macOS Teacher ↔ Windows Students (Key File Authentication)

### Step 1: On the macOS Teacher Computer
1. Open **Veyon Configurator**.
2. Go to **General → Authentication** and select **Key file authentication**.
3. Go to **Authentication keys**:
   - Click **Create key pair** and give it a name (e.g. `teacher`).
   - Select the **public** key (`teacher/public`) and click **Export key** to save `teacher_public_key.pem` (to a USB drive or shared folder).
4. Go to **Locations & computers**:
   - Add a location (classroom name, e.g. `Room 101`).
   - Click **Scan network...** to automatically discover all Windows/Linux PCs running Veyon on your local subnet (hostname & MAC filled automatically), or add computers manually with `+`.
5. Click **Apply**.

### Step 2: On Each Windows (or Linux) Student Computer
1. Install official **Veyon 4.11.x** from [veyon.io/download](https://veyon.io/download/) *(uncheck Veyon Master on student PCs — only the service is required)*.
2. Open **Veyon Configurator** on the student PC:
   - Under **General → Authentication**, select **Key file authentication**.
   - Under **Authentication keys**, click **Import key** and select `teacher_public_key.pem` exported from the Mac.
   - Click **Apply** (restarts the Veyon Service).
3. Ensure the student PC firewall allows TCP port `11100` *(configured automatically by the official Windows installer)*.

### Step 3: Start Monitoring
Open **Veyon Master** on your Mac, open the **Locations & computers** panel, and check your classroom — all student screens appear immediately!

---

## FAQ

<details>
<summary><strong>Is there an official Veyon version for macOS?</strong></summary>

Upstream Veyon currently ships official builds only for Windows and Linux. **VeyonMacOS** is an independent, open-source community port (GPLv2+) that compiles Veyon natively for macOS with a dedicated macOS platform plugin and macOS UI improvements.
</details>

<details>
<summary><strong>Can I use a MacBook to monitor and control Windows classroom PCs for free?</strong></summary>

Yes! Install **VeyonMacOS** on the teacher's Mac and the official free **Veyon** client service on the Windows or Linux student PCs. Everything works locally over your LAN/Wi-Fi with zero subscription fees.
</details>

<details>
<summary><strong>Which Macs are supported?</strong></summary>

Prebuilt releases currently target **macOS 13+ on Apple Silicon (`arm64` — M1, M2, M3, M4)**. Intel (`x86_64`) Macs can build from source, and prebuilt Universal2/Intel releases may be added if there is community demand.
</details>

<details>
<summary><strong>Will development of VeyonMacOS continue?</strong></summary>

Yes! This port is maintained as a community effort and **will continue to evolve based on real user needs and demand**. Upcoming milestones (such as **macOS Demo Server** for broadcasting the teacher's Mac screen to students, **Intel/Universal2** builds, **Apple notarization**, and a **macOS student service**) are prioritized directly by community feedback, GitHub stars, and Feature Request issues.
</details>

---

## Roadmap & Ongoing Development

If you use **VeyonMacOS** in your school, university, or training lab and need additional features, please **⭐ star the repository** and open or upvote a [Feature Request](https://github.com/krl76/VeyonMacOS/issues/new/choose)!

Planned milestones driven by community demand:
- [x] **macOS Demo Server** (`ScreenCaptureKit` + bundled `libvncserver`) — broadcast teacher's Mac display, window, or application to student PCs
- [ ] **Intel (`x86_64`) / Universal2** prebuilt installers
- [ ] **macOS Student Service (`veyon-service`)** for managing macOS student labs
- [ ] **Apple Developer Code Signing & Notarization** (eliminates Gatekeeper warnings)
- [ ] Tracking future upstream **Veyon** releases

---

## Support the Project

**VeyonMacOS** is 100% free and open-source (GPLv2+). If this port saves you time or money in your classroom and you'd like to support ongoing macOS development, testing, and future features (such as macOS Demo Server or Apple Developer notarization), voluntary crypto donations are warmly appreciated:

| Network / Asset | Wallet Address |
| --- | --- |
| **USDT (TRC-20) / TRX** | `TAptNkqTNKFEdSrQs1h95PRCKcUWHnxuy2` |
| **TON / USDT (TON)** | `UQB0h_Gs3HIf4EeXoZ-GnGuSddBvXbDjEMRC2-UjHy3uSwde` |

Every star, bug report, pull request, or donation helps keep this macOS port alive and improving!

---

## Configuration & Data Paths on macOS

- **Configuration file:** `~/Library/Application Support/Veyon/Veyon.conf`
- **Authentication keys:** `~/Library/Application Support/Veyon/keys/{private,public}/`
- **Screenshots:** `~/Library/Application Support/Veyon/Screenshots/`
- **CLI tool:** `/usr/local/bin/veyon-cli` *(or `/Applications/Veyon Master.app/Contents/MacOS/veyon-cli`)*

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

### Clone and build `.app` bundles, `.pkg` & `.dmg`
```bash
git clone --recursive https://github.com/krl76/VeyonMacOS.git
cd VeyonMacOS
./packaging/macos/build-macos.sh
```

The resulting self-contained `.app` bundles, `.pkg` installer, and styled `.dmg` will be written to `dist/macos/`.

---

## Contributing & Reporting Issues

Contributions, bug reports, and feature requests are welcome in **English or Russian**! Please read [CONTRIBUTING.md](CONTRIBUTING.md) and use our [Issue Templates](https://github.com/krl76/VeyonMacOS/issues/new/choose).

## Architecture, Upstream Attribution & License

This repository is an unofficial **community macOS port** based on official **[Veyon](https://github.com/veyon/veyon)** (`v4.11.7`), adding a native macOS platform plugin ([`plugins/platform/macos`](plugins/platform/macos)), built-in LAN network discovery, modern macOS theming, and native `.pkg`/`.dmg` packaging.

- Original upstream project: **Veyon Solutions / Tobias Junghans** — [https://veyon.io/](https://veyon.io/)
- Official Veyon documentation: [https://docs.veyon.io/](https://docs.veyon.io/)

Copyright (c) 2004–2026 Tobias Junghans / Veyon Solutions.
macOS port contributions (c) 2026 VeyonMacOS Contributors.

Licensed under the **GNU General Public License v2.0 or later (GPLv2+)**. See [COPYING](COPYING) for details.
