// SPDX-FileCopyrightText: 2026 Veyon Community
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QUrl>

#include "RemoteFileSystemProtocol.h"
#include "RemoteFileSystemWorker.h"
#include "VeyonWorkerInterface.h"

#ifdef Q_OS_UNIX
#include <cerrno>
#include <dirent.h>
#endif

RemoteFileSystemWorker::RemoteFileSystemWorker(QObject* parent) :
	QObject(parent),
	m_inactivityTimer(this)
{
	m_inactivityTimer.setSingleShot(true);
	m_inactivityTimer.setInterval(InactivityTimeoutMs);
	connect(&m_inactivityTimer, &QTimer::timeout, qApp, &QCoreApplication::quit);
}



bool RemoteFileSystemWorker::handleFeatureMessage(VeyonWorkerInterface& worker, const FeatureMessage& message)
{
	m_inactivityTimer.start();

	switch (message.command<RemoteFileSystem::Command>())
	{
	case RemoteFileSystem::Command::GetStandardPaths:
		handleGetStandardPaths(worker, message);
		return true;
	case RemoteFileSystem::Command::ListDirectory:
		handleListDirectory(worker, message);
		return true;
	case RemoteFileSystem::Command::CreateDirectory:
		handleCreateDirectory(worker, message);
		return true;
	case RemoteFileSystem::Command::RenameEntry:
		handleRenameEntry(worker, message);
		return true;
	case RemoteFileSystem::Command::DeleteEntries:
		handleDeleteEntries(worker, message);
		return true;
	case RemoteFileSystem::Command::OpenEntry:
		handleOpenEntry(worker, message);
		return true;
	case RemoteFileSystem::Command::StopWorker:
		QCoreApplication::quit();
		return true;
	}

	return false;
}



QString RemoteFileSystemWorker::resolvePath(const QString& path)
{
	QString trimmed = path.trimmed();
	if (trimmed == RemoteFileSystem::virtualDrivesPath())
	{
		return trimmed;
	}
	trimmed.replace(QLatin1Char('\\'), QLatin1Char('/'));
	if (trimmed.isEmpty() || trimmed == QLatin1String("~"))
	{
		return QDir::fromNativeSeparators(QDir::homePath());
	}
	if (trimmed.startsWith(QLatin1String("~/")))
	{
		return QDir::cleanPath(QDir::fromNativeSeparators(QDir::homePath()) + trimmed.mid(1));
	}
	if (trimmed.size() == 2 && trimmed.at(1) == QLatin1Char(':'))
	{
		return trimmed + QLatin1Char('/');
	}
	if (QDir::isAbsolutePath(trimmed))
	{
		return QDir::cleanPath(trimmed);
	}
	return QDir::cleanPath(QDir::fromNativeSeparators(QDir::homePath()) + QLatin1Char('/') + trimmed);
}



bool RemoteFileSystemWorker::hasControlCharacters(const QString& value)
{
	for (const auto ch : value)
	{
		if (ch.unicode() < 0x20 || ch.unicode() == 0x7f)
		{
			return true;
		}
	}
	return false;
}



