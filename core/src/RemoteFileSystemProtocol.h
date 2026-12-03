// SPDX-FileCopyrightText: 2026 Veyon Community
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QDateTime>
#include <QMetaType>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include "Feature.h"

namespace RemoteFileSystem
{

inline Feature::Uid featureUid()
{
	return Feature::Uid{QStringLiteral("7c9e6679-7425-40de-944b-e07fc1f90ae7")};
}

enum class Command
{
	GetStandardPaths,
	ListDirectory,
	CreateDirectory,
	RenameEntry,
	DeleteEntries,
	OpenEntry,
	StopWorker,
};

enum class Argument
{
	RequestId,
	Path,
	Name,
	NewPath,
	Paths,
	Entries,
	StandardPaths,
	Success,
	Error,
	ErrorCode,
	RevealInFileManager,
	IncludeHidden,
};

enum class ErrorCode
{
	None = 0,
	NotFound = 1,
	PermissionDenied = 2,
	AlreadyExists = 3,
	InvalidPath = 4,
	OperationFailed = 5,
};

struct Entry
{
	QString name;
	QString path;
	bool isDir = false;
	bool isAppBundle = false;
	bool isSymlink = false;
	bool readable = true;
	qint64 size = 0;
	qint64 modifiedSecs = 0;

	QVariantMap toVariantMap() const
	{
		return {
			{QStringLiteral("name"), name},
			{QStringLiteral("path"), path},
			{QStringLiteral("isDir"), isDir},
			{QStringLiteral("isAppBundle"), isAppBundle},
			{QStringLiteral("isSymlink"), isSymlink},
			{QStringLiteral("readable"), readable},
			{QStringLiteral("size"), size},
			{QStringLiteral("modifiedSecs"), modifiedSecs},
		};
	}

	static Entry fromVariantMap(const QVariantMap& map)
	{
		Entry entry;
		entry.name = map.value(QStringLiteral("name")).toString();
		entry.path = map.value(QStringLiteral("path")).toString();
		entry.isDir = map.value(QStringLiteral("isDir")).toBool();
		entry.isAppBundle = map.value(QStringLiteral("isAppBundle")).toBool();
		entry.isSymlink = map.value(QStringLiteral("isSymlink")).toBool();
		entry.readable = map.value(QStringLiteral("readable"), true).toBool();
		entry.size = map.value(QStringLiteral("size")).toLongLong();
		entry.modifiedSecs = map.value(QStringLiteral("modifiedSecs")).toLongLong();
		return entry;
	}

	bool isNavigableFolder() const
	{
		return isDir && !isAppBundle;
	}
};

inline QString virtualDrivesPath()
{
	return QStringLiteral("__DRIVES__");
}

struct StandardPaths
{
	QString home;
	QString desktop;
	QString documents;
	QString downloads;
	QString applications;
	QString applicationsX86;
	QString root;
	QStringList drives;
	QString user;
	QString separator;
	bool isWindows = false;

	QVariantMap toVariantMap() const
	{
		return {
			{QStringLiteral("home"), home},
			{QStringLiteral("desktop"), desktop},
			{QStringLiteral("documents"), documents},
			{QStringLiteral("downloads"), downloads},
			{QStringLiteral("applications"), applications},
			{QStringLiteral("applicationsX86"), applicationsX86},
			{QStringLiteral("root"), root},
			{QStringLiteral("drives"), drives},
			{QStringLiteral("user"), user},
			{QStringLiteral("separator"), separator},
			{QStringLiteral("isWindows"), isWindows},
		};
	}

	static StandardPaths fromVariantMap(const QVariantMap& map)
	{
		StandardPaths p;
		p.home = map.value(QStringLiteral("home")).toString();
		p.desktop = map.value(QStringLiteral("desktop")).toString();
		p.documents = map.value(QStringLiteral("documents")).toString();
		p.downloads = map.value(QStringLiteral("downloads")).toString();
		p.applications = map.value(QStringLiteral("applications")).toString();
		p.applicationsX86 = map.value(QStringLiteral("applicationsX86")).toString();
		p.root = map.value(QStringLiteral("root"), QStringLiteral("/")).toString();
		p.drives = map.value(QStringLiteral("drives")).toStringList();
		p.user = map.value(QStringLiteral("user")).toString();
		p.separator = map.value(QStringLiteral("separator"), QStringLiteral("/")).toString();
		p.isWindows = map.value(QStringLiteral("isWindows"), false).toBool();
		return p;
	}
};

} // namespace RemoteFileSystem

Q_DECLARE_METATYPE(RemoteFileSystem::Entry)
Q_DECLARE_METATYPE(RemoteFileSystem::StandardPaths)
