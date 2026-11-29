// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QDir>
#include <QFileInfo>

#include "MacOsFilesystemFunctions.h"

#include <fcntl.h>
#include <grp.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>


QString MacOsFilesystemFunctions::personalAppDataPath() const
{
	return QDir::homePath() + QStringLiteral("/Library/Application Support/Veyon");
}



QString MacOsFilesystemFunctions::globalAppDataPath() const
{
	const auto systemAppDataPath = QStringLiteral("/Library/Application Support/Veyon");
	if (geteuid() == 0 || QFileInfo::exists(systemAppDataPath + QStringLiteral("/Veyon.conf")))
	{
		return systemAppDataPath;
	}

	return personalAppDataPath();
}



QString MacOsFilesystemFunctions::globalTempPath() const
{
	const auto canonicalTemp = QFileInfo(QDir::tempPath()).canonicalFilePath();
	return canonicalTemp.isEmpty() ? QDir::tempPath() : canonicalTemp;
}



QString MacOsFilesystemFunctions::fileOwnerGroup(const QString& filePath)
{
	return QFileInfo(filePath).group();
}



bool MacOsFilesystemFunctions::setFileOwnerGroup(const QString& filePath, const QString& ownerGroup)
{
	struct stat statBuffer{};
	if (stat(filePath.toUtf8().constData(), &statBuffer) != 0)
	{
		vCritical() << "failed to stat file" << filePath;
		return false;
	}

	const auto grp = getgrnam(ownerGroup.toUtf8().constData());
	if (grp == nullptr)
	{
		vCritical() << "failed to get gid for" << ownerGroup;
		return false;
	}

	const auto gid = grp->gr_gid;

	if (chown(filePath.toUtf8().constData(), statBuffer.st_uid, gid) != 0)
	{
		vCritical() << "failed to change owner group of file" << filePath;
		return false;
	}

	return true;
}



bool MacOsFilesystemFunctions::setFileOwnerGroupPermissions(const QString& filePath, QFile::Permissions permissions)
{
	return QFile(filePath).setPermissions(permissions);
}



bool MacOsFilesystemFunctions::openFileSafely(QFile* file, QIODevice::OpenMode openMode, QFile::Permissions permissions)
{
	if (file == nullptr)
	{
		return false;
	}

	int flags = O_NOFOLLOW | O_CLOEXEC;
	if ((openMode & QFile::ReadWrite) == QFile::ReadWrite)
	{
		flags |= O_RDWR;
		if (permissions)
		{
			flags |= O_CREAT;
		}
	}
	else if (openMode & QFile::WriteOnly)
	{
		flags |= O_WRONLY;
		if (permissions)
		{
			flags |= O_CREAT;
		}
	}
	else if (openMode & QFile::ReadOnly)
	{
		flags |= O_RDONLY;
	}

	if (openMode & QFile::Append)
	{
		flags |= O_APPEND;
	}

	int fileMode =
		(permissions.testFlag(QFile::ReadOwner) || permissions.testFlag(QFile::ReadUser) ? S_IRUSR : 0) |
		(permissions.testFlag(QFile::WriteOwner) || permissions.testFlag(QFile::WriteUser) ? S_IWUSR : 0) |
		(permissions.testFlag(QFile::ExeOwner) || permissions.testFlag(QFile::ExeUser) ? S_IXUSR : 0) |
		(permissions.testFlag(QFile::ReadGroup) ? S_IRGRP : 0) |
		(permissions.testFlag(QFile::WriteGroup) ? S_IWGRP : 0) |
		(permissions.testFlag(QFile::ExeGroup) ? S_IXGRP : 0) |
		(permissions.testFlag(QFile::ReadOther) ? S_IROTH : 0) |
		(permissions.testFlag(QFile::WriteOther) ? S_IWOTH : 0) |
		(permissions.testFlag(QFile::ExeOther) ? S_IXOTH : 0);

	int fd = open(file->fileName().toUtf8().constData(), flags, fileMode);
	if (fd == -1)
	{
		return false;
	}

	struct stat s{};
	if (fstat(fd, &s) != 0)
	{
		close(fd);
		return false;
	}

	if (s.st_uid != getuid() || S_ISREG(s.st_mode) == 0)
	{
		close(fd);
		return false;
	}

	if (openMode & QFile::Truncate)
	{
		if (ftruncate(fd, 0) != 0)
		{
			close(fd);
			return false;
		}
	}

	if (fileMode)
	{
		(void)fchmod(fd, fileMode);
	}

	if (file->open(fd, openMode, QFileDevice::AutoCloseHandle) == false)
	{
		close(fd);
		return false;
	}

	return true;
}



PlatformCoreFunctions::ProcessId MacOsFilesystemFunctions::findFileLockingProcess(const QString& filePath) const
{
	Q_UNUSED(filePath)
	return PlatformCoreFunctions::InvalidProcessId;
}
