// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "MacOsServiceFunctions.h"


QString MacOsServiceFunctions::veyonServiceName() const
{
	return QStringLiteral("io.veyon.service");
}



bool MacOsServiceFunctions::isRegistered(const QString& name)
{
	Q_UNUSED(name)
	return false;
}



bool MacOsServiceFunctions::isRunning(const QString& name)
{
	Q_UNUSED(name)
	return false;
}



bool MacOsServiceFunctions::start(const QString& name)
{
	Q_UNUSED(name)
	vWarning() << "Veyon Service is not implemented on macOS yet";
	return false;
}



bool MacOsServiceFunctions::stop(const QString& name)
{
	Q_UNUSED(name)
	return false;
}



bool MacOsServiceFunctions::install(const QString& name, const QString& filePath,
									StartMode startMode, const QString& displayName)
{
	Q_UNUSED(name)
	Q_UNUSED(filePath)
	Q_UNUSED(startMode)
	Q_UNUSED(displayName)
	return false;
}



bool MacOsServiceFunctions::uninstall(const QString& name)
{
	Q_UNUSED(name)
	return false;
}



bool MacOsServiceFunctions::setStartMode(const QString& name, StartMode startMode)
{
	Q_UNUSED(name)
	Q_UNUSED(startMode)
	// No local Veyon Service is installed on macOS Master builds; treat autostart
	// updates during Configurator "Apply" as a clean no-op.
	return true;
}



bool MacOsServiceFunctions::runAsService(const QString& name, const ServiceEntryPoint& serviceEntryPoint)
{
	Q_UNUSED(name)
	Q_UNUSED(serviceEntryPoint)
	return false;
}



void MacOsServiceFunctions::manageServerInstances()
{
}
