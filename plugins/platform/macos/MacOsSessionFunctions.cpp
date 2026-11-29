// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QHostInfo>
#include <QProcessEnvironment>

#include "MacOsSessionFunctions.h"


PlatformSessionFunctions::SessionId MacOsSessionFunctions::currentSessionId()
{
	return DefaultSessionId;
}



PlatformSessionFunctions::SessionUptime MacOsSessionFunctions::currentSessionUptime() const
{
	return 0;
}



QString MacOsSessionFunctions::currentSessionClientAddress() const
{
	return {};
}



QString MacOsSessionFunctions::currentSessionClientName() const
{
	return {};
}



QString MacOsSessionFunctions::currentSessionHostName() const
{
	return QHostInfo::localHostName();
}



QString MacOsSessionFunctions::currentSessionType() const
{
	return QStringLiteral("aqua");
}



bool MacOsSessionFunctions::currentSessionHasUser() const
{
	return true;
}



PlatformSessionFunctions::EnvironmentVariables MacOsSessionFunctions::currentSessionEnvironmentVariables() const
{
	EnvironmentVariables vars;
	const auto env = QProcessEnvironment::systemEnvironment();
	const auto keys = env.keys();
	for (const auto& key : keys)
	{
		vars.insert(key, env.value(key));
	}
	return vars;
}



QVariant MacOsSessionFunctions::querySettingsValueInCurrentSession(const QString& key) const
{
	Q_UNUSED(key)
	return {};
}
