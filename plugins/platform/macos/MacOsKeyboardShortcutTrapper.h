// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "KeyboardShortcutTrapper.h"

class MacOsKeyboardShortcutTrapper : public KeyboardShortcutTrapper
{
	Q_OBJECT
public:
	explicit MacOsKeyboardShortcutTrapper(QObject* parent = nullptr) :
		KeyboardShortcutTrapper(parent)
	{
	}

	~MacOsKeyboardShortcutTrapper() override = default;

	void setEnabled(bool on) override
	{
		Q_UNUSED(on)
	}
};
