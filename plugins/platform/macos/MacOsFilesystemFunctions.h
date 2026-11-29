// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "PlatformFilesystemFunctions.h"

class MacOsFilesystemFunctions : public PlatformFilesystemFunctions
{
public:
	QString personalAppDataPath() const override;
	QString globalAppDataPath() const override;
	QString globalTempPath() const override;

	QString fileOwnerGroup(const QString& filePath) override;
	bool setFileOwnerGroup(const QString& filePath, const QString& ownerGroup) override;
	bool setFileOwnerGroupPermissions(const QString& filePath, QFile::Permissions permissions) override;

	bool openFileSafely(QFile* file, QFile::OpenMode openMode, QFile::Permissions permissions) override;

	PlatformCoreFunctions::ProcessId findFileLockingProcess(const QString& filePath) const override;
};
