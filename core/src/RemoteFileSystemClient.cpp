// SPDX-FileCopyrightText: 2026 Veyon Community
// SPDX-License-Identifier: GPL-2.0-or-later

#include "RemoteFileSystemClient.h"

namespace
{
QList<RemoteFileSystemClient*>& activeClients()
{
	static QList<RemoteFileSystemClient*> clients;
	return clients;
}
} // namespace


RemoteFileSystemClient::RemoteFileSystemClient(ComputerControlInterface::Pointer cci, QObject* parent) :
	QObject(parent),
	m_cci(std::move(cci))
{
	activeClients().append(this);
}



RemoteFileSystemClient::~RemoteFileSystemClient()
{
	cancelAllPending();
	activeClients().removeAll(this);
}



void RemoteFileSystemClient::setComputerControlInterface(ComputerControlInterface::Pointer cci)
{
	if (m_cci != cci)
	{
		cancelAllPending();
		m_cci = std::move(cci);
	}
}



QUuid RemoteFileSystemClient::requestStandardPaths()
{
	FeatureMessage msg(RemoteFileSystem::featureUid(), RemoteFileSystem::Command::GetStandardPaths);
	return sendRequest(RemoteFileSystem::Command::GetStandardPaths, msg);
}



QUuid RemoteFileSystemClient::requestListDirectory(const QString& path, bool includeHidden)
{
	FeatureMessage msg(RemoteFileSystem::featureUid(), RemoteFileSystem::Command::ListDirectory);
	msg.addArgument(RemoteFileSystem::Argument::Path, path);
	msg.addArgument(RemoteFileSystem::Argument::IncludeHidden, includeHidden);
	return sendRequest(RemoteFileSystem::Command::ListDirectory, msg, path);
}



QUuid RemoteFileSystemClient::requestCreateDirectory(const QString& parentPath, const QString& folderName)
{
	FeatureMessage msg(RemoteFileSystem::featureUid(), RemoteFileSystem::Command::CreateDirectory);
	msg.addArgument(RemoteFileSystem::Argument::Path, parentPath);
	msg.addArgument(RemoteFileSystem::Argument::Name, folderName);
	return sendRequest(RemoteFileSystem::Command::CreateDirectory, msg, parentPath);
}



QUuid RemoteFileSystemClient::requestRenameEntry(const QString& oldPath, const QString& newPath)
{
	FeatureMessage msg(RemoteFileSystem::featureUid(), RemoteFileSystem::Command::RenameEntry);
	msg.addArgument(RemoteFileSystem::Argument::Path, oldPath);
	msg.addArgument(RemoteFileSystem::Argument::NewPath, newPath);
	return sendRequest(RemoteFileSystem::Command::RenameEntry, msg, oldPath);
}



QUuid RemoteFileSystemClient::requestDeleteEntries(const QStringList& paths)
{
	FeatureMessage msg(RemoteFileSystem::featureUid(), RemoteFileSystem::Command::DeleteEntries);
	msg.addArgument(RemoteFileSystem::Argument::Paths, paths);
	return sendRequest(RemoteFileSystem::Command::DeleteEntries, msg, paths.value(0));
}



QUuid RemoteFileSystemClient::requestOpenEntry(const QString& path, bool revealInFileManager)
{
	FeatureMessage msg(RemoteFileSystem::featureUid(), RemoteFileSystem::Command::OpenEntry);
	msg.addArgument(RemoteFileSystem::Argument::Path, path);
	msg.addArgument(RemoteFileSystem::Argument::RevealInFileManager, revealInFileManager);
	return sendRequest(RemoteFileSystem::Command::OpenEntry, msg, path);
}



void RemoteFileSystemClient::stopRemoteWorker()
{
	if (m_cci)
	{
		FeatureMessage msg(RemoteFileSystem::featureUid(), RemoteFileSystem::Command::StopWorker);
		m_cci->sendFeatureMessage(msg);
	}
}



bool RemoteFileSystemClient::dispatchFeatureMessage(ComputerControlInterface::Pointer cci, const FeatureMessage& message)
{
	if (message.featureUid() != RemoteFileSystem::featureUid())
	{
		return false;
	}

	// Copy list because slots might create/destroy clients
	const auto clients = activeClients();
	bool handled = false;
	for (auto* client : clients)
	{
		if (client && client->m_cci == cci)
		{
			if (client->handleReply(message))
			{
				handled = true;
			}
		}
	}

	return handled;
}



static QString normalizeSlashes(QString path)
{
	path.replace(QLatin1Char('\\'), QLatin1Char('/'));
	while (path.size() > 1 && path.endsWith(QLatin1Char('/')))
	{
		// Keep trailing slash for Windows drive roots like "C:/"
		if (path.size() == 3 && path.at(1) == QLatin1Char(':'))
		{
			break;
		}
		path.chop(1);
	}
	return path;
}



