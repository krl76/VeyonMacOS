// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "MacOsInputDeviceFunctions.h"
#include "MacOsKeyboardShortcutTrapper.h"


void MacOsInputDeviceFunctions::enableInputDevices()
{
}



void MacOsInputDeviceFunctions::disableInputDevices()
{
}



KeyboardShortcutTrapper* MacOsInputDeviceFunctions::createKeyboardShortcutTrapper(QObject* parent)
{
	return new MacOsKeyboardShortcutTrapper(parent);
}