void RemoteFileSystemWorker::handleGetStandardPaths(VeyonWorkerInterface& worker, const FeatureMessage& message)
{
	RemoteFileSystem::StandardPaths paths;
	paths.home = QDir::fromNativeSeparators(QDir::homePath());
	paths.desktop = QDir::fromNativeSeparators(QStandardPaths::writableLocation(QStandardPaths::DesktopLocation));
	paths.documents = QDir::fromNativeSeparators(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
	paths.downloads = QDir::fromNativeSeparators(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
#ifdef Q_OS_MACOS
	paths.isWindows = false;
	paths.applications = QStringLiteral("/Applications");
	paths.root = QDir::rootPath();
	paths.drives = {paths.root};
#elif defined(Q_OS_WIN)
	paths.isWindows = true;
	paths.applications = QDir::fromNativeSeparators(qEnvironmentVariable("ProgramFiles", QStringLiteral("C:/Program Files")));
	const auto pf86 = QDir::fromNativeSeparators(qEnvironmentVariable("ProgramFiles(x86)"));
	if (pf86.isEmpty() == false && pf86.compare(paths.applications, Qt::CaseInsensitive) != 0 && QFileInfo::exists(pf86))
	{
		paths.applicationsX86 = pf86;
	}
	paths.root = RemoteFileSystem::virtualDrivesPath();
	for (const auto& drive : QDir::drives())
	{
		paths.drives.append(QDir::fromNativeSeparators(drive.absoluteFilePath()));
	}
#else
	paths.isWindows = false;
	paths.applications = QStringLiteral("/usr/share/applications");
	paths.root = QDir::rootPath();
	paths.drives = {paths.root};
#endif
	paths.user = qEnvironmentVariable("USER");
	if (paths.user.isEmpty())
	{
		paths.user = qEnvironmentVariable("USERNAME");
	}
	paths.separator = QString(QDir::separator());

	FeatureMessage reply(RemoteFileSystem::featureUid(), RemoteFileSystem::Command::GetStandardPaths);
	reply.addArgument(RemoteFileSystem::Argument::RequestId, message.argument(RemoteFileSystem::Argument::RequestId));
	reply.addArgument(RemoteFileSystem::Argument::StandardPaths, paths.toVariantMap());
	reply.addArgument(RemoteFileSystem::Argument::Success, true);
	reply.addArgument(RemoteFileSystem::Argument::ErrorCode, int(RemoteFileSystem::ErrorCode::None));

	worker.sendFeatureMessageReply(reply);
}



void RemoteFileSystemWorker::handleListDirectory(VeyonWorkerInterface& worker, const FeatureMessage& message)
{
	const auto requestId = message.argument(RemoteFileSystem::Argument::RequestId);
	const auto rawPath = message.argument(RemoteFileSystem::Argument::Path).toString();
	const auto includeHidden = message.argument(RemoteFileSystem::Argument::IncludeHidden).toBool();

	FeatureMessage reply(RemoteFileSystem::featureUid(), RemoteFileSystem::Command::ListDirectory);
	reply.addArgument(RemoteFileSystem::Argument::RequestId, requestId);

	if (hasControlCharacters(rawPath))
	{
		reply.addArgument(RemoteFileSystem::Argument::Path, rawPath);
		reply.addArgument(RemoteFileSystem::Argument::Success, false);
		reply.addArgument(RemoteFileSystem::Argument::ErrorCode, int(RemoteFileSystem::ErrorCode::InvalidPath));
		reply.addArgument(RemoteFileSystem::Argument::Error, tr("Invalid path."));
		worker.sendFeatureMessageReply(reply);
		return;
	}

	const auto resolvedPath = resolvePath(rawPath);
	reply.addArgument(RemoteFileSystem::Argument::Path, resolvedPath);

	if (resolvedPath == RemoteFileSystem::virtualDrivesPath())
	{
		QVariantList entries;
		for (const auto& drive : QDir::drives())
		{
			RemoteFileSystem::Entry entry;
			const QString drivePath = QDir::fromNativeSeparators(drive.absoluteFilePath());
			entry.name = drivePath.endsWith(QLatin1Char('/')) && drivePath.size() > 1 ? drivePath.left(drivePath.size() - 1) : drivePath;
			entry.path = drivePath;
			entry.isDir = true;
			entry.readable = drive.isReadable();
			entries.append(entry.toVariantMap());
		}
		reply.addArgument(RemoteFileSystem::Argument::Entries, entries);
		reply.addArgument(RemoteFileSystem::Argument::Success, true);
		reply.addArgument(RemoteFileSystem::Argument::ErrorCode, int(RemoteFileSystem::ErrorCode::None));
		worker.sendFeatureMessageReply(reply);
		return;
	}

	const QFileInfo dirInfo(resolvedPath);
	if (dirInfo.exists() == false || dirInfo.isDir() == false)
	{
		reply.addArgument(RemoteFileSystem::Argument::Success, false);
		reply.addArgument(RemoteFileSystem::Argument::ErrorCode, int(RemoteFileSystem::ErrorCode::NotFound));
		reply.addArgument(RemoteFileSystem::Argument::Error, tr("Directory does not exist: %1").arg(resolvedPath));
		worker.sendFeatureMessageReply(reply);
		return;
	}

#ifdef Q_OS_UNIX
	// Explicitly probe with opendir() so macOS TCC / EPERM / EACCES is clearly distinguished from an empty folder
	const QByteArray nativePath = QFile::encodeName(resolvedPath);
	DIR* d = opendir(nativePath.constData());
	if (d == nullptr)
	{
		const int err = errno;
		const bool permDenied = (err == EACCES || err == EPERM);
		reply.addArgument(RemoteFileSystem::Argument::Success, false);
		reply.addArgument(RemoteFileSystem::Argument::ErrorCode,
						  int(permDenied ? RemoteFileSystem::ErrorCode::PermissionDenied
										 : RemoteFileSystem::ErrorCode::OperationFailed));
		reply.addArgument(RemoteFileSystem::Argument::Error,
						  permDenied
							  ? tr("Access denied to %1. On macOS, grant Full Disk Access or folder permissions to Veyon in System Settings → Privacy & Security.").arg(resolvedPath)
							  : tr("Cannot open directory %1: %2").arg(resolvedPath, QString::fromLocal8Bit(strerror(err))));
		worker.sendFeatureMessageReply(reply);
		return;
	}
	closedir(d);
#endif

	QDir dir(resolvedPath);
	QDir::Filters filters = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::System;
	if (includeHidden)
	{
		filters |= QDir::Hidden;
	}

	const auto infoList = dir.entryInfoList(filters, QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);

	QVariantList entries;
	entries.reserve(infoList.size());

	for (const auto& fi : infoList)
	{
		RemoteFileSystem::Entry entry;
		entry.name = fi.fileName();
		entry.path = fi.filePath();
		entry.isDir = fi.isDir();
		entry.isSymlink = fi.isSymLink();
		entry.readable = fi.isReadable();
		entry.size = fi.isDir() ? 0 : fi.size();
		entry.modifiedSecs = fi.lastModified().toSecsSinceEpoch();

#ifdef Q_OS_MACOS
		entry.isAppBundle = fi.isBundle() || (fi.isDir() && fi.fileName().endsWith(QStringLiteral(".app"), Qt::CaseInsensitive));
#else
		entry.isAppBundle = false;
#endif

		entries.append(entry.toVariantMap());
	}

	reply.addArgument(RemoteFileSystem::Argument::Entries, entries);
	reply.addArgument(RemoteFileSystem::Argument::Success, true);
	reply.addArgument(RemoteFileSystem::Argument::ErrorCode, int(RemoteFileSystem::ErrorCode::None));

	worker.sendFeatureMessageReply(reply);
}



void RemoteFileSystemWorker::handleCreateDirectory(VeyonWorkerInterface& worker, const FeatureMessage& message)
{
	const auto requestId = message.argument(RemoteFileSystem::Argument::RequestId);
	const auto parentPath = resolvePath(message.argument(RemoteFileSystem::Argument::Path).toString());
	const auto folderName = message.argument(RemoteFileSystem::Argument::Name).toString().trimmed();

	FeatureMessage reply(RemoteFileSystem::featureUid(), RemoteFileSystem::Command::CreateDirectory);
	reply.addArgument(RemoteFileSystem::Argument::RequestId, requestId);

	if (folderName.isEmpty() || folderName == QLatin1String(".") || folderName == QLatin1String("..") ||
		folderName.contains(QLatin1Char('/')) || folderName.contains(QLatin1Char('\\')) ||
		hasControlCharacters(parentPath) || hasControlCharacters(folderName))
	{
		reply.addArgument(RemoteFileSystem::Argument::Success, false);
		reply.addArgument(RemoteFileSystem::Argument::ErrorCode, int(RemoteFileSystem::ErrorCode::InvalidPath));
		reply.addArgument(RemoteFileSystem::Argument::Error, tr("Invalid folder name."));
		worker.sendFeatureMessageReply(reply);
		return;
	}

	const QString fullPath = QDir::cleanPath(parentPath + QLatin1Char('/') + folderName);
	reply.addArgument(RemoteFileSystem::Argument::Path, fullPath);

	if (QFileInfo::exists(fullPath))
	{
		reply.addArgument(RemoteFileSystem::Argument::Success, false);
		reply.addArgument(RemoteFileSystem::Argument::ErrorCode, int(RemoteFileSystem::ErrorCode::AlreadyExists));
		reply.addArgument(RemoteFileSystem::Argument::Error, tr("A file or folder named \"%1\" already exists.").arg(folderName));
		worker.sendFeatureMessageReply(reply);
		return;
	}

	if (QDir(parentPath).mkdir(folderName))
	{
		reply.addArgument(RemoteFileSystem::Argument::Success, true);
		reply.addArgument(RemoteFileSystem::Argument::ErrorCode, int(RemoteFileSystem::ErrorCode::None));
	}
	else
	{
		reply.addArgument(RemoteFileSystem::Argument::Success, false);
		reply.addArgument(RemoteFileSystem::Argument::ErrorCode, int(RemoteFileSystem::ErrorCode::OperationFailed));
		reply.addArgument(RemoteFileSystem::Argument::Error, tr("Could not create folder \"%1\".").arg(folderName));
	}

	worker.sendFeatureMessageReply(reply);
}



void RemoteFileSystemWorker::handleRenameEntry(VeyonWorkerInterface& worker, const FeatureMessage& message)
{
	const auto requestId = message.argument(RemoteFileSystem::Argument::RequestId);
	const auto oldPath = resolvePath(message.argument(RemoteFileSystem::Argument::Path).toString());
	const auto newPath = resolvePath(message.argument(RemoteFileSystem::Argument::NewPath).toString());

	FeatureMessage reply(RemoteFileSystem::featureUid(), RemoteFileSystem::Command::RenameEntry);
	reply.addArgument(RemoteFileSystem::Argument::RequestId, requestId);
	reply.addArgument(RemoteFileSystem::Argument::Path, oldPath);
	reply.addArgument(RemoteFileSystem::Argument::NewPath, newPath);

	if (hasControlCharacters(oldPath) || hasControlCharacters(newPath) || oldPath.isEmpty() || newPath.isEmpty())
	{
		reply.addArgument(RemoteFileSystem::Argument::Success, false);
		reply.addArgument(RemoteFileSystem::Argument::ErrorCode, int(RemoteFileSystem::ErrorCode::InvalidPath));
		reply.addArgument(RemoteFileSystem::Argument::Error, tr("Invalid path."));
		worker.sendFeatureMessageReply(reply);
		return;
	}

	if (QFileInfo::exists(oldPath) == false)
	{
		reply.addArgument(RemoteFileSystem::Argument::Success, false);
		reply.addArgument(RemoteFileSystem::Argument::ErrorCode, int(RemoteFileSystem::ErrorCode::NotFound));
		reply.addArgument(RemoteFileSystem::Argument::Error, tr("Source item does not exist."));
		worker.sendFeatureMessageReply(reply);
		return;
	}

	if (QFileInfo::exists(newPath))
	{
		reply.addArgument(RemoteFileSystem::Argument::Success, false);
		reply.addArgument(RemoteFileSystem::Argument::ErrorCode, int(RemoteFileSystem::ErrorCode::AlreadyExists));
		reply.addArgument(RemoteFileSystem::Argument::Error, tr("Target \"%1\" already exists.").arg(QFileInfo(newPath).fileName()));
		worker.sendFeatureMessageReply(reply);
		return;
	}

	if (QFile::rename(oldPath, newPath))
	{
		reply.addArgument(RemoteFileSystem::Argument::Success, true);
		reply.addArgument(RemoteFileSystem::Argument::ErrorCode, int(RemoteFileSystem::ErrorCode::None));
	}
	else
	{
		reply.addArgument(RemoteFileSystem::Argument::Success, false);
		reply.addArgument(RemoteFileSystem::Argument::ErrorCode, int(RemoteFileSystem::ErrorCode::OperationFailed));
		reply.addArgument(RemoteFileSystem::Argument::Error, tr("Could not rename or move \"%1\".").arg(QFileInfo(oldPath).fileName()));
	}

	worker.sendFeatureMessageReply(reply);
}



void RemoteFileSystemWorker::handleDeleteEntries(VeyonWorkerInterface& worker, const FeatureMessage& message)
{
	const auto requestId = message.argument(RemoteFileSystem::Argument::RequestId);
	const auto rawPaths = message.argument(RemoteFileSystem::Argument::Paths).toStringList();

	FeatureMessage reply(RemoteFileSystem::featureUid(), RemoteFileSystem::Command::DeleteEntries);
	reply.addArgument(RemoteFileSystem::Argument::RequestId, requestId);

	QStringList failed;
	for (const auto& rawPath : rawPaths)
	{
		if (hasControlCharacters(rawPath))
		{
			failed.append(rawPath);
			continue;
		}
		const auto resolved = resolvePath(rawPath);
		const bool isDriveRoot = (resolved.size() == 3 && resolved.at(1) == QLatin1Char(':') && resolved.at(2) == QLatin1Char('/'));
		if (resolved == QDir::rootPath() || resolved == QDir::fromNativeSeparators(QDir::homePath()) || isDriveRoot)
		{
			failed.append(resolved);
			continue;
		}

		QString trashPath;
		if (QFile::moveToTrash(resolved, &trashPath) == false)
		{
			failed.append(QFileInfo(resolved).fileName());
		}
	}

	if (failed.isEmpty())
	{
		reply.addArgument(RemoteFileSystem::Argument::Success, true);
		reply.addArgument(RemoteFileSystem::Argument::ErrorCode, int(RemoteFileSystem::ErrorCode::None));
	}
	else
	{
		reply.addArgument(RemoteFileSystem::Argument::Success, false);
		reply.addArgument(RemoteFileSystem::Argument::ErrorCode, int(RemoteFileSystem::ErrorCode::OperationFailed));
		reply.addArgument(RemoteFileSystem::Argument::Error,
						  tr("Could not move to Trash: %1").arg(failed.join(QStringLiteral(", "))));
	}

	worker.sendFeatureMessageReply(reply);
}



void RemoteFileSystemWorker::handleOpenEntry(VeyonWorkerInterface& worker, const FeatureMessage& message)
{
	const auto requestId = message.argument(RemoteFileSystem::Argument::RequestId);
	const auto resolved = resolvePath(message.argument(RemoteFileSystem::Argument::Path).toString());
	const auto reveal = message.argument(RemoteFileSystem::Argument::RevealInFileManager).toBool();

	FeatureMessage reply(RemoteFileSystem::featureUid(), RemoteFileSystem::Command::OpenEntry);
	reply.addArgument(RemoteFileSystem::Argument::RequestId, requestId);
	reply.addArgument(RemoteFileSystem::Argument::Path, resolved);

	bool ok = false;
	if (QFileInfo::exists(resolved))
	{
#ifdef Q_OS_MACOS
		if (reveal)
		{
			ok = QProcess::startDetached(QStringLiteral("/usr/bin/open"), {QStringLiteral("-R"), resolved});
		}
		else
		{
			ok = QProcess::startDetached(QStringLiteral("/usr/bin/open"), {resolved});
		}
#elif defined(Q_OS_WIN)
		if (reveal)
		{
			ok = QProcess::startDetached(QStringLiteral("explorer.exe"),
										 {QStringLiteral("/select,") + QDir::toNativeSeparators(resolved)});
		}
		else
		{
			ok = QDesktopServices::openUrl(QUrl::fromLocalFile(resolved));
		}
#else
		if (reveal)
		{
			ok = QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(resolved).absolutePath()));
		}
		else
		{
			ok = QDesktopServices::openUrl(QUrl::fromLocalFile(resolved));
		}
#endif
	}

	reply.addArgument(RemoteFileSystem::Argument::Success, ok);
	reply.addArgument(RemoteFileSystem::Argument::ErrorCode,
					  int(ok ? RemoteFileSystem::ErrorCode::None : RemoteFileSystem::ErrorCode::OperationFailed));
	if (ok == false)
	{
		reply.addArgument(RemoteFileSystem::Argument::Error, tr("Could not open \"%1\".").arg(resolved));
	}

	worker.sendFeatureMessageReply(reply);
}