static bool isWindowsDriveRoot(const QString& path)
{
	return (path.size() == 2 && path.at(1) == QLatin1Char(':')) ||
		   (path.size() == 3 && path.at(1) == QLatin1Char(':') && path.at(2) == QLatin1Char('/'));
}



QString RemoteFileSystemClient::normalizePathRelativeToHome(const QString& remotePath,
															const RemoteFileSystem::StandardPaths& stdPaths)
{
	if (remotePath.isEmpty() || stdPaths.home.isEmpty())
	{
		return remotePath;
	}

	const QString normalizedPath = normalizeSlashes(remotePath);
	const QString home = normalizeSlashes(stdPaths.home);
	const auto cs = stdPaths.isWindows ? Qt::CaseInsensitive : Qt::CaseSensitive;

	if (normalizedPath.compare(home, cs) == 0)
	{
		return QString();
	}

	const QString homePrefix = home + QLatin1Char('/');
	if (normalizedPath.startsWith(homePrefix, cs))
	{
		return normalizedPath.mid(homePrefix.size());
	}

	return remotePath;
}



QString RemoteFileSystemClient::parentPath(const QString& remotePath,
										   const RemoteFileSystem::StandardPaths& stdPaths)
{
	if (remotePath.isEmpty() || remotePath == RemoteFileSystem::virtualDrivesPath())
	{
		return {};
	}

	const QString norm = normalizeSlashes(remotePath);
	if (norm == QLatin1String("/"))
	{
		return {};
	}

	if (isWindowsDriveRoot(norm))
	{
		return stdPaths.isWindows ? RemoteFileSystem::virtualDrivesPath() : QString();
	}

	const int lastSlash = norm.lastIndexOf(QLatin1Char('/'));
	if (lastSlash < 0)
	{
		return {};
	}
	if (lastSlash == 0)
	{
		return QStringLiteral("/");
	}

	QString parent = norm.left(lastSlash);
	if (parent.size() == 2 && parent.at(1) == QLatin1Char(':'))
	{
		parent.append(QLatin1Char('/'));
	}
	return parent;
}



QString RemoteFileSystemClient::joinPath(const QString& dirPath, const QString& name)
{
	if (dirPath.isEmpty())
	{
		return name;
	}
	QString base = normalizeSlashes(dirPath);
	if (base.endsWith(QLatin1Char('/')))
	{
		return base + name;
	}
	return base + QLatin1Char('/') + name;
}



QString RemoteFileSystemClient::fileName(const QString& remotePath)
{
	const QString norm = normalizeSlashes(remotePath);
	if (isWindowsDriveRoot(norm))
	{
		return norm.left(2);
	}
	const int lastSlash = norm.lastIndexOf(QLatin1Char('/'));
	return lastSlash >= 0 ? norm.mid(lastSlash + 1) : norm;
}



QList<QPair<QString, QString>> RemoteFileSystemClient::breadcrumbSegments(const QString& remotePath,
																		  const RemoteFileSystem::StandardPaths& stdPaths)
{
	QList<QPair<QString, QString>> segments;
	if (remotePath.isEmpty())
	{
		return segments;
	}

	const bool isRu = (QLocale().language() == QLocale::Russian);
	const QString thisPcLabel = isRu ? QStringLiteral("Этот компьютер") : tr("This PC");

	if (remotePath == RemoteFileSystem::virtualDrivesPath())
	{
		segments.append({thisPcLabel, RemoteFileSystem::virtualDrivesPath()});
		return segments;
	}

	const QString norm = normalizeSlashes(remotePath);
	const bool isWinPath = stdPaths.isWindows || (norm.size() >= 2 && norm.at(1) == QLatin1Char(':'));

	if (isWinPath)
	{
		segments.append({thisPcLabel, RemoteFileSystem::virtualDrivesPath()});
		const QStringList parts = norm.split(QLatin1Char('/'), Qt::SkipEmptyParts);
		QString accum;
		for (int i = 0; i < parts.size(); ++i)
		{
			if (i == 0)
			{
				accum = parts.at(0) + QLatin1Char('/');
				segments.append({parts.at(0), accum});
			}
			else
			{
				if (accum.endsWith(QLatin1Char('/')))
				{
					accum += parts.at(i);
				}
				else
				{
					accum += QLatin1Char('/') + parts.at(i);
				}
				segments.append({parts.at(i), accum});
			}
		}
		return segments;
	}

	const QStringList parts = norm.split(QLatin1Char('/'), Qt::SkipEmptyParts);
	segments.append({QStringLiteral("/"), QStringLiteral("/")});
	QString accum;
	for (const auto& part : parts)
	{
		accum += QLatin1Char('/') + part;
		segments.append({part, accum});
	}
	return segments;
}



