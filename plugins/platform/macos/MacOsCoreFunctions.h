// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "PlatformCoreFunctions.h"

class MacOsCoreFunctions : public PlatformCoreFunctions
{
public:
	MacOsCoreFunctions() = default;

	bool applyConfiguration() override;

	bool prepareSessionBusAccess() override;

	void initNativeLoggingSystem(const QString& appName) override;
	void writeToNativeLoggingSystem(const QString& message, Logger::LogLevel loglevel) override;

	StandardInputReader* createStandardInputReader(QObject* parent) override;

	void reboot() override;
	void powerDown(bool installUpdates) override;

	void raiseWindow(QWidget* widget, bool stayOnTop) override;

	void disableScreenSaver() override;
	void restoreScreenSaverSettings() override;

	void setSystemUiState(bool enabled) override;

	QString activeDesktopName() override;

	bool isRunningAsAdmin() const override;
	bool runProgramAsAdmin(const QString& program, const QStringList& parameters) override;

	bool runProgramAsUser(const QString& program,
						  const QStringList& parameters,
						  const QString& username,
						  const QString& desktop,
						  const QByteArray& stdInData = {}) override;

	QString genericUrlHandler() const override;

	QString queryDisplayDeviceName(const QScreen& screen) const override;

	QString getApplicationName(ProcessId processId) const override;
};
