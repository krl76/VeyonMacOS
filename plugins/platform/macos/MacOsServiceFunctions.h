// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "PlatformServiceFunctions.h"

class MacOsServiceFunctions : public PlatformServiceFunctions
{
public:
	QString veyonServiceName() const override;

	bool isRegistered(const QString& name) override;
	bool isRunning(const QString& name) override;
	bool start(const QString& name) override;
	bool stop(const QString& name) override;
	bool install(const QString& name, const QString& filePath,
				 StartMode startMode, const QString& displayName) override;
	bool uninstall(const QString& name) override;
	bool setStartMode(const QString& name, StartMode startMode) override;
	bool runAsService(const QString& name, const ServiceEntryPoint& serviceEntryPoint) override;
	void manageServerInstances() override;
};