QUuid RemoteFileSystemClient::sendRequest(RemoteFileSystem::Command command, FeatureMessage& message, const QString& path)
{
	const auto requestId = QUuid::createUuid();
	if (m_cci.isNull())
	{
		QTimer::singleShot(0, this, [this, requestId, command, path]() {
			const auto err = tr("No remote computer selected.");
			if (command == RemoteFileSystem::Command::ListDirectory)
			{
				Q_EMIT directoryListFailed(requestId, path, RemoteFileSystem::ErrorCode::OperationFailed, err);
			}
			else
			{
				Q_EMIT operationFinished(requestId, command, false, path, err);
			}
		});
		return requestId;
	}

	message.addArgument(RemoteFileSystem::Argument::RequestId, requestId);

	auto* timer = new QTimer(this);
	timer->setSingleShot(true);
	timer->setInterval(RequestTimeoutMs);
	connect(timer, &QTimer::timeout, this, [this, requestId]() {
		handleTimeout(requestId);
	});
	timer->start();

	m_pending.insert(requestId, PendingRequest{command, path, timer});
	m_cci->sendFeatureMessage(message);

	return requestId;
}



bool RemoteFileSystemClient::handleReply(const FeatureMessage& message)
{
	const auto requestId = message.argument(RemoteFileSystem::Argument::RequestId).toUuid();
	auto it = m_pending.find(requestId);
	if (it == m_pending.end())
	{
		return false;
	}

	const PendingRequest req = it.value();
	m_pending.erase(it);
	if (req.timer)
	{
		req.timer->stop();
		req.timer->deleteLater();
	}

	const bool success = message.argument(RemoteFileSystem::Argument::Success).toBool();
	const auto errorCode = static_cast<RemoteFileSystem::ErrorCode>(message.argument(RemoteFileSystem::Argument::ErrorCode).toInt());
	const auto error = message.argument(RemoteFileSystem::Argument::Error).toString();
	const auto replyPath = message.hasArgument(RemoteFileSystem::Argument::Path)
							   ? message.argument(RemoteFileSystem::Argument::Path).toString()
							   : req.path;

	switch (req.command)
	{
	case RemoteFileSystem::Command::GetStandardPaths:
		if (success)
		{
			const auto stdPaths = RemoteFileSystem::StandardPaths::fromVariantMap(
				message.argument(RemoteFileSystem::Argument::StandardPaths).toMap());
			Q_EMIT standardPathsReceived(requestId, stdPaths);
		}
		else
		{
			Q_EMIT operationFinished(requestId, req.command, false, replyPath, error);
		}
		break;

	case RemoteFileSystem::Command::ListDirectory:
		if (success)
		{
			const auto rawEntries = message.argument(RemoteFileSystem::Argument::Entries).toList();
			QList<RemoteFileSystem::Entry> entries;
			entries.reserve(rawEntries.size());
			for (const auto& item : rawEntries)
			{
				entries.append(RemoteFileSystem::Entry::fromVariantMap(item.toMap()));
			}
			Q_EMIT directoryListed(requestId, replyPath, entries);
		}
		else
		{
			Q_EMIT directoryListFailed(requestId, replyPath, errorCode, error);
		}
		break;

	case RemoteFileSystem::Command::CreateDirectory:
	case RemoteFileSystem::Command::RenameEntry:
	case RemoteFileSystem::Command::DeleteEntries:
	case RemoteFileSystem::Command::OpenEntry:
		Q_EMIT operationFinished(requestId, req.command, success, replyPath, error);
		break;

	case RemoteFileSystem::Command::StopWorker:
		break;
	}

	return true;
}



void RemoteFileSystemClient::handleTimeout(QUuid requestId)
{
	auto it = m_pending.find(requestId);
	if (it == m_pending.end())
	{
		return;
	}

	const PendingRequest req = it.value();
	m_pending.erase(it);
	if (req.timer)
	{
		req.timer->deleteLater();
	}

	const auto err = tr("Request timed out. The remote computer may be offline or running an older Veyon version.");
	if (req.command == RemoteFileSystem::Command::ListDirectory)
	{
		Q_EMIT directoryListFailed(requestId, req.path, RemoteFileSystem::ErrorCode::OperationFailed, err);
	}
	else
	{
		Q_EMIT operationFinished(requestId, req.command, false, req.path, err);
	}
}



void RemoteFileSystemClient::cancelAllPending()
{
	for (auto& req : m_pending)
	{
		if (req.timer)
		{
			req.timer->stop();
			req.timer->deleteLater();
		}
	}
	m_pending.clear();
}
