// SPDX-FileCopyrightText: 2018-2026 Tobias Junghans <tobydox@veyon.io>
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <utility>

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>

#include "FileReadThread.h"
#include "FileTransferController.h"
#include "FileTransferPlugin.h"
#include "VeyonConfiguration.h"


FileTransferController::FileTransferController(FileTransferPlugin* plugin) :
	QObject(plugin),
	m_plugin(plugin),
	m_currentFileIndex(-1),
	m_currentTransferId(),
	m_files(),
	m_flags(Transfer),
	m_interfaces(),
	m_fileReadThread(nullptr),
	m_fileState(FileStateFinished),
	m_processTimer(this),
	m_destinationDirectory()
{
	m_processTimer.setInterval(ProcessInterval);
	connect(&m_processTimer, &QTimer::timeout, this, &FileTransferController::process);
}



FileTransferController::~FileTransferController()
{
	if (m_fileReadThread)
	{
		delete m_fileReadThread;
	}
}



static void expandLocalPaths(const QStringList& inputPaths,
							 QStringList& outLocalFiles,
							 QStringList& outRemoteNames,
							 QStringList* outTopLevelItems = nullptr)
{
	for (const auto& path : inputPaths)
	{
		const QFileInfo fi(path);
		if (fi.exists() == false)
		{
			continue;
		}
		if (fi.isDir())
		{
			const QDir baseParent(fi.absolutePath());
			QDirIterator it(fi.absoluteFilePath(), QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
			bool addedAny = false;
			while (it.hasNext())
			{
				const QString filePath = it.next();
				const QString relPath = baseParent.relativeFilePath(filePath);
				if (outLocalFiles.contains(filePath) == false)
				{
					outLocalFiles.append(filePath);
					outRemoteNames.append(relPath);
					addedAny = true;
				}
			}
			if (addedAny && outTopLevelItems && outTopLevelItems->contains(fi.fileName()) == false)
			{
				outTopLevelItems->append(fi.fileName());
			}
		}
		else
		{
			if (outLocalFiles.contains(path) == false)
			{
				outLocalFiles.append(path);
				outRemoteNames.append(fi.fileName());
				if (outTopLevelItems && outTopLevelItems->contains(fi.fileName()) == false)
				{
					outTopLevelItems->append(fi.fileName());
				}
			}
		}
	}
}



void FileTransferController::setFiles(const QStringList& files)
{
	m_files.clear();
	m_remoteNames.clear();
	m_dropTopLevelItems.clear();
	expandLocalPaths(files, m_files, m_remoteNames, &m_dropTopLevelItems);
	m_currentFileIndex = 0;
	Q_EMIT filesChanged();
}



void FileTransferController::addFiles(const QStringList& files)
{
	expandLocalPaths(files, m_files, m_remoteNames, &m_dropTopLevelItems);
	Q_EMIT filesChanged();
}



void FileTransferController::removeFilesAt(const QList<int>& rows)
{
	if (rows.isEmpty() || isRunning())
	{
		return;
	}

	auto sortedRows = rows;
	std::sort(sortedRows.begin(), sortedRows.end(), std::greater<int>());
	sortedRows.erase(std::unique(sortedRows.begin(), sortedRows.end()), sortedRows.end());

	for (const int row : sortedRows)
	{
		if (row >= 0 && row < m_files.size())
		{
			m_files.removeAt(row);
			if (row < m_remoteNames.size())
			{
				m_remoteNames.removeAt(row);
			}
		}
	}

	Q_EMIT filesChanged();
}



void FileTransferController::setInterfaces(const ComputerControlInterfaceList& interfaces)
{
	m_interfaces = interfaces;
}



void FileTransferController::setFlags(Flags flags)
{
	m_flags = flags;
}



void FileTransferController::setDestinationDirectory(const QString& destDir)
{
	m_destinationDirectory = destDir;
}



void FileTransferController::setDropTarget(const QUuid& batchId, const QPoint& targetPoint)
{
	m_dropBatchId = batchId;
	m_dropTargetPoint = targetPoint;
}



void FileTransferController::clearDropTarget()
{
	m_dropBatchId = QUuid();
	m_dropTargetPoint = QPoint();
}



void FileTransferController::start()
{
	if (isRunning() == false && m_files.isEmpty() == false)
	{
		m_adaptiveChunk.reset();
		m_waitingForChunkDrain = false;
		m_currentFileIndex = 0;
		m_fileState = FileStateOpen;
		m_processTimer.start();

		Q_EMIT started();
	}
}



void FileTransferController::stop()
{
	if (isRunning())
	{
		m_processTimer.stop();

		if (m_fileReadThread)
		{
			delete m_fileReadThread;
			m_fileReadThread = nullptr;
		}

		m_plugin->sendCancelMessage(m_currentTransferId, m_interfaces);
	}

	clearDropTarget();

	Q_EMIT finished();
}



const QStringList& FileTransferController::files() const
{
	return m_files;
}



const QStringList& FileTransferController::remoteNames() const
{
	return m_remoteNames;
}



int FileTransferController::currentFileIndex() const
{
	return m_currentFileIndex;
}



bool FileTransferController::isRunning() const
{
	return m_processTimer.isActive();
}



void FileTransferController::process()
{
	switch (m_fileState)
	{
	case FileStateOpen:
		if (openFile())
		{
			m_fileState = FileStateTransferring;
		}
		else
		{
			m_fileState = FileStateFinished;
		}
		break;

	case FileStateTransferring:
		if (transferFile())
		{
			m_fileState = FileStateFinished;
		}
		break;

	case FileStateFinished:
		finishFile();

		if (++m_currentFileIndex >= m_files.count())
		{
			if (m_dropBatchId.isNull() == false)
			{
				m_plugin->sendFinishDropBatchMessage(m_dropBatchId, m_dropTargetPoint,
													 m_dropTopLevelItems, m_interfaces);
				clearDropTarget();
			}
			else if (m_flags.testFlag(OpenTransferFolder))
			{
				m_plugin->sendOpenTransferFolderMessage(m_interfaces);
			}

			m_plugin->sendStopWorkerMessage(m_interfaces);

			m_processTimer.stop();
			Q_EMIT finished();
		}
		else
		{
			m_fileState = FileStateOpen;
		}
		break;
	}

	updateProgress();
}



namespace {
QString joinDestinationSubdir(const QString& baseDir, const QString& subDir)
{
	if (subDir.isEmpty())
	{
		return baseDir;
	}
	if (baseDir.isEmpty())
	{
		return subDir;
	}

	QString cleanBase = baseDir;
	const bool endsWithSep = cleanBase.endsWith(QLatin1Char('/')) || cleanBase.endsWith(QLatin1Char('\\'));
	const QChar sep = cleanBase.contains(QLatin1Char('\\')) ? QLatin1Char('\\') : QLatin1Char('/');
	QString cleanSub = subDir;
	if (sep == QLatin1Char('\\'))
	{
		cleanSub.replace(QLatin1Char('/'), QLatin1Char('\\'));
	}
	if (endsWithSep)
	{
		return cleanBase + cleanSub;
	}
	return cleanBase + sep + cleanSub;
}

std::pair<QString, QString> splitRemotePath(const QString& remotePath)
{
	const int lastSlash = remotePath.lastIndexOf(QLatin1Char('/'));
	if (lastSlash <= 0)
	{
		return {{}, remotePath};
	}
	return {remotePath.left(lastSlash), remotePath.mid(lastSlash + 1)};
}
}



bool FileTransferController::openFile()
{
	if (m_currentFileIndex >= m_files.count())
	{
		return false;
	}

	m_fileReadThread = new FileReadThread(m_files.value(m_currentFileIndex), this);

	if (m_fileReadThread->start() == false)
	{
		delete m_fileReadThread;
		m_fileReadThread = nullptr;
		Q_EMIT errorOccurred(tr("Could not open file %1 for reading. "
								"Please check your permissions. "
								"The file will be skipped, remaining files will still be transferred.")
								 .arg(m_files.value(m_currentFileIndex)));
		return false;
	}

	// start reading initial chunk in background
	m_fileReadThread->readNextChunk(m_adaptiveChunk.currentChunkSize());

	m_currentTransferId = QUuid::createUuid();

	const auto remoteName = m_remoteNames.value(m_currentFileIndex, QFileInfo(m_files.value(m_currentFileIndex)).fileName());
	const auto [subDir, baseFileName] = splitRemotePath(remoteName);
	const auto effectiveDestDir = joinDestinationSubdir(m_destinationDirectory, subDir);

	// Sending folder subpaths in DestinationDirectory lets even unmodified upstream 4.11.6 clients
	// create nested directories cleanly via ensurePathExists().
	// When m_dropBatchId is set, updated Windows agents stage into %TEMP%\VeyonDrop\<batchId>\<subDir>
	// and execute a real OS-level drop on FinishDropBatch.
	m_plugin->sendStartMessage(m_currentTransferId, baseFileName,
							   m_flags.testFlag(OverwriteExistingFiles), m_interfaces,
							   effectiveDestDir, m_dropBatchId, subDir);

	return true;
}



bool FileTransferController::transferFile()
{
	if (m_fileReadThread == nullptr)
	{
		// something went wrong so finish this file
		return true;
	}

	// wait for all clients to catch up and current data chunk to be read completely
	if (allQueuesEmpty() == false)
	{
		return false;
	}

	if (m_waitingForChunkDrain)
	{
		m_waitingForChunkDrain = false;
		if (m_adaptiveChunk.recordChunkCompleted(VeyonCore::config().vncNetworkProfile()))
		{
			vDebug() << "FileTransfer adaptive chunk size:"
					 << (m_adaptiveChunk.currentChunkSize() / 1024) << "KB"
					 << "throughput:" << static_cast<int>(m_adaptiveChunk.smoothedBytesPerSec() / 1024.0) << "KB/s";
		}
	}

	if (m_fileReadThread->isChunkReady() == false)
	{
		return false;
	}

	const auto chunk = m_fileReadThread->currentChunk();
	m_adaptiveChunk.markChunkDispatched(chunk.size());
	m_waitingForChunkDrain = true;

	m_plugin->sendDataMessage(m_currentTransferId, chunk, m_interfaces);
	Q_EMIT dataChunkSent();

	m_fileReadThread->readNextChunk(m_adaptiveChunk.currentChunkSize());

	return m_fileReadThread->atEnd();
}



void FileTransferController::finishFile()
{
	if (m_fileReadThread)
	{
		delete m_fileReadThread;
		m_fileReadThread = nullptr;

		const auto remoteName = m_remoteNames.value(m_currentFileIndex, QFileInfo(m_files.value(m_currentFileIndex)).fileName());
		const auto [subDir, baseFileName] = splitRemotePath(remoteName);
		Q_UNUSED(subDir)
		m_plugin->sendFinishMessage(m_currentTransferId, baseFileName,
									m_flags.testFlag(OpenFilesInApplication), m_interfaces,
									m_dropBatchId);

		m_currentTransferId = QUuid();
	}
}



void FileTransferController::updateProgress()
{
	if (m_files.isEmpty() == false && m_fileReadThread)
	{
		Q_EMIT progressChanged(m_currentFileIndex * 100 / m_files.count() +
							   m_fileReadThread->progress() / m_files.count());
	}
	else if (m_files.count() > 0 && m_currentFileIndex >= m_files.count())
	{
		Q_EMIT progressChanged(100);
	}
}



bool FileTransferController::allQueuesEmpty()
{
	for (const auto& controlInterface : std::as_const(m_interfaces))
	{
		if (controlInterface->isMessageQueueEmpty() == false)
		{
			return false;
		}
	}

	return true;
}
