// SPDX-FileCopyrightText: 2026 Veyon Community
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QTimer>
#include <QUuid>

#include "ComputerControlInterface.h"
#include "FeatureMessage.h"
#include "RemoteFileSystemProtocol.h"

class VEYON_CORE_EXPORT RemoteFileSystemClient : public QObject
{
	Q_OBJECT
public:
	explicit RemoteFileSystemClient(ComputerControlInterface::Pointer cci = {}, QObject* parent = nullptr);
	~RemoteFileSystemClient() override;

	void setComputerControlInterface(ComputerControlInterface::Pointer cci);
	ComputerControlInterface::Pointer computerControlInterface() const
	{
		return m_cci;
	}

	QUuid requestStandardPaths();
	QUuid requestListDirectory(const QString& path, bool includeHidden = false);
	QUuid requestCreateDirectory(const QString& parentPath, const QString& folderName);
	QUuid requestRenameEntry(const QString& oldPath, const QString& newPath);
	QUuid requestDeleteEntries(const QStringList& paths);
	QUuid requestOpenEntry(const QString& path, bool revealInFileManager = false);
	void stopRemoteWorker();

	static bool dispatchFeatureMessage(ComputerControlInterface::Pointer cci, const FeatureMessage& message);

	static QString normalizePathRelativeToHome(const QString& remotePath,
											   const RemoteFileSystem::StandardPaths& stdPaths);
	static QString parentPath(const QString& remotePath,
							  const RemoteFileSystem::StandardPaths& stdPaths);
	static QString joinPath(const QString& dirPath, const QString& name);
	static QString fileName(const QString& remotePath);
	static QList<QPair<QString, QString>> breadcrumbSegments(const QString& remotePath,
															 const RemoteFileSystem::StandardPaths& stdPaths);

Q_SIGNALS:
	void standardPathsReceived(QUuid requestId, const RemoteFileSystem::StandardPaths& paths);
	void directoryListed(QUuid requestId, const QString& path, const QList<RemoteFileSystem::Entry>& entries);
	void directoryListFailed(QUuid requestId, const QString& path, RemoteFileSystem::ErrorCode errorCode, const QString& error);
	void operationFinished(QUuid requestId, RemoteFileSystem::Command command, bool success, const QString& path, const QString& error);

private:
	struct PendingRequest
	{
		RemoteFileSystem::Command command;
		QString path;
		QTimer* timer = nullptr;
	};

	QUuid sendRequest(RemoteFileSystem::Command command, FeatureMessage& message, const QString& path = {});
	bool handleReply(const FeatureMessage& message);
	void handleTimeout(QUuid requestId);
	void cancelAllPending();

	ComputerControlInterface::Pointer m_cci;
	QHash<QUuid, PendingRequest> m_pending;

	static constexpr int RequestTimeoutMs = 12000;
};
