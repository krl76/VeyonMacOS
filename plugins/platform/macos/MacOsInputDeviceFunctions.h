// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "PlatformInputDeviceFunctions.h"

class MacOsInputDeviceFunctions : public PlatformInputDeviceFunctions
{
public:
	void enableInputDevices() override;
	void disableInputDevices() override;

	KeyboardShortcutTrapper* createKeyboardShortcutTrapper(QObject* parent) override;
};
