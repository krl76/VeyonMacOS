// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "MacOsCoreFunctions.h"
#include "MacOsFilesystemFunctions.h"
#include "MacOsInputDeviceFunctions.h"
#include "MacOsNetworkFunctions.h"
#include "MacOsServiceFunctions.h"
#include "MacOsSessionFunctions.h"
#include "MacOsUserFunctions.h"
#include "PlatformPluginInterface.h"
#include "PluginInterface.h"

class MacOsPlatformPlugin : public QObject, PlatformPluginInterface, PluginInterface
{
	Q_OBJECT
	Q_PLUGIN_METADATA(IID "io.veyon.Veyon.Plugins.MacOsPlatform")
	Q_INTERFACES(PluginInterface PlatformPluginInterface)
public:
	explicit MacOsPlatformPlugin(QObject* parent = nullptr);
	~MacOsPlatformPlugin() override;

	Plugin::Uid uid() const override
	{
		return Plugin::Uid{QStringLiteral("4c7b0e82-9a3e-4d7c-9b1f-3c8e5d2a7f10")};
	}

	QVersionNumber version() const override
	{
		return QVersionNumber(1, 0);
	}

	QString name() const override
	{
		return QStringLiteral("MacOsPlatformPlugin");
	}

	QString description() const override
	{
		return tr("Plugin implementing abstract functions for the macOS platform");
	}

	QString vendor() const override
	{
		return QStringLiteral("VeyonMacOS Community");
	}

	QString copyright() const override
	{
		return QStringLiteral("VeyonMacOS Contributors");
	}

	Plugin::Flags flags() const override
	{
		return Plugin::ProvidesDefaultImplementation;
	}

	PlatformCoreFunctions& coreFunctions() override
	{
		return m_macOsCoreFunctions;
	}

	PlatformFilesystemFunctions& filesystemFunctions() override
	{
		return m_macOsFilesystemFunctions;
	}

	PlatformInputDeviceFunctions& inputDeviceFunctions() override
	{
		return m_macOsInputDeviceFunctions;
	}

	PlatformNetworkFunctions& networkFunctions() override
	{
		return m_macOsNetworkFunctions;
	}

	PlatformServiceFunctions& serviceFunctions() override
	{
		return m_macOsServiceFunctions;
	}

	PlatformSessionFunctions& sessionFunctions() override
	{
		return m_macOsSessionFunctions;
	}

	PlatformUserFunctions& userFunctions() override
	{
		return m_macOsUserFunctions;
	}

	static void abort(int signal);
	static QString formattedBacktraceString();

private:
	MacOsCoreFunctions m_macOsCoreFunctions{};
	MacOsFilesystemFunctions m_macOsFilesystemFunctions{};
	MacOsInputDeviceFunctions m_macOsInputDeviceFunctions{};
	MacOsNetworkFunctions m_macOsNetworkFunctions{};
	MacOsServiceFunctions m_macOsServiceFunctions{};
	MacOsSessionFunctions m_macOsSessionFunctions{};
	MacOsUserFunctions m_macOsUserFunctions{};
};
