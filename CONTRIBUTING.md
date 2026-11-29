# Contributing to VeyonMacOS

Thank you for your interest in **VeyonMacOS** — the community macOS port of [Veyon](https://veyon.io/)!

*(Contributions, issues, and discussions are welcome in both **English** and **Russian**.)*

## How to Report Issues

1. **Check existing issues** first to avoid duplicates.
2. **Use the issue templates** ([Bug Report](.github/ISSUE_TEMPLATE/bug_report.yml) or [Feature Request](.github/ISSUE_TEMPLATE/feature_request.yml)).
3. Always include:
   - Your **VeyonMacOS version** (e.g. `v4.11.6-macos.1`)
   - Your **macOS version & architecture** (e.g. macOS 15.6, Apple Silicon `arm64`)
   - **Student PC OS & official Veyon version** (e.g. Windows 11, Veyon 4.11.6)
   - Clear **steps to reproduce** and screenshots/terminal output when possible.
4. For issues that occur strictly on Windows/Linux student PCs or in upstream Veyon core, please report them upstream at [veyon/veyon](https://github.com/veyon/veyon/issues).

## Feature Priorities & Roadmap

Development of this community port continues based on real-world classroom demand and community feedback. If you need a specific milestone (for example: **macOS Demo Server** via ScreenCaptureKit, **Intel `x86_64` / Universal2** builds, or **macOS student client service**), please open or upvote a **Feature Request** issue!

## Submitting Pull Requests

1. Fork the repository and create a feature branch from `main`.
2. Build and test locally on macOS:
   ```bash
   brew install cmake ninja pkgconf qtbase qt5compat qttools qtsvg qthttpserver qca libpng jpeg-turbo lzo openldap cyrus-sasl
   ./packaging/macos/build-macos.sh
   ```
3. Keep changes focused and preserve upstream compatibility so rebasing/merging newer upstream `veyon/veyon` releases remains clean.
4. Do not commit generated build artifacts (`build/`, `dist/`) or unintended translation churn (`translations/*.ts`).
5. All contributions are licensed under **GPLv2+** (see [COPYING](COPYING)).
