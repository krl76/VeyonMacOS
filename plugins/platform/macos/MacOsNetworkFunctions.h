// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "PlatformNetworkFunctions.h"

class MacOsNetworkFunctions : public PlatformNetworkFunctions
{
public:
	PingResult ping(const QString& hostAddress) override;
	bool configureFirewallException(const QString& applicationPath, const QString& description, bool enabled) override;

	bool configureSocketKeepalive(Socket socket, bool enabled, int idleTime, int interval, int probes) override;

	QNetworkInterface defaultRouteNetworkInterface() override;
	int networkInterfaceSpeedInMBitPerSecond(const QNetworkInterface& networkInterface) override;
};
