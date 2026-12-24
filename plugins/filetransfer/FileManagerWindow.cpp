// SPDX-FileCopyrightText: 2026 Veyon Community
// SPDX-License-Identifier: GPL-2.0-or-later

#include <functional>

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDataStream>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QDirIterator>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QEventLoop>
#include <QFile>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QScreen>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStyle>
#include <QTimer>
#include <QToolButton>
#include <QTreeView>
#include <QUrl>
#include <QVBoxLayout>

#include "FileCollectController.h"
#include "FileManagerWindow.h"
#include "FileTransferController.h"
#include "FileTransferPlugin.h"
#include "RemoteFileSystemModel.h"
#include "VeyonCore.h"

namespace {
bool fmIsRu()
{
	return QLocale().language() == QLocale::Russian;
}

QString fmText(const char* ru, const QString& en)
{
	return fmIsRu() ? QString::fromUtf8(ru) : en;
}

bool findRemoteEntryRecursive(const RemoteFileSystemModel* model,
							  const QString& targetPath,
							  RemoteFileSystem::Entry& outEntry,
							  const QModelIndex& parent = {})
{
	const int rows = model->rowCount(parent);
	for (int row = 0; row < rows; ++row)
	{
		const QModelIndex idx = model->index(row, 0, parent);
		const auto entry = model->entryForIndex(idx);
		if (entry.path == targetPath)
		{
			outEntry = entry;
			return true;
		}
		if (entry.isDir && model->hasChildren(idx) && findRemoteEntryRecursive(model, targetPath, outEntry, idx))
		{
			return true;
		}
	}
	return false;
}
}

FileManagerWindow::FileManagerWindow(FileTransferPlugin* plugin,
									 const ComputerControlInterfaceList& interfaces,
									 QWidget* parent) :
	QMainWindow(parent),
	m_plugin(plugin),
	m_interfaces(interfaces),
	m_remoteClient(new RemoteFileSystemClient({}, this)),
	m_remoteModel(new RemoteFileSystemModel(m_remoteClient, this)),
	m_remoteProxy(new QSortFilterProxyModel(this)),
	m_leftRemoteClient(new RemoteFileSystemClient({}, this)),
	m_leftRemoteModel(new RemoteFileSystemModel(m_leftRemoteClient, this)),
	m_leftRemoteProxy(new QSortFilterProxyModel(this)),
	m_localModel(new QFileSystemModel(this))
{
	setAttribute(Qt::WA_DeleteOnClose);
	setupUi();

	// Configure local model
	m_localModel->setRootPath(QDir::rootPath());
	m_localModel->setFilter(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::AllDirs);
	m_localTreeView->setModel(m_localModel);
	m_localTreeView->setColumnHidden(2, true); // Hide verbose "Kind" column to keep Name/Size/Date crisp
	m_localTreeView->header()->setStretchLastSection(false);
	m_localTreeView->header()->setMinimumSectionSize(64);
	m_localTreeView->header()->setSectionResizeMode(0, QHeaderView::Stretch);
	m_localTreeView->header()->setSectionResizeMode(1, QHeaderView::Fixed);
	m_localTreeView->header()->setSectionResizeMode(3, QHeaderView::Fixed);
	m_localTreeView->setColumnWidth(1, 86);
	m_localTreeView->setColumnWidth(3, 132);
	updateLocalSidebar();
	const QString defaultLocalDir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
	navigateLocal(QFileInfo(defaultLocalDir).isDir() ? defaultLocalDir : QDir::homePath());

	// Configure left remote model (PC-to-PC mode)
	m_leftRemoteProxy->setSourceModel(m_leftRemoteModel);
	m_leftRemoteProxy->setFilterCaseSensitivity(Qt::CaseInsensitive);
	m_leftRemoteProxy->setFilterKeyColumn(RemoteFileSystemModel::NameColumn);
	m_leftRemoteProxy->setRecursiveFilteringEnabled(true);
	m_leftRemoteTreeView->setModel(m_leftRemoteProxy);
	m_leftRemoteTreeView->setColumnHidden(RemoteFileSystemModel::TypeColumn, true);
	m_leftRemoteTreeView->header()->setStretchLastSection(false);
	m_leftRemoteTreeView->header()->setMinimumSectionSize(64);
	m_leftRemoteTreeView->header()->setSectionResizeMode(RemoteFileSystemModel::NameColumn, QHeaderView::Stretch);
	m_leftRemoteTreeView->header()->setSectionResizeMode(RemoteFileSystemModel::SizeColumn, QHeaderView::Fixed);
	m_leftRemoteTreeView->header()->setSectionResizeMode(RemoteFileSystemModel::ModifiedColumn, QHeaderView::Fixed);
	m_leftRemoteTreeView->setColumnWidth(RemoteFileSystemModel::SizeColumn, 86);
	m_leftRemoteTreeView->setColumnWidth(RemoteFileSystemModel::ModifiedColumn, 132);

	connect(m_leftRemoteClient, &RemoteFileSystemClient::standardPathsReceived,
			this, [this](QUuid, const RemoteFileSystem::StandardPaths& paths) {
				m_leftRemoteStdPaths = paths;
				updateLeftRemoteSidebar();
				if (m_initialLeftRemoteNavDone == false)
				{
					m_initialLeftRemoteNavDone = true;
					navigateLeftRemote(paths.home.isEmpty() ? QStringLiteral("/") : paths.home, false);
				}
			});

	connect(m_leftRemoteClient, &RemoteFileSystemClient::operationFinished,
			this, [this](QUuid, RemoteFileSystem::Command cmd, bool success, const QString&, const QString& error) {
				if (success == false)
				{
					showErrorBanner(error.isEmpty() ? fmText("Не удалось выполнить операцию на левом удалённом ПК.", tr("Remote operation failed.")) : error);
					return;
				}
				hideErrorBanner();
				if (cmd == RemoteFileSystem::Command::CreateDirectory ||
					cmd == RemoteFileSystem::Command::RenameEntry ||
					cmd == RemoteFileSystem::Command::DeleteEntries)
				{
					m_leftRemoteModel->refresh();
				}
			});

	connect(m_leftRemoteModel, &RemoteFileSystemModel::rootPathChanged, this, [this](const QString& resolvedPath) {
		hideErrorBanner();
		updateLeftRemoteBreadcrumbs(resolvedPath);
		if (isLeftRemoteMode())
		{
			m_statusLabel->setText(fmText("Левый ПК: ", tr("Left PC: ")) + resolvedPath);
		}
	});

	connect(m_leftRemoteModel, &RemoteFileSystemModel::errorOccurred,
			this, [this](RemoteFileSystem::ErrorCode, const QString& msg) {
				if (isLeftRemoteMode())
				{
					showErrorBanner(msg);
				}
			});

	// Finder -> Left Remote PC drop
	connect(m_leftRemoteModel, &RemoteFileSystemModel::localUrlsDropped,
			this, [this](const QList<QUrl>& urls, const QString& targetRemoteDir) {
				if (m_leftRemoteInterface.isNull())
				{
					return;
				}
				if (m_transferActive)
				{
					showErrorBanner(fmText("Уже выполняется другая передача файлов.", tr("Another file transfer is already in progress.")));
					return;
				}
				QStringList paths;
				for (const auto& url : urls)
				{
					if (url.isLocalFile())
					{
						paths.append(url.toLocalFile());
					}
				}
				if (paths.isEmpty())
				{
					return;
				}
				if (auto* ctrl = m_plugin->fileTransferController())
				{
					m_lastUploadRemoteDir = targetRemoteDir;
					ctrl->clearDropTarget();
					ctrl->setInterfaces({m_leftRemoteInterface});
					ctrl->setFiles(paths);
					ctrl->setDestinationDirectory(targetRemoteDir);
					ctrl->setFlags(FileTransferController::Flags(FileTransferController::Transfer) | FileTransferController::OverwriteExistingFiles);
					setTransferBusy(true, fmText("Загрузка на ", tr("Uploading to ")) + m_leftRemoteInterface->computer().displayName() + QStringLiteral("…"));
					ctrl->start();
				}
			});

	// Same-pane drag inside Left Remote PC: move entry into subfolder
	connect(m_leftRemoteModel, &RemoteFileSystemModel::remotePathsDropped,
			this, [this](const QStringList& remotePaths, const QString& targetRemoteDir) {
				for (const auto& srcPath : remotePaths)
				{
					const QString fileName = RemoteFileSystemClient::fileName(srcPath);
					const QString dstPath = RemoteFileSystemClient::joinPath(targetRemoteDir, fileName);
					if (dstPath != srcPath)
					{
						m_leftRemoteClient->requestRenameEntry(srcPath, dstPath);
					}
				}
			});

	// Configure remote model
	m_remoteProxy->setSourceModel(m_remoteModel);
	m_remoteProxy->setFilterCaseSensitivity(Qt::CaseInsensitive);
	m_remoteProxy->setFilterKeyColumn(RemoteFileSystemModel::NameColumn);
	m_remoteProxy->setRecursiveFilteringEnabled(true);
	m_remoteTreeView->setModel(m_remoteProxy);
	m_remoteTreeView->setColumnHidden(RemoteFileSystemModel::TypeColumn, true);
	m_remoteTreeView->header()->setStretchLastSection(false);
	m_remoteTreeView->header()->setMinimumSectionSize(64);
	m_remoteTreeView->header()->setSectionResizeMode(RemoteFileSystemModel::NameColumn, QHeaderView::Stretch);
	m_remoteTreeView->header()->setSectionResizeMode(RemoteFileSystemModel::SizeColumn, QHeaderView::Fixed);
	m_remoteTreeView->header()->setSectionResizeMode(RemoteFileSystemModel::ModifiedColumn, QHeaderView::Fixed);
	m_remoteTreeView->setColumnWidth(RemoteFileSystemModel::SizeColumn, 86);
	m_remoteTreeView->setColumnWidth(RemoteFileSystemModel::ModifiedColumn, 132);

	// Wire remote client signals
	connect(m_remoteClient, &RemoteFileSystemClient::standardPathsReceived,
			this, [this](QUuid, const RemoteFileSystem::StandardPaths& paths) {
				m_remoteStdPaths = paths;
				updateRemoteSidebar();
				if (m_initialRemoteNavDone == false)
				{
					m_initialRemoteNavDone = true;
					navigateRemote(paths.home.isEmpty() ? QStringLiteral("/") : paths.home, false);
				}
			});

	connect(m_remoteClient, &RemoteFileSystemClient::operationFinished,
			this, [this](QUuid, RemoteFileSystem::Command cmd, bool success, const QString& path, const QString& error) {
				Q_UNUSED(path)
				if (success == false)
				{
					showErrorBanner(error.isEmpty() ? fmText("Не удалось выполнить операцию на удалённом ПК.", tr("Remote operation failed.")) : error);
					return;
				}
				hideErrorBanner();
				if (cmd == RemoteFileSystem::Command::CreateDirectory ||
					cmd == RemoteFileSystem::Command::RenameEntry ||
					cmd == RemoteFileSystem::Command::DeleteEntries)
				{
					m_remoteModel->refresh();
				}
			});

	connect(m_remoteModel, &RemoteFileSystemModel::rootPathChanged, this, [this](const QString& resolvedPath) {
		hideErrorBanner();
		updateRemoteBreadcrumbs(resolvedPath);
		m_statusLabel->setText(fmText("Удалённая папка: ", tr("Remote: ")) + resolvedPath);
	});

	connect(m_remoteModel, &RemoteFileSystemModel::directoryRequested, this, [this](const QString& path) {
		if (m_downloadFromAllCheck && m_downloadFromAllCheck->isChecked() && m_interfaces.size() > 1)
		{
			fetchPeersForDirectory(path);
		}
	});

	connect(m_remoteModel, &RemoteFileSystemModel::primaryDirectoryLoaded, this, [this](const QString& path) {
		m_primaryLoadedDirs.insert(path.toLower());
		flushBufferedPeerEntries(path);
	});

	connect(m_remoteModel, &RemoteFileSystemModel::loadingChanged, this, [this](bool loading) {
		if (loading)
		{
			m_statusLabel->setText(fmText("Загрузка содержимого папки…", tr("Loading remote folder...")));
		}
	});

	connect(m_remoteModel, &RemoteFileSystemModel::errorOccurred,
			this, [this](RemoteFileSystem::ErrorCode, const QString& msg) {
				showErrorBanner(msg);
			});

	// Drag & drop onto remote pane: Finder -> Remote, Local -> Remote
	connect(m_remoteModel, &RemoteFileSystemModel::localUrlsDropped,
			this, [this](const QList<QUrl>& urls, const QString& targetRemoteDir) {
				QStringList paths;
				for (const auto& url : urls)
				{
					if (url.isLocalFile())
					{
						paths.append(url.toLocalFile());
					}
				}
				if (paths.isEmpty() == false)
				{
					uploadLocalPaths(paths, targetRemoteDir);
				}
			});

	// Drag & drop inside remote pane: move entry into subfolder
	connect(m_remoteModel, &RemoteFileSystemModel::remotePathsDropped,
			this, [this](const QStringList& remotePaths, const QString& targetRemoteDir) {
				for (const auto& srcPath : remotePaths)
				{
					const QString fileName = RemoteFileSystemClient::fileName(srcPath);
					const QString dstPath = RemoteFileSystemClient::joinPath(targetRemoteDir, fileName);
					if (dstPath != srcPath)
					{
						m_remoteClient->requestRenameEntry(srcPath, dstPath);
					}
				}
			});

	// Wire upload controller signals
	if (auto* transferCtrl = m_plugin->fileTransferController())
	{
		connect(transferCtrl, &FileTransferController::progressChanged, this, [this](int pct) {
			if (m_transferActive)
			{
				m_transferProgress->setValue(m_relay.active && m_relay.uploadingPhase ? (50 + pct / 2) : pct);
			}
		});
		connect(transferCtrl, &FileTransferController::finished, this, [this]() {
			if (m_transferActive == false)
			{
				return;
			}
			if (m_relay.active && m_relay.uploadingPhase)
			{
				const QString summary = fmIsRu()
											? QStringLiteral("Передача завершена: %1 → %2").arg(m_relay.sourceLabel, m_relay.targetLabel)
											: tr("Transfer finished: %1 → %2").arg(m_relay.sourceLabel, m_relay.targetLabel);
				const bool refreshLeft = m_relay.refreshLeft;
				const bool refreshRight = m_relay.refreshRight;
				const QString targetDir = m_relay.targetRemoteDir;
				clearRelayState();
				setTransferBusy(false);
				m_statusLabel->setText(summary);
				if (refreshLeft && isLeftRemoteMode())
				{
					m_leftRemoteModel->refreshPath(targetDir);
				}
				if (refreshRight)
				{
					m_remoteModel->refreshPath(targetDir);
				}
				return;
			}
			setTransferBusy(false);
			m_statusLabel->setText(fmText("Загрузка на удалённый ПК завершена.", tr("Upload finished.")));
			if (isLeftRemoteMode() && m_lastUploadRemoteDir.isEmpty() == false &&
				m_lastUploadRemoteDir == m_leftRemoteModel->rootPath())
			{
				m_leftRemoteModel->refreshPath(m_lastUploadRemoteDir);
			}
			if (m_lastUploadRemoteDir.isEmpty() == false)
			{
				m_remoteModel->refreshPath(m_lastUploadRemoteDir);
			}
		});
		connect(transferCtrl, &FileTransferController::errorOccurred, this, [this](const QString& msg) {
			showErrorBanner(msg);
		});
	}

	// Wire download controller signals
	if (auto* collectCtrl = m_plugin->fileCollectController())
	{
		connect(collectCtrl, &FileCollectController::overallProgressChanged, this, [this, collectCtrl]() {
			if (m_transferActive && m_downloadInProgress)
			{
				const int total = qMax(1, m_downloadJobTotal);
				const int done = qMax(0, m_downloadJobIndex - 1);
				int overall = (done * 100 + collectCtrl->overallProgress()) / total;
				if (m_relay.active && m_relay.downloadingPhase)
				{
					overall /= 2;
				}
				m_transferProgress->setValue(qBound(0, overall, 100));
			}
			else if (m_transferActive)
			{
				m_transferProgress->setValue(collectCtrl->overallProgress());
			}
		});
		connect(collectCtrl, &FileCollectController::finished, this, [this]() {
			if (m_transferActive && m_downloadInProgress)
			{
				if (m_downloadQueue.isEmpty() == false)
				{
					// Brief delay so the remote server finishes stopping the previous collect worker
					QTimer::singleShot(150, this, &FileManagerWindow::startNextDownloadJob);
					return;
				}

				m_downloadInProgress = false;
				m_downloadJobIndex = 0;
				m_downloadJobTotal = 0;
				if (m_relay.active && m_relay.downloadingPhase)
				{
					beginRelayUploadPhase();
					return;
				}
				if (m_stagedDownload.active)
				{
					QTimer::singleShot(0, this, &FileManagerWindow::resolveStagedDownloads);
					return;
				}
				setTransferBusy(false);
				m_statusLabel->setText(fmText("Скачивание завершено.", tr("Download finished.")));
			}
			else if (m_transferActive)
			{
				setTransferBusy(false);
				m_statusLabel->setText(fmText("Скачивание завершено.", tr("Download finished.")));
			}
		});
	}

	if (m_interfaces.isEmpty() == false)
	{
		int initialIndex = 0;
		for (int i = 0; i < m_interfaces.size(); ++i)
		{
			const auto& cci = m_interfaces.at(i);
			if (cci && cci->state() == ComputerControlInterface::State::Connected &&
				cci->userLoginName().isEmpty() == false)
			{
				initialIndex = i;
				break;
			}
		}
		if (m_computerCombo)
		{
			QSignalBlocker blocker(m_computerCombo);
			m_computerCombo->setCurrentIndex(initialIndex);
		}
		connectToComputer(initialIndex);
	}
	else
	{
		showErrorBanner(fmText("Нет подключённых удалённых компьютеров.", tr("No connected remote computers available.")));
	}

	const auto avail = screen()->availableSize();
	setMinimumSize(980, 560);
	resize(qMin(1440, avail.width() * 9 / 10), qMin(840, avail.height() * 85 / 100));
	const int half = width() / 2;
	m_mainSplitter->setSizes({half, half});
}



FileManagerWindow::~FileManagerWindow() = default;



void FileManagerWindow::closeEvent(QCloseEvent* event)
{
	if (m_transferActive)
	{
		if (auto* t = m_plugin->fileTransferController(); t && t->isRunning())
		{
			t->stop();
		}
		if (auto* c = m_plugin->fileCollectController(); c && c->isRunning())
		{
			c->stop();
		}
	}
	clearRelayState();
	clearStagedDownloadState();
	if (m_remoteClient)
	{
		m_remoteClient->stopRemoteWorker();
	}
	if (m_leftRemoteClient && m_leftRemoteInterface && m_leftRemoteInterface != m_activeInterface)
	{
		m_leftRemoteClient->stopRemoteWorker();
	}
	QMainWindow::closeEvent(event);
}



bool FileManagerWindow::eventFilter(QObject* watched, QEvent* event)
{
	// Cross-pane PC-to-PC drag & drop: Left Remote PC -> Right Remote PC
	if (m_remoteTreeView && watched == m_remoteTreeView->viewport())
	{
		if (event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove)
		{
			auto* dragEvent = static_cast<QDragMoveEvent*>(event);
			if (m_leftRemoteTreeView && dragEvent->source() == m_leftRemoteTreeView &&
				dragEvent->mimeData() &&
				dragEvent->mimeData()->hasFormat(QString::fromLatin1(RemoteFileSystemModel::RemotePathsMimeType)))
			{
				dragEvent->acceptProposedAction();
				return true;
			}
		}
		else if (event->type() == QEvent::Drop)
		{
			auto* dropEvent = static_cast<QDropEvent*>(event);
			if (m_leftRemoteTreeView && dropEvent->source() == m_leftRemoteTreeView &&
				dropEvent->mimeData() &&
				dropEvent->mimeData()->hasFormat(QString::fromLatin1(RemoteFileSystemModel::RemotePathsMimeType)))
			{
				QByteArray encoded = dropEvent->mimeData()->data(QString::fromLatin1(RemoteFileSystemModel::RemotePathsMimeType));
				QDataStream stream(&encoded, QIODevice::ReadOnly);
				QStringList remotePaths;
				stream >> remotePaths;

				QString targetRemoteDir = m_remoteModel->rootPath();
				const QModelIndex proxyIdx = m_remoteTreeView->indexAt(dropEvent->position().toPoint());
				if (proxyIdx.isValid())
				{
					const auto entry = m_remoteModel->entryForIndex(m_remoteProxy->mapToSource(proxyIdx));
					if (entry.isNavigableFolder())
					{
						targetRemoteDir = entry.path;
					}
				}

				if (remotePaths.isEmpty() == false)
				{
					startRelayTransfer(remotePaths, /*sourceIsLeft=*/true, targetRemoteDir, /*targetIsLeft=*/false);
					dropEvent->acceptProposedAction();
					return true;
				}
			}
		}
	}

	// Cross-pane PC-to-PC drag & drop: Right Remote PC -> Left Remote PC
	if (m_leftRemoteTreeView && watched == m_leftRemoteTreeView->viewport())
	{
		if (event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove)
		{
			auto* dragEvent = static_cast<QDragMoveEvent*>(event);
			if (m_remoteTreeView && dragEvent->source() == m_remoteTreeView &&
				dragEvent->mimeData() &&
				dragEvent->mimeData()->hasFormat(QString::fromLatin1(RemoteFileSystemModel::RemotePathsMimeType)))
			{
				dragEvent->acceptProposedAction();
				return true;
			}
		}
		else if (event->type() == QEvent::Drop)
		{
			auto* dropEvent = static_cast<QDropEvent*>(event);
			if (m_remoteTreeView && dropEvent->source() == m_remoteTreeView &&
				dropEvent->mimeData() &&
				dropEvent->mimeData()->hasFormat(QString::fromLatin1(RemoteFileSystemModel::RemotePathsMimeType)))
			{
				QByteArray encoded = dropEvent->mimeData()->data(QString::fromLatin1(RemoteFileSystemModel::RemotePathsMimeType));
				QDataStream stream(&encoded, QIODevice::ReadOnly);
				QStringList remotePaths;
				stream >> remotePaths;

				QString targetRemoteDir = m_leftRemoteModel->rootPath();
				const QModelIndex proxyIdx = m_leftRemoteTreeView->indexAt(dropEvent->position().toPoint());
				if (proxyIdx.isValid())
				{
					const auto entry = m_leftRemoteModel->entryForIndex(m_leftRemoteProxy->mapToSource(proxyIdx));
					if (entry.isNavigableFolder())
					{
						targetRemoteDir = entry.path;
					}
				}

				if (remotePaths.isEmpty() == false)
				{
					startRelayTransfer(remotePaths, /*sourceIsLeft=*/false, targetRemoteDir, /*targetIsLeft=*/true);
					dropEvent->acceptProposedAction();
					return true;
				}
			}
		}
	}

	// Accept drops of remote items onto the local tree view to trigger download
	if (watched == m_localTreeView->viewport())
	{
		if (event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove)
		{
			auto* dragEvent = static_cast<QDragMoveEvent*>(event);
			if (dragEvent->mimeData() &&
				dragEvent->mimeData()->hasFormat(QString::fromLatin1(RemoteFileSystemModel::RemotePathsMimeType)))
			{
				dragEvent->acceptProposedAction();
				return true;
			}
		}
		else if (event->type() == QEvent::Drop)
		{
			auto* dropEvent = static_cast<QDropEvent*>(event);
			if (dropEvent->mimeData() &&
				dropEvent->mimeData()->hasFormat(QString::fromLatin1(RemoteFileSystemModel::RemotePathsMimeType)))
			{
				QByteArray encoded = dropEvent->mimeData()->data(QString::fromLatin1(RemoteFileSystemModel::RemotePathsMimeType));
				QDataStream stream(&encoded, QIODevice::ReadOnly);
				QStringList remotePaths;
				stream >> remotePaths;

				QString targetLocalDir = m_localCurrentPath;
				const QModelIndex idx = m_localTreeView->indexAt(dropEvent->position().toPoint());
				if (idx.isValid() && m_localModel->isDir(idx))
				{
					targetLocalDir = m_localModel->filePath(idx);
				}

				if (remotePaths.isEmpty() == false)
				{
					downloadRemotePaths(remotePaths, targetLocalDir);
					dropEvent->acceptProposedAction();
					return true;
				}
			}
		}
	}

	return QMainWindow::eventFilter(watched, event);
}



void FileManagerWindow::setupUi()
{
	setWindowTitle(fmText("Файловый менеджер", tr("File manager")));
	const bool isDark = VeyonCore::useDarkMode();
	const QString darkSuffix = isDark ? QStringLiteral("-dark") : QString();
	setWindowIcon(QIcon(QStringLiteral(":/core/document-open%1.png").arg(darkSuffix)));

	setStyleSheet(isDark
		? QStringLiteral(
			"QSplitter::handle { background-color: rgba(255, 255, 255, 0.08); border-radius: 2px; }"
			"QSplitter::handle:hover { background-color: rgba(100, 170, 255, 0.45); }"
			"QListWidget { border: 1px solid rgba(255, 255, 255, 0.10); border-radius: 8px; padding: 4px; }"
			"QListWidget::item { padding: 5px 8px; border-radius: 5px; }"
			"QListWidget::item:selected { background-color: rgba(64, 140, 255, 0.35); }"
			"QTreeView { border: 1px solid rgba(255, 255, 255, 0.10); border-radius: 8px; }"
			"QTreeView::item { padding: 3px 4px; }"
			"QLineEdit { border: 1px solid rgba(255, 255, 255, 0.14); border-radius: 6px; padding: 4px 8px; }"
			"QToolButton { padding: 4px 9px; border-radius: 6px; }"
			"QToolButton:hover { background-color: rgba(255, 255, 255, 0.10); }"
			"QWidget#fmPathBar { background-color: rgba(255, 255, 255, 0.05); border: 1px solid rgba(255, 255, 255, 0.10); border-radius: 6px; }")
		: QStringLiteral(
			"QSplitter::handle { background-color: rgba(0, 0, 0, 0.08); border-radius: 2px; }"
			"QSplitter::handle:hover { background-color: rgba(0, 110, 230, 0.35); }"
			"QListWidget { border: 1px solid rgba(0, 0, 0, 0.10); border-radius: 8px; padding: 4px; }"
			"QListWidget::item { padding: 5px 8px; border-radius: 5px; }"
			"QListWidget::item:selected { background-color: rgba(0, 110, 230, 0.16); color: palette(text); }"
			"QTreeView { border: 1px solid rgba(0, 0, 0, 0.10); border-radius: 8px; }"
			"QTreeView::item { padding: 3px 4px; }"
			"QLineEdit { border: 1px solid rgba(0, 0, 0, 0.15); border-radius: 6px; padding: 4px 8px; }"
			"QToolButton { padding: 4px 9px; border-radius: 6px; }"
			"QToolButton:hover { background-color: rgba(0, 0, 0, 0.07); }"
			"QWidget#fmPathBar { background-color: rgba(0, 0, 0, 0.03); border: 1px solid rgba(0, 0, 0, 0.10); border-radius: 6px; }"));

	auto* central = new QWidget(this);
	auto* rootLayout = new QVBoxLayout(central);
	rootLayout->setContentsMargins(14, 10, 14, 10);
	rootLayout->setSpacing(10);
	setCentralWidget(central);

	// Top action bar
	auto* topBar = new QHBoxLayout();
	topBar->setSpacing(8);

	topBar->addStretch(1);

	m_uploadBtn = new QToolButton(central);
	m_uploadBtn->setText(fmText("Загрузить →", tr("Upload →")));
	m_uploadBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	m_uploadBtn->setIcon(QIcon(QStringLiteral(":/filetransfer/distribute-files%1.png").arg(darkSuffix)));
	m_uploadBtn->setToolTip(fmText("Загрузить выбранные локальные файлы или папки в текущую удалённую папку",
								   tr("Upload selected local files or folders to the current remote folder")));
	connect(m_uploadBtn, &QToolButton::clicked, this, &FileManagerWindow::uploadSelectedLocal);
	topBar->addWidget(m_uploadBtn);

	m_downloadBtn = new QToolButton(central);
	m_downloadBtn->setText(fmText("← Скачать", tr("← Download")));
	m_downloadBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	m_downloadBtn->setIcon(QIcon(QStringLiteral(":/filetransfer/collect-files.png")));
	m_downloadBtn->setToolTip(fmText("Скачать выбранные удалённые файлы или папки в текущую папку на Mac",
									 tr("Download selected remote files to the current local folder")));
	connect(m_downloadBtn, &QToolButton::clicked, this, &FileManagerWindow::downloadSelectedRemote);
	topBar->addWidget(m_downloadBtn);

	m_newFolderBtn = new QToolButton(central);
	m_newFolderBtn->setText(fmText("Новая папка", tr("New folder")));
	m_newFolderBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	m_newFolderBtn->setIcon(QIcon(QStringLiteral(":/core/list-add.png")));
	connect(m_newFolderBtn, &QToolButton::clicked, this, &FileManagerWindow::createRemoteFolder);
	topBar->addWidget(m_newFolderBtn);

	m_refreshBtn = new QToolButton(central);
	m_refreshBtn->setIcon(style()->standardIcon(QStyle::SP_BrowserReload));
	m_refreshBtn->setToolTip(fmText("Обновить удалённые папки", tr("Refresh remote folders")));
	connect(m_refreshBtn, &QToolButton::clicked, this, [this]() {
		m_remoteModel->refresh();
		if (isLeftRemoteMode())
		{
			m_leftRemoteModel->refresh();
		}
	});
	topBar->addWidget(m_refreshBtn);

	m_showHiddenCheck = new QCheckBox(fmText("Скрытые файлы", tr("Show hidden")), central);
	connect(m_showHiddenCheck, &QCheckBox::toggled, this, [this](bool checked) {
		m_remoteModel->setShowHidden(checked);
		m_leftRemoteModel->setShowHidden(checked);
		auto filters = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::AllDirs;
		if (checked)
		{
			filters |= QDir::Hidden;
		}
		m_localModel->setFilter(filters);
	});
	topBar->addWidget(m_showHiddenCheck);

	m_toggleLocalPaneBtn = new QToolButton(central);
	m_toggleLocalPaneBtn->setText(fmText("Мой Mac", tr("Local pane")));
	m_toggleLocalPaneBtn->setCheckable(true);
	m_toggleLocalPaneBtn->setChecked(true);
	m_toggleLocalPaneBtn->setToolTip(fmText("Показать или скрыть панель локального компьютера (можно перетаскивать файлы прямо из Finder)",
											tr("Show or hide the local Mac pane (you can always drag & drop directly from Finder)")));
	connect(m_toggleLocalPaneBtn, &QToolButton::toggled, this, [this](bool visible) {
		m_localPane->setVisible(visible);
	});
	topBar->addWidget(m_toggleLocalPaneBtn);

	rootLayout->addLayout(topBar);

	// Dedicated multi-PC bar when 2+ computers are selected (keeps toolbar spacious and un-clipped)
	if (m_interfaces.size() > 1)
	{
		auto* multiBar = new QWidget(central);
		multiBar->setObjectName(QStringLiteral("fmPathBar"));
		auto* multiLayout = new QHBoxLayout(multiBar);
		multiLayout->setContentsMargins(10, 5, 10, 5);
		multiLayout->setSpacing(12);

		multiLayout->addWidget(new QLabel(fmText("Активный ПК:", tr("Active PC:")), multiBar));
		m_computerCombo = new QComboBox(multiBar);
		m_computerCombo->setMinimumWidth(200);
		for (const auto& cci : m_interfaces)
		{
			QString label = cci->computer().displayName();
			if (cci->userLoginName().isEmpty() == false)
			{
				label += QStringLiteral(" (%1)").arg(cci->userLoginName());
			}
			m_computerCombo->addItem(label);
		}
		connect(m_computerCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
				this, &FileManagerWindow::connectToComputer);
		multiLayout->addWidget(m_computerCombo);

		m_applyToAllCheck = new QCheckBox(
			fmIsRu() ? QStringLiteral("Загружать на все %1 ПК").arg(m_interfaces.size())
					 : tr("Upload to all %1 PCs").arg(m_interfaces.size()),
			multiBar);
		m_applyToAllCheck->setToolTip(
			fmText("Отправлять файлы/папки сразу на все выбранные компьютеры (относительно домашней папки).",
				   tr("Upload files/folders to all selected computers using a Home-relative path.")));
		multiLayout->addWidget(m_applyToAllCheck);

		m_downloadFromAllCheck = new QCheckBox(
			fmIsRu() ? QStringLiteral("Скачивать со всех %1 ПК").arg(m_interfaces.size())
					 : tr("Download from all %1 PCs").arg(m_interfaces.size()),
			multiBar);
		m_downloadFromAllCheck->setToolTip(
			fmText("Скачивать выбранные файлы/папки одновременно со всех выбранных компьютеров (по тому же пути).",
				   tr("Download the selected files/folders from all selected computers simultaneously.")));
		multiLayout->addWidget(m_downloadFromAllCheck);

		m_groupByComputerCheck = new QCheckBox(
			fmText("По подпапкам ПК", tr("Group by PC")),
			multiBar);
		m_groupByComputerCheck->setChecked(true);
		m_groupByComputerCheck->setEnabled(false);
		m_groupByComputerCheck->setToolTip(
			fmText("Если включено — каждый ПК сохраняется в свою подпапку по имени компьютера. Если выключено — всё сливается в одну папку.",
				   tr("When enabled, each PC is saved into its own subfolder named after the computer. When unchecked, files are merged into one folder.")));
		connect(m_downloadFromAllCheck, &QCheckBox::toggled, this, [this](bool checked) {
			m_groupByComputerCheck->setEnabled(checked);
			m_bufferedPeerEntries.clear();
			m_primaryLoadedDirs.clear();
			m_mergedEntryPeers.clear();
			m_peerRequestTargetDir.clear();
			if (checked)
			{
				ensurePeerClients();
			}
			const QString primaryName = m_activeInterface ? m_activeInterface->computer().displayName() : QString{};
			m_remoteModel->setMergeMode(checked, primaryName);
		});
		multiLayout->addWidget(m_groupByComputerCheck);

		multiLayout->addStretch(1);
		rootLayout->addWidget(multiBar);
	}

	// Error banner
	m_errorBanner = new QLabel(central);
	m_errorBanner->setWordWrap(true);
	m_errorBanner->setVisible(false);
	m_errorBanner->setStyleSheet(
		QStringLiteral("QLabel { background-color: rgba(220, 53, 69, 0.15); border: 1px solid rgba(220, 53, 69, 0.45); "
					   "border-radius: 6px; padding: 6px 10px; }"));
	rootLayout->addWidget(m_errorBanner);

	// Main dual-pane splitter
	m_mainSplitter = new QSplitter(Qt::Horizontal, central);
	m_mainSplitter->setHandleWidth(6);
	m_mainSplitter->setChildrenCollapsible(false);

	// --- LEFT PANE (LOCAL MAC OR SECOND REMOTE PC) ---
	m_localPane = new QWidget(m_mainSplitter);
	auto* localLayout = new QVBoxLayout(m_localPane);
	localLayout->setContentsMargins(0, 0, 6, 0);
	localLayout->setSpacing(6);

	auto* localHeader = new QHBoxLayout();
	localHeader->setSpacing(6);
	QFont boldFont = font();
	boldFont.setBold(true);

	if (m_interfaces.size() > 1)
	{
		m_leftSourceCombo = new QComboBox(m_localPane);
		m_leftSourceCombo->setMinimumWidth(180);
		m_leftSourceCombo->setMaximumWidth(280);
		m_leftSourceCombo->setToolTip(fmText("Выберите «Мой Mac» или другой ученический ПК для перетаскивания файлов между ноутбуками",
											 tr("Choose 'This Mac' or another student PC to drag & drop files between laptops")));
		m_leftSourceCombo->addItem(style()->standardIcon(QStyle::SP_DirHomeIcon),
								   fmText("Мой Mac", tr("This Mac")), -1);
		for (int i = 0; i < m_interfaces.size(); ++i)
		{
			const auto& cci = m_interfaces.at(i);
			QString label = cci->computer().displayName();
			if (cci->userLoginName().isEmpty() == false)
			{
				label += QStringLiteral(" (%1)").arg(cci->userLoginName());
			}
			m_leftSourceCombo->addItem(style()->standardIcon(QStyle::SP_DesktopIcon), label, i);
		}
		connect(m_leftSourceCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
				this, &FileManagerWindow::setLeftSourceIndex);
		localHeader->addWidget(m_leftSourceCombo);
	}
	else
	{
		auto* localTitle = new QLabel(fmText("Этот компьютер", tr("This computer")), m_localPane);
		localTitle->setFont(boldFont);
		localHeader->addWidget(localTitle);
	}

	m_leftRemoteBackBtn = new QToolButton(m_localPane);
	m_leftRemoteBackBtn->setIcon(QIcon(QStringLiteral(":/core/go-previous%1.png").arg(darkSuffix)));
	m_leftRemoteBackBtn->setToolTip(fmText("Назад", tr("Back")));
	m_leftRemoteBackBtn->setEnabled(false);
	m_leftRemoteBackBtn->setVisible(false);
	connect(m_leftRemoteBackBtn, &QToolButton::clicked, this, &FileManagerWindow::navigateLeftRemoteBack);
	localHeader->addWidget(m_leftRemoteBackBtn);

	m_leftRemoteForwardBtn = new QToolButton(m_localPane);
	m_leftRemoteForwardBtn->setIcon(QIcon(QStringLiteral(":/core/go-next%1.png").arg(darkSuffix)));
	m_leftRemoteForwardBtn->setToolTip(fmText("Вперёд", tr("Forward")));
	m_leftRemoteForwardBtn->setEnabled(false);
	m_leftRemoteForwardBtn->setVisible(false);
	connect(m_leftRemoteForwardBtn, &QToolButton::clicked, this, &FileManagerWindow::navigateLeftRemoteForward);
	localHeader->addWidget(m_leftRemoteForwardBtn);

	m_leftRemoteUpBtn = new QToolButton(m_localPane);
	m_leftRemoteUpBtn->setIcon(QIcon(QStringLiteral(":/core/go-up%1.png").arg(darkSuffix)));
	m_leftRemoteUpBtn->setToolTip(fmText("На уровень вверх", tr("Parent folder")));
	m_leftRemoteUpBtn->setVisible(false);
	connect(m_leftRemoteUpBtn, &QToolButton::clicked, this, &FileManagerWindow::navigateLeftRemoteUp);
	localHeader->addWidget(m_leftRemoteUpBtn);

	localHeader->addStretch(1);

	m_leftRemoteFilterEdit = new QLineEdit(m_localPane);
	m_leftRemoteFilterEdit->setPlaceholderText(fmText("Фильтр…", tr("Filter…")));
	m_leftRemoteFilterEdit->setClearButtonEnabled(true);
	m_leftRemoteFilterEdit->setMaximumWidth(160);
	m_leftRemoteFilterEdit->setVisible(false);
	connect(m_leftRemoteFilterEdit, &QLineEdit::textChanged, this, [this](const QString& text) {
		m_leftRemoteProxy->setFilterFixedString(text);
	});
	localHeader->addWidget(m_leftRemoteFilterEdit);

	m_localUpBtn = new QToolButton(m_localPane);
	m_localUpBtn->setIcon(QIcon(QStringLiteral(":/core/go-up%1.png").arg(darkSuffix)));
	m_localUpBtn->setToolTip(fmText("На уровень вверх", tr("Parent folder")));
	connect(m_localUpBtn, &QToolButton::clicked, this, &FileManagerWindow::navigateLocalUp);
	localHeader->addWidget(m_localUpBtn);
	localLayout->addLayout(localHeader);

	m_leftStack = new QStackedWidget(m_localPane);

	// Page 0: Local Mac
	auto* localPage = new QWidget(m_leftStack);
	auto* localPageLayout = new QVBoxLayout(localPage);
	localPageLayout->setContentsMargins(0, 0, 0, 0);
	localPageLayout->setSpacing(6);

	// Fixed-height path bar row matching remote breadcrumb height so both trees align pixel-for-pixel
	m_localPathEdit = new QLineEdit(localPage);
	m_localPathEdit->setFixedHeight(30);
	connect(m_localPathEdit, &QLineEdit::returnPressed, this, [this]() {
		const auto p = m_localPathEdit->text().trimmed();
		if (QFileInfo(p).isDir())
		{
			navigateLocal(p);
		}
	});
	localPageLayout->addWidget(m_localPathEdit);

	auto* localSplitter = new QSplitter(Qt::Horizontal, localPage);
	localSplitter->setHandleWidth(5);
	localSplitter->setChildrenCollapsible(false);
	m_localSidebar = new QListWidget(localSplitter);
	m_localSidebar->setMinimumWidth(155);
	m_localSidebar->setMaximumWidth(195);
	m_localSidebar->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	m_localSidebar->setIconSize(QSize(16, 16));
	m_localSidebar->setSpacing(1);
	connect(m_localSidebar, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
		if (item)
		{
			navigateLocal(item->data(Qt::UserRole).toString());
		}
	});

	m_localTreeView = new QTreeView(localSplitter);
	m_localTreeView->setAlternatingRowColors(true);
	m_localTreeView->setSortingEnabled(true);
	m_localTreeView->sortByColumn(0, Qt::AscendingOrder);
	m_localTreeView->setUniformRowHeights(true);
	m_localTreeView->setIconSize(QSize(16, 16));
	m_localTreeView->setExpandsOnDoubleClick(false);
	m_localTreeView->setSelectionMode(QAbstractItemView::ExtendedSelection);
	m_localTreeView->setDragEnabled(true);
	m_localTreeView->setAcceptDrops(true);
	m_localTreeView->setDropIndicatorShown(true);
	m_localTreeView->setDragDropMode(QAbstractItemView::DragDrop);
	m_localTreeView->setContextMenuPolicy(Qt::CustomContextMenu);
	m_localTreeView->viewport()->installEventFilter(this);

	connect(m_localTreeView, &QTreeView::doubleClicked, this, [this](const QModelIndex& idx) {
		if (m_localModel->isDir(idx))
		{
			const QString path = m_localModel->filePath(idx);
#ifdef Q_OS_MACOS
			if (path.endsWith(QStringLiteral(".app"), Qt::CaseInsensitive) == false)
			{
				navigateLocal(path);
			}
#else
			navigateLocal(path);
#endif
		}
	});
	connect(m_localTreeView, &QWidget::customContextMenuRequested, this, &FileManagerWindow::showLocalContextMenu);

	localSplitter->addWidget(m_localSidebar);
	localSplitter->addWidget(m_localTreeView);
	localSplitter->setStretchFactor(0, 0);
	localSplitter->setStretchFactor(1, 1);
	localSplitter->setSizes({168, 520});
	localPageLayout->addWidget(localSplitter, 1);
	m_leftStack->addWidget(localPage);

	// Page 1: Second Remote PC (PC-to-PC drag & drop)
	auto* leftRemotePage = new QWidget(m_leftStack);
	auto* leftRemotePageLayout = new QVBoxLayout(leftRemotePage);
	leftRemotePageLayout->setContentsMargins(0, 0, 0, 0);
	leftRemotePageLayout->setSpacing(6);

	m_leftRemoteBreadcrumbBar = new QWidget(leftRemotePage);
	m_leftRemoteBreadcrumbBar->setObjectName(QStringLiteral("fmPathBar"));
	m_leftRemoteBreadcrumbBar->setFixedHeight(30);
	m_leftRemoteBreadcrumbLayout = new QHBoxLayout(m_leftRemoteBreadcrumbBar);
	m_leftRemoteBreadcrumbLayout->setContentsMargins(6, 0, 6, 0);
	m_leftRemoteBreadcrumbLayout->setSpacing(2);
	m_leftRemoteBreadcrumbLayout->addStretch(1);
	leftRemotePageLayout->addWidget(m_leftRemoteBreadcrumbBar);

	auto* leftRemoteSplitter = new QSplitter(Qt::Horizontal, leftRemotePage);
	leftRemoteSplitter->setHandleWidth(5);
	leftRemoteSplitter->setChildrenCollapsible(false);
	m_leftRemoteSidebar = new QListWidget(leftRemoteSplitter);
	m_leftRemoteSidebar->setMinimumWidth(155);
	m_leftRemoteSidebar->setMaximumWidth(195);
	m_leftRemoteSidebar->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	m_leftRemoteSidebar->setIconSize(QSize(16, 16));
	m_leftRemoteSidebar->setSpacing(1);
	connect(m_leftRemoteSidebar, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
		if (item)
		{
			navigateLeftRemote(item->data(Qt::UserRole).toString());
		}
	});

	m_leftRemoteTreeView = new QTreeView(leftRemoteSplitter);
	m_leftRemoteTreeView->setAlternatingRowColors(true);
	m_leftRemoteTreeView->setSortingEnabled(true);
	m_leftRemoteTreeView->sortByColumn(RemoteFileSystemModel::NameColumn, Qt::AscendingOrder);
	m_leftRemoteTreeView->setUniformRowHeights(true);
	m_leftRemoteTreeView->setIconSize(QSize(16, 16));
	m_leftRemoteTreeView->setExpandsOnDoubleClick(false);
	m_leftRemoteTreeView->setSelectionMode(QAbstractItemView::ExtendedSelection);
	m_leftRemoteTreeView->setDragEnabled(true);
	m_leftRemoteTreeView->setAcceptDrops(true);
	m_leftRemoteTreeView->setDropIndicatorShown(true);
	m_leftRemoteTreeView->setDragDropMode(QAbstractItemView::DragDrop);
	m_leftRemoteTreeView->setDefaultDropAction(Qt::CopyAction);
	m_leftRemoteTreeView->setContextMenuPolicy(Qt::CustomContextMenu);
	m_leftRemoteTreeView->viewport()->installEventFilter(this);

	connect(m_leftRemoteTreeView, &QTreeView::doubleClicked, this, [this](const QModelIndex& proxyIdx) {
		const auto entry = m_leftRemoteModel->entryForIndex(m_leftRemoteProxy->mapToSource(proxyIdx));
		if (entry.isNavigableFolder())
		{
			navigateLeftRemote(entry.path);
		}
		else if (entry.path.isEmpty() == false)
		{
			m_leftRemoteClient->requestOpenEntry(entry.path, false);
		}
	});
	connect(m_leftRemoteTreeView, &QWidget::customContextMenuRequested, this, &FileManagerWindow::showLeftRemoteContextMenu);

	leftRemoteSplitter->addWidget(m_leftRemoteSidebar);
	leftRemoteSplitter->addWidget(m_leftRemoteTreeView);
	leftRemoteSplitter->setStretchFactor(0, 0);
	leftRemoteSplitter->setStretchFactor(1, 1);
	leftRemoteSplitter->setSizes({168, 520});
	leftRemotePageLayout->addWidget(leftRemoteSplitter, 1);
	m_leftStack->addWidget(leftRemotePage);

	localLayout->addWidget(m_leftStack, 1);

	// --- RIGHT PANE (REMOTE) ---
	m_remotePane = new QWidget(m_mainSplitter);
	auto* remoteLayout = new QVBoxLayout(m_remotePane);
	remoteLayout->setContentsMargins(6, 0, 0, 0);
	remoteLayout->setSpacing(6);

	auto* remoteHeader = new QHBoxLayout();
	remoteHeader->setSpacing(6);
	auto* remoteTitle = new QLabel(fmText("Удалённый компьютер", tr("Remote computer")), m_remotePane);
	remoteTitle->setFont(boldFont);
	remoteHeader->addWidget(remoteTitle);

	m_remoteBackBtn = new QToolButton(m_remotePane);
	m_remoteBackBtn->setIcon(QIcon(QStringLiteral(":/core/go-previous%1.png").arg(darkSuffix)));
	m_remoteBackBtn->setToolTip(fmText("Назад", tr("Back")));
	m_remoteBackBtn->setEnabled(false);
	connect(m_remoteBackBtn, &QToolButton::clicked, this, &FileManagerWindow::navigateRemoteBack);
	remoteHeader->addWidget(m_remoteBackBtn);

	m_remoteForwardBtn = new QToolButton(m_remotePane);
	m_remoteForwardBtn->setIcon(QIcon(QStringLiteral(":/core/go-next%1.png").arg(darkSuffix)));
	m_remoteForwardBtn->setToolTip(fmText("Вперёд", tr("Forward")));
	m_remoteForwardBtn->setEnabled(false);
	connect(m_remoteForwardBtn, &QToolButton::clicked, this, &FileManagerWindow::navigateRemoteForward);
	remoteHeader->addWidget(m_remoteForwardBtn);

	m_remoteUpBtn = new QToolButton(m_remotePane);
	m_remoteUpBtn->setIcon(QIcon(QStringLiteral(":/core/go-up%1.png").arg(darkSuffix)));
	m_remoteUpBtn->setToolTip(fmText("На уровень вверх", tr("Parent folder")));
	connect(m_remoteUpBtn, &QToolButton::clicked, this, &FileManagerWindow::navigateRemoteUp);
	remoteHeader->addWidget(m_remoteUpBtn);

	remoteHeader->addStretch(1);

	m_remoteFilterEdit = new QLineEdit(m_remotePane);
	m_remoteFilterEdit->setPlaceholderText(fmText("Фильтр…", tr("Filter remote files...")));
	m_remoteFilterEdit->setClearButtonEnabled(true);
	m_remoteFilterEdit->setMaximumWidth(210);
	connect(m_remoteFilterEdit, &QLineEdit::textChanged, this, [this](const QString& text) {
		m_remoteProxy->setFilterFixedString(text);
	});
	remoteHeader->addWidget(m_remoteFilterEdit);
	remoteLayout->addLayout(remoteHeader);

	// Remote breadcrumbs (fixed 30px height to align cleanly with local path bar)
	m_remoteBreadcrumbBar = new QWidget(m_remotePane);
	m_remoteBreadcrumbBar->setObjectName(QStringLiteral("fmPathBar"));
	m_remoteBreadcrumbBar->setFixedHeight(30);
	m_remoteBreadcrumbLayout = new QHBoxLayout(m_remoteBreadcrumbBar);
	m_remoteBreadcrumbLayout->setContentsMargins(6, 0, 6, 0);
	m_remoteBreadcrumbLayout->setSpacing(2);
	m_remoteBreadcrumbLayout->addStretch(1);
	remoteLayout->addWidget(m_remoteBreadcrumbBar);

	auto* remoteSplitter = new QSplitter(Qt::Horizontal, m_remotePane);
	remoteSplitter->setHandleWidth(5);
	remoteSplitter->setChildrenCollapsible(false);
	m_remoteSidebar = new QListWidget(remoteSplitter);
	m_remoteSidebar->setMinimumWidth(155);
	m_remoteSidebar->setMaximumWidth(195);
	m_remoteSidebar->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	m_remoteSidebar->setIconSize(QSize(16, 16));
	m_remoteSidebar->setSpacing(1);
	connect(m_remoteSidebar, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
		if (item)
		{
			navigateRemote(item->data(Qt::UserRole).toString());
		}
	});

	m_remoteTreeView = new QTreeView(remoteSplitter);
	m_remoteTreeView->setAlternatingRowColors(true);
	m_remoteTreeView->setSortingEnabled(true);
	m_remoteTreeView->sortByColumn(RemoteFileSystemModel::NameColumn, Qt::AscendingOrder);
	m_remoteTreeView->setUniformRowHeights(true);
	m_remoteTreeView->setIconSize(QSize(16, 16));
	m_remoteTreeView->setExpandsOnDoubleClick(false);
	m_remoteTreeView->setSelectionMode(QAbstractItemView::ExtendedSelection);
	m_remoteTreeView->setDragEnabled(true);
	m_remoteTreeView->setAcceptDrops(true);
	m_remoteTreeView->setDropIndicatorShown(true);
	m_remoteTreeView->setDragDropMode(QAbstractItemView::DragDrop);
	m_remoteTreeView->setDefaultDropAction(Qt::CopyAction);
	m_remoteTreeView->setContextMenuPolicy(Qt::CustomContextMenu);
	m_remoteTreeView->viewport()->installEventFilter(this);

	connect(m_remoteTreeView, &QTreeView::doubleClicked, this, [this](const QModelIndex& proxyIdx) {
		const auto entry = m_remoteModel->entryForIndex(m_remoteProxy->mapToSource(proxyIdx));
		if (entry.isNavigableFolder())
		{
			navigateRemote(entry.path);
		}
		else if (entry.path.isEmpty() == false)
		{
			m_remoteClient->requestOpenEntry(entry.path, false);
		}
	});
	connect(m_remoteTreeView, &QWidget::customContextMenuRequested, this, &FileManagerWindow::showRemoteContextMenu);

	remoteSplitter->addWidget(m_remoteSidebar);
	remoteSplitter->addWidget(m_remoteTreeView);
	remoteSplitter->setStretchFactor(0, 0);
	remoteSplitter->setStretchFactor(1, 1);
	remoteSplitter->setSizes({168, 520});
	remoteLayout->addWidget(remoteSplitter, 1);

	m_mainSplitter->addWidget(m_localPane);
	m_mainSplitter->addWidget(m_remotePane);
	m_mainSplitter->setStretchFactor(0, 1);
	m_mainSplitter->setStretchFactor(1, 1);
	rootLayout->addWidget(m_mainSplitter, 1);

	// Bottom transfer progress bar (shown when active)
	m_transferBar = new QWidget(central);
	m_transferBar->setVisible(false);
	auto* transferLayout = new QHBoxLayout(m_transferBar);
	transferLayout->setContentsMargins(0, 2, 0, 0);
	transferLayout->setSpacing(8);
	m_transferLabel = new QLabel(m_transferBar);
	m_transferProgress = new QProgressBar(m_transferBar);
	m_transferProgress->setRange(0, 100);
	m_cancelTransferBtn = new QPushButton(fmText("Отмена", tr("Cancel")), m_transferBar);
	connect(m_cancelTransferBtn, &QPushButton::clicked, this, [this]() {
		m_downloadQueue.clear();
		m_downloadInProgress = false;
		m_downloadJobIndex = 0;
		m_downloadJobTotal = 0;
		clearRelayState();
		clearStagedDownloadState();
		if (auto* t = m_plugin->fileTransferController(); t && t->isRunning())
		{
			t->stop();
		}
		if (auto* c = m_plugin->fileCollectController(); c && c->isRunning())
		{
			c->stop();
		}
		setTransferBusy(false);
	});
	transferLayout->addWidget(m_transferLabel);
	transferLayout->addWidget(m_transferProgress, 1);
	transferLayout->addWidget(m_cancelTransferBtn);
	rootLayout->addWidget(m_transferBar);

	// Status bar
	m_statusLabel = new QLabel(fmText("Готово", tr("Ready")), this);
	statusBar()->addWidget(m_statusLabel, 1);
}



void FileManagerWindow::connectToComputer(int index)
{
	if (index < 0 || index >= m_interfaces.size())
	{
		return;
	}

	hideErrorBanner();
	m_backHistory.clear();
	m_forwardHistory.clear();
	m_remoteBackBtn->setEnabled(false);
	m_remoteForwardBtn->setEnabled(false);
	m_initialRemoteNavDone = false;

	m_activeInterface = m_interfaces.at(index);
	setWindowTitle(fmText("Файловый менеджер — ", tr("File manager — ")) + m_activeInterface->computer().displayName());

	m_bufferedPeerEntries.clear();
	m_primaryLoadedDirs.clear();
	m_mergedEntryPeers.clear();
	m_peerRequestTargetDir.clear();
	if (m_downloadFromAllCheck && m_downloadFromAllCheck->isChecked())
	{
		m_remoteModel->setMergeMode(true, m_activeInterface->computer().displayName());
	}

	m_remoteClient->setComputerControlInterface(m_activeInterface);
	m_remoteClient->requestStandardPaths();
}



bool FileManagerWindow::isLeftRemoteMode() const
{
	return m_leftStack && m_leftStack->currentIndex() == 1 && m_leftRemoteInterface.isNull() == false;
}



void FileManagerWindow::setLeftSourceIndex(int comboIndex)
{
	if (m_leftSourceCombo == nullptr || m_leftStack == nullptr)
	{
		return;
	}

	const int interfaceIndex = m_leftSourceCombo->itemData(comboIndex).toInt();
	const bool remoteMode = (interfaceIndex >= 0 && interfaceIndex < m_interfaces.size());

	m_leftStack->setCurrentIndex(remoteMode ? 1 : 0);
	m_localUpBtn->setVisible(remoteMode == false);
	m_leftRemoteBackBtn->setVisible(remoteMode);
	m_leftRemoteForwardBtn->setVisible(remoteMode);
	m_leftRemoteUpBtn->setVisible(remoteMode);
	m_leftRemoteFilterEdit->setVisible(remoteMode);

	if (remoteMode)
	{
		connectLeftRemoteComputer(interfaceIndex);
	}
	else
	{
		m_leftRemoteInterface.reset();
	}

	updateTransferButtonLabels();
}



void FileManagerWindow::connectLeftRemoteComputer(int interfaceIndex)
{
	if (interfaceIndex < 0 || interfaceIndex >= m_interfaces.size())
	{
		return;
	}

	hideErrorBanner();
	m_leftBackHistory.clear();
	m_leftForwardHistory.clear();
	m_leftRemoteBackBtn->setEnabled(false);
	m_leftRemoteForwardBtn->setEnabled(false);
	m_initialLeftRemoteNavDone = false;

	m_leftRemoteInterface = m_interfaces.at(interfaceIndex);
	m_leftRemoteClient->setComputerControlInterface(m_leftRemoteInterface);
	m_leftRemoteClient->requestStandardPaths();
}



void FileManagerWindow::updateTransferButtonLabels()
{
	if (isLeftRemoteMode())
	{
		m_uploadBtn->setText(fmText("Копировать →", tr("Copy →")));
		m_uploadBtn->setToolTip(fmText("Скопировать выбранные файлы или папки с левого ПК на правый ПК (через временную папку на Mac)",
									   tr("Copy selected files or folders from the left PC to the right PC (relayed via a temporary folder on this Mac)")));
		m_downloadBtn->setText(fmText("← Копировать", tr("← Copy")));
		m_downloadBtn->setToolTip(fmText("Скопировать выбранные файлы или папки с правого ПК на левый ПК (через временную папку на Mac)",
										 tr("Copy selected files or folders from the right PC to the left PC (relayed via a temporary folder on this Mac)")));
	}
	else
	{
		m_uploadBtn->setText(fmText("Загрузить →", tr("Upload →")));
		m_uploadBtn->setToolTip(fmText("Загрузить выбранные локальные файлы или папки в текущую удалённую папку",
									   tr("Upload selected local files or folders to the current remote folder")));
		m_downloadBtn->setText(fmText("← Скачать", tr("← Download")));
		m_downloadBtn->setToolTip(fmText("Скачать выбранные удалённые файлы или папки в текущую папку на Mac",
										 tr("Download selected remote files to the current local folder")));
	}
}



void FileManagerWindow::navigateLeftRemote(const QString& path, bool recordHistory)
{
	if (path.isEmpty())
	{
		return;
	}

	const QString current = m_leftRemoteModel->rootPath();
	if (recordHistory && current.isEmpty() == false && current != path)
	{
		m_leftBackHistory.push(current);
		m_leftForwardHistory.clear();
		m_leftRemoteBackBtn->setEnabled(true);
		m_leftRemoteForwardBtn->setEnabled(false);
	}

	hideErrorBanner();
	m_leftRemoteFilterEdit->clear();
	m_leftRemoteModel->setRootPath(path);
}



void FileManagerWindow::navigateLeftRemoteBack()
{
	if (m_leftBackHistory.isEmpty())
	{
		return;
	}
	const QString current = m_leftRemoteModel->rootPath();
	if (current.isEmpty() == false)
	{
		m_leftForwardHistory.push(current);
	}
	const QString prev = m_leftBackHistory.pop();
	m_leftRemoteBackBtn->setEnabled(m_leftBackHistory.isEmpty() == false);
	m_leftRemoteForwardBtn->setEnabled(m_leftForwardHistory.isEmpty() == false);
	navigateLeftRemote(prev, false);
}



void FileManagerWindow::navigateLeftRemoteForward()
{
	if (m_leftForwardHistory.isEmpty())
	{
		return;
	}
	const QString current = m_leftRemoteModel->rootPath();
	if (current.isEmpty() == false)
	{
		m_leftBackHistory.push(current);
	}
	const QString next = m_leftForwardHistory.pop();
	m_leftRemoteBackBtn->setEnabled(m_leftBackHistory.isEmpty() == false);
	m_leftRemoteForwardBtn->setEnabled(m_leftForwardHistory.isEmpty() == false);
	navigateLeftRemote(next, false);
}



void FileManagerWindow::navigateLeftRemoteUp()
{
	const QString parent = RemoteFileSystemClient::parentPath(m_leftRemoteModel->rootPath(), m_leftRemoteStdPaths);
	if (parent.isEmpty() == false)
	{
		navigateLeftRemote(parent);
	}
}



void FileManagerWindow::updateLeftRemoteBreadcrumbs(const QString& path)
{
	while (m_leftRemoteBreadcrumbLayout->count() > 0)
	{
		auto* item = m_leftRemoteBreadcrumbLayout->takeAt(0);
		if (auto* w = item->widget())
		{
			w->deleteLater();
		}
		delete item;
	}

	const auto segments = RemoteFileSystemClient::breadcrumbSegments(path, m_leftRemoteStdPaths);
	for (int i = 0; i < segments.size(); ++i)
	{
		if (i > 0)
		{
			m_leftRemoteBreadcrumbLayout->addWidget(new QLabel(QStringLiteral("▸"), m_leftRemoteBreadcrumbBar));
		}
		const auto& seg = segments.at(i);
		auto* btn = new QToolButton(m_leftRemoteBreadcrumbBar);
		btn->setText(seg.first);
		btn->setAutoRaise(true);
		if (i == segments.size() - 1)
		{
			QFont f = btn->font();
			f.setBold(true);
			btn->setFont(f);
		}
		const QString fullPath = seg.second;
		connect(btn, &QToolButton::clicked, this, [this, fullPath]() {
			navigateLeftRemote(fullPath);
		});
		m_leftRemoteBreadcrumbLayout->addWidget(btn);
	}

	m_leftRemoteBreadcrumbLayout->addStretch(1);
}



void FileManagerWindow::updateLeftRemoteSidebar()
{
	m_leftRemoteSidebar->clear();
	QFileIconProvider icons;
	const auto folderIcon = icons.icon(QFileIconProvider::Folder);
	const auto homeIcon = style()->standardIcon(QStyle::SP_DirHomeIcon);
	const auto appIcon = style()->standardIcon(QStyle::SP_DesktopIcon);
	const auto driveIcon = style()->standardIcon(QStyle::SP_DriveHDIcon);

	auto addPlace = [this](const QString& title, const QString& path, const QIcon& icon) {
		if (path.isEmpty())
		{
			return;
		}
		auto* item = new QListWidgetItem(icon, title, m_leftRemoteSidebar);
		item->setData(Qt::UserRole, path);
	};

	addPlace(fmText("Домой", tr("Home")), m_leftRemoteStdPaths.home, homeIcon);
	addPlace(fmText("Рабочий стол", tr("Desktop")), m_leftRemoteStdPaths.desktop, folderIcon);
	addPlace(fmText("Документы", tr("Documents")), m_leftRemoteStdPaths.documents, folderIcon);
	addPlace(fmText("Загрузки", tr("Downloads")), m_leftRemoteStdPaths.downloads, folderIcon);
	addPlace(m_leftRemoteStdPaths.isWindows ? QStringLiteral("Program Files") : fmText("Программы", tr("Applications")),
			 m_leftRemoteStdPaths.applications, appIcon);
	if (m_leftRemoteStdPaths.applicationsX86.isEmpty() == false)
	{
		addPlace(QStringLiteral("Program Files (x86)"), m_leftRemoteStdPaths.applicationsX86, appIcon);
	}

	if (m_leftRemoteStdPaths.isWindows)
	{
		addPlace(fmText("Этот компьютер", tr("This PC")), RemoteFileSystem::virtualDrivesPath(), driveIcon);
		for (const auto& drive : m_leftRemoteStdPaths.drives)
		{
			const QString label = drive.endsWith(QLatin1Char('/')) ? drive.left(drive.size() - 1) : drive;
			addPlace(label, drive, driveIcon);
		}
	}
	else
	{
		addPlace(fmText("Корень (/)", tr("Root (/)")), m_leftRemoteStdPaths.root, driveIcon);
	}
}



void FileManagerWindow::navigateLocal(const QString& path)
{
	if (path.isEmpty() || QFileInfo(path).isDir() == false)
	{
		return;
	}

	m_localCurrentPath = QDir::cleanPath(path);
	m_localPathEdit->setText(m_localCurrentPath);
	const auto idx = m_localModel->index(m_localCurrentPath);
	m_localTreeView->setRootIndex(idx);
}



void FileManagerWindow::navigateLocalUp()
{
	QDir dir(m_localCurrentPath);
	if (dir.cdUp())
	{
		navigateLocal(dir.absolutePath());
	}
}



void FileManagerWindow::updateLocalSidebar()
{
	m_localSidebar->clear();
	QFileIconProvider icons;
	const auto folderIcon = icons.icon(QFileIconProvider::Folder);
	const auto homeIcon = style()->standardIcon(QStyle::SP_DirHomeIcon);
	const auto appIcon = style()->standardIcon(QStyle::SP_DesktopIcon);
	const auto driveIcon = style()->standardIcon(QStyle::SP_DriveHDIcon);

	auto addPlace = [this](const QString& title, const QString& path, const QIcon& icon) {
		if (path.isEmpty() || QFileInfo::exists(path) == false)
		{
			return;
		}
		auto* item = new QListWidgetItem(icon, title, m_localSidebar);
		item->setData(Qt::UserRole, path);
	};

	addPlace(fmText("Домой", tr("Home")), QDir::homePath(), homeIcon);
	addPlace(fmText("Рабочий стол", tr("Desktop")), QStandardPaths::writableLocation(QStandardPaths::DesktopLocation), folderIcon);
	addPlace(fmText("Документы", tr("Documents")), QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation), folderIcon);
	addPlace(fmText("Загрузки", tr("Downloads")), QStandardPaths::writableLocation(QStandardPaths::DownloadLocation), folderIcon);
#ifdef Q_OS_MACOS
	addPlace(fmText("Программы", tr("Applications")), QStringLiteral("/Applications"), appIcon);
#endif
	addPlace(fmText("Корень (/)", tr("Root (/)")), QDir::rootPath(), driveIcon);
}



void FileManagerWindow::navigateRemote(const QString& path, bool recordHistory)
{
	if (path.isEmpty())
	{
		return;
	}

	const QString current = m_remoteModel->rootPath();
	if (recordHistory && current.isEmpty() == false && current != path)
	{
		m_backHistory.push(current);
		m_forwardHistory.clear();
		m_remoteBackBtn->setEnabled(true);
		m_remoteForwardBtn->setEnabled(false);
	}

	hideErrorBanner();
	m_remoteFilterEdit->clear();
	m_remoteModel->setRootPath(path);
}



void FileManagerWindow::navigateRemoteBack()
{
	if (m_backHistory.isEmpty())
	{
		return;
	}
	const QString current = m_remoteModel->rootPath();
	if (current.isEmpty() == false)
	{
		m_forwardHistory.push(current);
	}
	const QString prev = m_backHistory.pop();
	m_remoteBackBtn->setEnabled(m_backHistory.isEmpty() == false);
	m_remoteForwardBtn->setEnabled(m_forwardHistory.isEmpty() == false);
	navigateRemote(prev, false);
}



void FileManagerWindow::navigateRemoteForward()
{
	if (m_forwardHistory.isEmpty())
	{
		return;
	}
	const QString current = m_remoteModel->rootPath();
	if (current.isEmpty() == false)
	{
		m_backHistory.push(current);
	}
	const QString next = m_forwardHistory.pop();
	m_remoteBackBtn->setEnabled(m_backHistory.isEmpty() == false);
	m_remoteForwardBtn->setEnabled(m_forwardHistory.isEmpty() == false);
	navigateRemote(next, false);
}



void FileManagerWindow::navigateRemoteUp()
{
	const QString parent = RemoteFileSystemClient::parentPath(m_remoteModel->rootPath(), m_remoteStdPaths);
	if (parent.isEmpty() == false)
	{
		navigateRemote(parent);
	}
}



void FileManagerWindow::updateRemoteBreadcrumbs(const QString& path)
{
	while (m_remoteBreadcrumbLayout->count() > 0)
	{
		auto* item = m_remoteBreadcrumbLayout->takeAt(0);
		if (auto* w = item->widget())
		{
			w->deleteLater();
		}
		delete item;
	}

	const auto segments = RemoteFileSystemClient::breadcrumbSegments(path, m_remoteStdPaths);
	for (int i = 0; i < segments.size(); ++i)
	{
		if (i > 0)
		{
			m_remoteBreadcrumbLayout->addWidget(new QLabel(QStringLiteral("▸"), m_remoteBreadcrumbBar));
		}
		const auto& seg = segments.at(i);
		auto* btn = new QToolButton(m_remoteBreadcrumbBar);
		btn->setText(seg.first);
		btn->setAutoRaise(true);
		if (i == segments.size() - 1)
		{
			QFont f = btn->font();
			f.setBold(true);
			btn->setFont(f);
		}
		const QString fullPath = seg.second;
		connect(btn, &QToolButton::clicked, this, [this, fullPath]() {
			navigateRemote(fullPath);
		});
		m_remoteBreadcrumbLayout->addWidget(btn);
	}

	m_remoteBreadcrumbLayout->addStretch(1);
}



void FileManagerWindow::updateRemoteSidebar()
{
	m_remoteSidebar->clear();
	QFileIconProvider icons;
	const auto folderIcon = icons.icon(QFileIconProvider::Folder);
	const auto homeIcon = style()->standardIcon(QStyle::SP_DirHomeIcon);
	const auto appIcon = style()->standardIcon(QStyle::SP_DesktopIcon);
	const auto driveIcon = style()->standardIcon(QStyle::SP_DriveHDIcon);

	auto addPlace = [this](const QString& title, const QString& path, const QIcon& icon) {
		if (path.isEmpty())
		{
			return;
		}
		auto* item = new QListWidgetItem(icon, title, m_remoteSidebar);
		item->setData(Qt::UserRole, path);
	};

	addPlace(fmText("Домой", tr("Home")), m_remoteStdPaths.home, homeIcon);
	addPlace(fmText("Рабочий стол", tr("Desktop")), m_remoteStdPaths.desktop, folderIcon);
	addPlace(fmText("Документы", tr("Documents")), m_remoteStdPaths.documents, folderIcon);
	addPlace(fmText("Загрузки", tr("Downloads")), m_remoteStdPaths.downloads, folderIcon);
	addPlace(m_remoteStdPaths.isWindows ? QStringLiteral("Program Files") : fmText("Программы", tr("Applications")),
			 m_remoteStdPaths.applications, appIcon);
	if (m_remoteStdPaths.applicationsX86.isEmpty() == false)
	{
		addPlace(QStringLiteral("Program Files (x86)"), m_remoteStdPaths.applicationsX86, appIcon);
	}

	if (m_remoteStdPaths.isWindows)
	{
		addPlace(fmText("Этот компьютер", tr("This PC")), RemoteFileSystem::virtualDrivesPath(), driveIcon);
		for (const auto& drive : m_remoteStdPaths.drives)
		{
			const QString label = drive.endsWith(QLatin1Char('/')) ? drive.left(drive.size() - 1) : drive;
			addPlace(label, drive, driveIcon);
		}
	}
	else
	{
		addPlace(fmText("Корень (/)", tr("Root (/)")), m_remoteStdPaths.root, driveIcon);
	}
}



ComputerControlInterfaceList FileManagerWindow::uploadTargetInterfaces() const
{
	if (m_applyToAllCheck && m_applyToAllCheck->isChecked())
	{
		return m_interfaces;
	}
	if (m_activeInterface)
	{
		return {m_activeInterface};
	}
	return {};
}



void FileManagerWindow::uploadLocalPaths(const QStringList& localPaths, const QString& targetRemoteDir)
{
	if (localPaths.isEmpty() || targetRemoteDir.isEmpty())
	{
		return;
	}
	if (m_transferActive)
	{
		showErrorBanner(fmText("Уже выполняется другая передача файлов.", tr("Another file transfer is already in progress.")));
		return;
	}

	const auto targets = uploadTargetInterfaces();
	if (targets.isEmpty())
	{
		return;
	}

	auto* ctrl = m_plugin->fileTransferController();
	if (ctrl == nullptr)
	{
		return;
	}

	QString effectiveDest = targetRemoteDir;
	if (targets.size() > 1)
	{
		effectiveDest = RemoteFileSystemClient::normalizePathRelativeToHome(targetRemoteDir, m_remoteStdPaths);
	}

	m_lastUploadRemoteDir = targetRemoteDir;
	ctrl->clearDropTarget();
	ctrl->setInterfaces(targets);
	ctrl->setFiles(localPaths);
	ctrl->setDestinationDirectory(effectiveDest);
	ctrl->setFlags(FileTransferController::Flags(FileTransferController::Transfer) | FileTransferController::OverwriteExistingFiles);

	setTransferBusy(true, fmText("Загрузка в ", tr("Uploading to ")) + targetRemoteDir + QStringLiteral("…"));
	ctrl->start();
}



void FileManagerWindow::clearRelayState()
{
	m_relay.active = false;
	m_relay.downloadingPhase = false;
	m_relay.uploadingPhase = false;
	m_relay.sourceInterface.reset();
	m_relay.targetInterfaces.clear();
	m_relay.targetRemoteDir.clear();
	m_relay.sourceLabel.clear();
	m_relay.targetLabel.clear();
	m_relay.topLevelItems.clear();
	m_relay.refreshLeft = false;
	m_relay.refreshRight = false;
	m_relay.tempDir.reset();
}



void FileManagerWindow::clearStagedDownloadState()
{
	m_stagedDownload.active = false;
	m_stagedDownload.targetLocalDir.clear();
	m_stagedDownload.sourceIsLeft = false;
	m_stagedDownload.multiPc = false;
	m_stagedDownload.jobs.clear();
	m_stagedDownload.tempDir.reset();
}



namespace {
enum class FileConflictChoice
{
	KeepBoth,
	KeepExisting,
	ReplaceWithNew,
	CancelAll
};

struct ConflictFileMeta
{
	QString sourceLabel;
	qint64 size = 0;
	qint64 modifiedSecs = 0;
	qint64 createdSecs = 0;
};

QString formatConflictDate(qint64 secs)
{
	if (secs <= 0)
	{
		return fmText("неизвестно", QStringLiteral("unknown"));
	}
	return QLocale().toString(QDateTime::fromSecsSinceEpoch(secs), QLocale::ShortFormat);
}

bool moveFileReplace(const QString& srcPath, const QString& dstPath)
{
	const QString parentDir = QFileInfo(dstPath).absolutePath();
	if (QDir().mkpath(parentDir) == false)
	{
		return false;
	}
	if (QFile::exists(dstPath))
	{
		QFile::remove(dstPath);
	}
	if (QFile::rename(srcPath, dstPath))
	{
		return true;
	}
	if (QFile::copy(srcPath, dstPath))
	{
		QFile::remove(srcPath);
		return true;
	}
	return false;
}

QString uniqueKeepBothPath(const QString& targetPath, const QString& pcDisplayName)
{
	const QFileInfo fi(targetPath);
	const QString safePc = pcDisplayName.isEmpty() ? QString{} : FileCollectController::safeGroupingValue(pcDisplayName);
	if (safePc.isEmpty() == false)
	{
		const QString suffix = fi.completeSuffix();
		const QString baseName = fi.baseName();
		const QString candidate = fi.dir().filePath(
			(suffix.isEmpty() || baseName.isEmpty())
				? QStringLiteral("%1 (%2)").arg(fi.fileName(), safePc)
				: QStringLiteral("%1 (%2).%3").arg(baseName, safePc, suffix));
		if (QFileInfo::exists(candidate) == false)
		{
			return candidate;
		}
	}
	return FileCollectController::unusedFilePath(targetPath);
}

QPair<FileConflictChoice, bool> showFileConflictDialog(QWidget* parent,
													   const QString& relDisplayPath,
													   const ConflictFileMeta& existingMeta,
													   const ConflictFileMeta& incomingMeta,
													   int remainingCount)
{
	const bool isDark = VeyonCore::useDarkMode();
	QDialog dlg(parent);
	dlg.setWindowTitle(fmText("Конфликт имён файлов", QStringLiteral("File name conflict")));
	dlg.setMinimumWidth(520);

	auto* root = new QVBoxLayout(&dlg);
	root->setContentsMargins(16, 14, 16, 14);
	root->setSpacing(12);

	auto* header = new QLabel(
		fmIsRu()
			? QStringLiteral("<b>Файл уже существует:</b> %1<br/>Выберите, какой файл оставить.").arg(relDisplayPath.toHtmlEscaped())
			: QStringLiteral("<b>File already exists:</b> %1<br/>Choose which file to keep.").arg(relDisplayPath.toHtmlEscaped()),
		&dlg);
	header->setWordWrap(true);
	root->addWidget(header);

	auto* cards = new QHBoxLayout();
	cards->setSpacing(10);

	const QString cardStyle = isDark
								  ? QStringLiteral("QFrame { background-color: rgba(255,255,255,0.05); border: 1px solid rgba(255,255,255,0.12); border-radius: 8px; }")
								  : QStringLiteral("QFrame { background-color: rgba(0,0,0,0.03); border: 1px solid rgba(0,0,0,0.12); border-radius: 8px; }");

	auto makeCard = [&](const QString& title, const ConflictFileMeta& meta) {
		auto* frame = new QFrame(&dlg);
		frame->setStyleSheet(cardStyle);
		auto* fl = new QVBoxLayout(frame);
		fl->setContentsMargins(12, 10, 12, 10);
		fl->setSpacing(4);

		auto* titleLabel = new QLabel(QStringLiteral("<b>%1</b>").arg(title.toHtmlEscaped()), frame);
		titleLabel->setStyleSheet(QStringLiteral("border: none; background: transparent;"));
		fl->addWidget(titleLabel);

		const QString sizeStr = QLocale().formattedDataSize(meta.size, 1, QLocale::DataSizeTraditionalFormat);
		QString details = fmIsRu()
							  ? QStringLiteral("Источник: <b>%1</b><br/>Размер: %2<br/>Изменён: %3")
									.arg(meta.sourceLabel.toHtmlEscaped(), sizeStr, formatConflictDate(meta.modifiedSecs))
							  : QStringLiteral("Source: <b>%1</b><br/>Size: %2<br/>Modified: %3")
									.arg(meta.sourceLabel.toHtmlEscaped(), sizeStr, formatConflictDate(meta.modifiedSecs));
		if (meta.createdSecs > 0)
		{
			details += fmIsRu()
						   ? QStringLiteral("<br/>Создан: %1").arg(formatConflictDate(meta.createdSecs))
						   : QStringLiteral("<br/>Created: %1").arg(formatConflictDate(meta.createdSecs));
		}

		auto* bodyLabel = new QLabel(details, frame);
		bodyLabel->setWordWrap(true);
		bodyLabel->setStyleSheet(QStringLiteral("border: none; background: transparent;"));
		fl->addWidget(bodyLabel);
		fl->addStretch(1);
		return frame;
	};

	cards->addWidget(makeCard(fmText("Существующий файл", QStringLiteral("Existing file")), existingMeta), 1);
	cards->addWidget(makeCard(fmText("Новый файл", QStringLiteral("Incoming file")), incomingMeta), 1);
	root->addLayout(cards);

	QCheckBox* applyAllCheck = nullptr;
	if (remainingCount > 0)
	{
		applyAllCheck = new QCheckBox(
			fmIsRu() ? QStringLiteral("Применить этот выбор ко всем оставшимся конфликтам (%1)").arg(remainingCount)
					 : QStringLiteral("Apply this choice to all remaining conflicts (%1)").arg(remainingCount),
			&dlg);
		root->addWidget(applyAllCheck);
	}

	auto* btnRow = new QHBoxLayout();
	btnRow->setSpacing(8);

	FileConflictChoice chosen = FileConflictChoice::CancelAll;

	auto* cancelBtn = new QPushButton(fmText("Отмена", QStringLiteral("Cancel")), &dlg);
	QObject::connect(cancelBtn, &QPushButton::clicked, &dlg, [&]() {
		chosen = FileConflictChoice::CancelAll;
		dlg.reject();
	});
	btnRow->addWidget(cancelBtn);

	btnRow->addStretch(1);

	auto* keepExistingBtn = new QPushButton(fmText("Оставить существующий", QStringLiteral("Keep existing")), &dlg);
	QObject::connect(keepExistingBtn, &QPushButton::clicked, &dlg, [&]() {
		chosen = FileConflictChoice::KeepExisting;
		dlg.accept();
	});
	btnRow->addWidget(keepExistingBtn);

	auto* replaceBtn = new QPushButton(fmText("Заменить новым", QStringLiteral("Replace with new")), &dlg);
	QObject::connect(replaceBtn, &QPushButton::clicked, &dlg, [&]() {
		chosen = FileConflictChoice::ReplaceWithNew;
		dlg.accept();
	});
	btnRow->addWidget(replaceBtn);

	auto* keepBothBtn = new QPushButton(fmText("Оставить оба", QStringLiteral("Keep both")), &dlg);
	keepBothBtn->setDefault(true);
	QObject::connect(keepBothBtn, &QPushButton::clicked, &dlg, [&]() {
		chosen = FileConflictChoice::KeepBoth;
		dlg.accept();
	});
	btnRow->addWidget(keepBothBtn);

	root->addLayout(btnRow);

	dlg.exec();
	return {chosen, applyAllCheck && applyAllCheck->isChecked()};
}
}



void FileManagerWindow::resolveStagedDownloads()
{
	if (m_stagedDownload.active == false || !m_stagedDownload.tempDir)
	{
		clearStagedDownloadState();
		setTransferBusy(false);
		return;
	}

	struct StagedItem
	{
		QString stagedPath;
		QString targetPath;
		QString relDisplayPath;
		QString pcFolder;
		QString pcDisplayName;
		ComputerControlInterface::Pointer cci;
		QString remoteDirHint;
		bool isMultiPc = false;
		QString fileName;
		qint64 size = 0;
		qint64 remoteModifiedSecs = 0;
	};

	QList<StagedItem> allItems;
	QHash<QString, QList<int>> itemsByTarget;
	QStringList targetOrder;

	for (const auto& job : std::as_const(m_stagedDownload.jobs))
	{
		QHash<QString, ComputerControlInterface::Pointer> pcByFolder;
		for (const auto& cci : std::as_const(job.targetInterfaces))
		{
			if (cci)
			{
				pcByFolder.insert(FileCollectController::safeGroupingValue(cci->computerName()), cci);
			}
		}

		QDir jobDir(job.targetLocalDir);
		const auto pcFolders = jobDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
		for (const auto& pcFolder : pcFolders)
		{
			const auto cci = pcByFolder.value(pcFolder);
			const QString pcDisplay = cci ? cci->computer().displayName() : pcFolder;
			const QDir pcDir(jobDir.filePath(pcFolder));

			QDirIterator it(pcDir.absolutePath(), QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
			while (it.hasNext())
			{
				const QString stagedPath = it.next();
				const QString relFromPc = QDir::fromNativeSeparators(pcDir.relativeFilePath(stagedPath));
				const QString relDisplay = job.destRelPrefix.isEmpty()
											   ? relFromPc
											   : (job.destRelPrefix + QLatin1Char('/') + relFromPc);
				const QString targetPath = QDir(m_stagedDownload.targetLocalDir).filePath(relDisplay);
				const QFileInfo fi(stagedPath);

				QString remoteDirHint = QDir::fromNativeSeparators(job.sourceDir);
				const int slashIdx = relFromPc.lastIndexOf(QLatin1Char('/'));
				if (slashIdx >= 0)
				{
					remoteDirHint = RemoteFileSystemClient::joinPath(remoteDirHint, relFromPc.left(slashIdx));
				}

				StagedItem item;
				item.stagedPath = stagedPath;
				item.targetPath = targetPath;
				item.relDisplayPath = relDisplay;
				item.pcFolder = pcFolder;
				item.pcDisplayName = pcDisplay;
				item.cci = cci;
				item.remoteDirHint = remoteDirHint;
				item.isMultiPc = m_stagedDownload.multiPc;
				item.fileName = fi.fileName();
				item.size = fi.size();

				const QString key = targetPath.toLower();
				if (itemsByTarget.contains(key) == false)
				{
					targetOrder.append(key);
				}
				itemsByTarget[key].append(allItems.size());
				allItems.append(std::move(item));
			}
		}
	}

	// Collect indices of conflicting items so we only query remote timestamps when actually needed
	QSet<int> conflictIndices;
	int conflictCount = 0;
	for (const auto& key : std::as_const(targetOrder))
	{
		const auto& idxs = itemsByTarget[key];
		const bool existsOnDisk = QFileInfo::exists(allItems.at(idxs.first()).targetPath);
		if (idxs.size() > 1 || existsOnDisk)
		{
			conflictCount += existsOnDisk ? idxs.size() : (idxs.size() - 1);
			for (int i : idxs)
			{
				conflictIndices.insert(i);
			}
		}
	}

	// Best-effort parallel fetch of remote modified timestamps (2.5s timeout) for conflicting files
	if (conflictIndices.isEmpty() == false)
	{
		m_transferLabel->setText(fmText("Проверка дат конфликтующих файлов…",
										tr("Checking dates of conflicting files...")));
		QEventLoop loop;
		QTimer timeoutTimer;
		timeoutTimer.setSingleShot(true);
		QList<RemoteFileSystemClient*> tempClients;
		QHash<QUuid, QPair<QString, QString>> reqToPcAndDir;
		QHash<QString, qint64> modifiedMap;
		int pending = 0;

		auto maybeQuit = [&]() {
			if (pending <= 0)
			{
				loop.quit();
			}
		};

		// Group unique (cci, remoteDir) lookups
		struct DirLookup
		{
			ComputerControlInterface::Pointer cci;
			QString pcFolder;
			QString relOrAbsDir;
			bool isMultiPc = false;
		};
		QHash<QString, DirLookup> uniqueLookups;
		for (int i : std::as_const(conflictIndices))
		{
			const auto& it = allItems.at(i);
			if (it.cci.isNull() || it.remoteDirHint.isEmpty())
			{
				continue;
			}
			const QString lkey = it.pcFolder + QLatin1Char('\n') + it.remoteDirHint.toLower();
			if (uniqueLookups.contains(lkey) == false)
			{
				uniqueLookups.insert(lkey, DirLookup{it.cci, it.pcFolder, it.remoteDirHint, it.isMultiPc});
			}
		}

		QHash<ComputerControlInterface::Pointer, RemoteFileSystemClient*> clientByCci;
		for (auto it = uniqueLookups.cbegin(); it != uniqueLookups.cend(); ++it)
		{
			const auto& lk = it.value();
			auto* client = clientByCci.value(lk.cci, nullptr);
			if (client == nullptr)
			{
				client = new RemoteFileSystemClient(lk.cci, this);
				tempClients.append(client);
				clientByCci.insert(lk.cci, client);

				connect(client, &RemoteFileSystemClient::directoryListed,
						&loop, [&](QUuid reqId, const QString&, const QList<RemoteFileSystem::Entry>& entries) {
							const auto info = reqToPcAndDir.take(reqId);
							for (const auto& e : entries)
							{
								if (e.modifiedSecs > 0)
								{
									modifiedMap.insert(
										info.first + QLatin1Char('\n') + info.second.toLower() + QLatin1Char('\n') + e.name.toLower(),
										e.modifiedSecs);
								}
							}
							pending--;
							maybeQuit();
						});
				connect(client, &RemoteFileSystemClient::directoryListFailed,
						&loop, [&](QUuid reqId, const QString&, RemoteFileSystem::ErrorCode, const QString&) {
							reqToPcAndDir.remove(reqId);
							pending--;
							maybeQuit();
						});
			}

			QString queryDir = lk.relOrAbsDir;
			if (lk.isMultiPc)
			{
				QString peerHome;
				for (auto pit = m_peerInterfaces.cbegin(); pit != m_peerInterfaces.cend(); ++pit)
				{
					if (pit.value() == lk.cci && m_peerStdPaths.contains(pit.key()))
					{
						peerHome = m_peerStdPaths.value(pit.key()).home;
						break;
					}
				}
				if (peerHome.isEmpty() && lk.cci == m_activeInterface)
				{
					peerHome = m_remoteStdPaths.home;
				}
				if (peerHome.isEmpty() == false)
				{
					const QString rel = RemoteFileSystemClient::normalizePathRelativeToHome(queryDir, m_remoteStdPaths);
					queryDir = rel.isEmpty() ? peerHome : RemoteFileSystemClient::joinPath(peerHome, rel);
				}
			}

			const auto reqId = client->requestListDirectory(queryDir, true);
			reqToPcAndDir.insert(reqId, {lk.pcFolder, lk.relOrAbsDir});
			pending++;
		}

		if (pending > 0)
		{
			connect(&timeoutTimer, &QTimer::timeout, &loop, &QEventLoop::quit);
			timeoutTimer.start(2500);
			loop.exec();
		}
		qDeleteAll(tempClients);

		for (int i : std::as_const(conflictIndices))
		{
			auto& item = allItems[i];
			const QString mkey = item.pcFolder + QLatin1Char('\n') + item.remoteDirHint.toLower() + QLatin1Char('\n') + item.fileName.toLower();
			item.remoteModifiedSecs = modifiedMap.value(mkey, 0);
		}
	}

	int savedCount = 0;
	int keptBothCount = 0;
	int replacedCount = 0;
	int skippedCount = 0;
	int resolvedConflicts = 0;
	bool applyToAll = false;
	FileConflictChoice savedChoice = FileConflictChoice::KeepBoth;
	bool cancelledAll = false;

	for (const auto& key : std::as_const(targetOrder))
	{
		const auto& idxs = itemsByTarget[key];
		const QString targetPath = allItems.at(idxs.first()).targetPath;

		ConflictFileMeta currentMeta;
		bool hasCurrent = false;
		if (QFileInfo::exists(targetPath))
		{
			const QFileInfo existingFi(targetPath);
			currentMeta.sourceLabel = fmText("Уже на Mac", QStringLiteral("Already on Mac"));
			currentMeta.size = existingFi.size();
			currentMeta.modifiedSecs = existingFi.lastModified().toSecsSinceEpoch();
			const auto birth = existingFi.birthTime();
			currentMeta.createdSecs = birth.isValid() ? birth.toSecsSinceEpoch() : 0;
			hasCurrent = true;
		}

		for (int idx : idxs)
		{
			if (cancelledAll)
			{
				break;
			}

			const auto& incoming = allItems.at(idx);
			if (hasCurrent == false)
			{
				if (moveFileReplace(incoming.stagedPath, targetPath))
				{
					const QFileInfo savedFi(targetPath);
					currentMeta.sourceLabel = incoming.pcDisplayName;
					currentMeta.size = incoming.size;
					currentMeta.modifiedSecs = incoming.remoteModifiedSecs > 0
												   ? incoming.remoteModifiedSecs
												   : savedFi.lastModified().toSecsSinceEpoch();
					currentMeta.createdSecs = 0;
					hasCurrent = true;
					savedCount++;
				}
				continue;
			}

			ConflictFileMeta incomingMeta;
			incomingMeta.sourceLabel = incoming.pcDisplayName;
			incomingMeta.size = incoming.size;
			incomingMeta.modifiedSecs = incoming.remoteModifiedSecs;
			incomingMeta.createdSecs = 0;

			FileConflictChoice choice = savedChoice;
			if (applyToAll == false)
			{
				const int remaining = qMax(0, conflictCount - resolvedConflicts - 1);
				const auto res = showFileConflictDialog(this, incoming.relDisplayPath, currentMeta, incomingMeta, remaining);
				choice = res.first;
				if (res.second && choice != FileConflictChoice::CancelAll)
				{
					applyToAll = true;
					savedChoice = choice;
				}
			}
			resolvedConflicts++;

			switch (choice)
			{
			case FileConflictChoice::KeepBoth:
			{
				const QString altPath = uniqueKeepBothPath(targetPath, incoming.pcDisplayName);
				if (altPath.isEmpty() == false && moveFileReplace(incoming.stagedPath, altPath))
				{
					keptBothCount++;
					savedCount++;
				}
				else
				{
					skippedCount++;
				}
				break;
			}
			case FileConflictChoice::KeepExisting:
				skippedCount++;
				break;
			case FileConflictChoice::ReplaceWithNew:
				if (moveFileReplace(incoming.stagedPath, targetPath))
				{
					currentMeta = incomingMeta;
					replacedCount++;
					savedCount++;
				}
				else
				{
					skippedCount++;
				}
				break;
			case FileConflictChoice::CancelAll:
				cancelledAll = true;
				break;
			}
		}
	}

	clearStagedDownloadState();
	setTransferBusy(false);

	if (cancelledAll)
	{
		m_statusLabel->setText(fmIsRu()
								   ? QStringLiteral("Скачивание прервано при разборе конфликтов. Сохранено: %1.").arg(savedCount)
								   : tr("Download stopped during conflict resolution. Saved: %1.").arg(savedCount));
	}
	else if (keptBothCount > 0 || replacedCount > 0 || skippedCount > 0)
	{
		m_statusLabel->setText(fmIsRu()
								   ? QStringLiteral("Скачано: %1 (оставлено оба: %2, заменено: %3, пропущено: %4).")
										 .arg(savedCount).arg(keptBothCount).arg(replacedCount).arg(skippedCount)
								   : tr("Downloaded: %1 (kept both: %2, replaced: %3, skipped: %4).")
										 .arg(savedCount).arg(keptBothCount).arg(replacedCount).arg(skippedCount));
	}
	else
	{
		m_statusLabel->setText(fmIsRu()
								   ? QStringLiteral("Скачивание завершено (%1 файлов).").arg(savedCount)
								   : tr("Download finished (%1 files).").arg(savedCount));
	}
}



void FileManagerWindow::startRelayTransfer(const QStringList& sourcePaths,
										   bool sourceIsLeft,
										   const QString& targetRemoteDir,
										   bool targetIsLeft)
{
	const auto sourceInterface = sourceIsLeft ? m_leftRemoteInterface : m_activeInterface;
	const auto* sourceModel = sourceIsLeft ? m_leftRemoteModel : m_remoteModel;
	const auto& sourceStdPaths = sourceIsLeft ? m_leftRemoteStdPaths : m_remoteStdPaths;
	const auto& targetStdPaths = targetIsLeft ? m_leftRemoteStdPaths : m_remoteStdPaths;

	ComputerControlInterfaceList targets;
	if (targetIsLeft)
	{
		if (m_leftRemoteInterface)
		{
			targets.append(m_leftRemoteInterface);
		}
	}
	else if (m_applyToAllCheck && m_applyToAllCheck->isChecked())
	{
		for (const auto& cci : std::as_const(m_interfaces))
		{
			if (cci && cci != sourceInterface)
			{
				targets.append(cci);
			}
		}
		if (targets.isEmpty() && m_activeInterface)
		{
			targets.append(m_activeInterface);
		}
	}
	else if (m_activeInterface)
	{
		targets.append(m_activeInterface);
	}

	startRelayToInterfaces(sourcePaths,
						   sourceInterface,
						   sourceModel,
						   sourceStdPaths,
						   targets,
						   targetStdPaths,
						   targetRemoteDir,
						   targetIsLeft,
						   targetIsLeft == false);
}



void FileManagerWindow::startRelayToInterfaces(const QStringList& sourcePaths,
											   const ComputerControlInterface::Pointer& sourceInterface,
											   const RemoteFileSystemModel* sourceModel,
											   const RemoteFileSystem::StandardPaths& sourceStdPaths,
											   const ComputerControlInterfaceList& targetInterfaces,
											   const RemoteFileSystem::StandardPaths& targetStdPaths,
											   const QString& targetRemoteDir,
											   bool refreshLeft,
											   bool refreshRight)
{
	if (sourcePaths.isEmpty() || sourceInterface.isNull() || targetInterfaces.isEmpty() || targetRemoteDir.isEmpty())
	{
		return;
	}
	if (m_transferActive)
	{
		showErrorBanner(fmText("Уже выполняется другая передача файлов.", tr("Another file transfer is already in progress.")));
		return;
	}
	if (targetRemoteDir == RemoteFileSystem::virtualDrivesPath())
	{
		showErrorBanner(fmText("Выберите конкретный диск или папку назначения, а не «Этот компьютер».",
							   tr("Select a specific drive or destination folder instead of 'This PC'.")));
		return;
	}

	auto* collectCtrl = m_plugin->fileCollectController();
	auto* transferCtrl = m_plugin->fileTransferController();
	if (collectCtrl == nullptr || transferCtrl == nullptr)
	{
		return;
	}

	auto tempDir = std::make_unique<QTemporaryDir>(QDir::tempPath() + QStringLiteral("/veyon-relay-XXXXXX"));
	if (tempDir->isValid() == false)
	{
		showErrorBanner(fmText("Не удалось создать временную папку на Mac для пересылки файлов.",
							   tr("Failed to create a temporary folder on this Mac for relaying files.")));
		return;
	}

	QList<DownloadJob> jobs;
	QHash<QString, QStringList> filesByParent;
	QStringList parentOrder;
	QStringList topLevelItems;

	for (const auto& path : sourcePaths)
	{
		if (path.isEmpty() || path == RemoteFileSystem::virtualDrivesPath())
		{
			continue;
		}

		RemoteFileSystem::Entry entry;
		const bool found = sourceModel ? findRemoteEntryRecursive(sourceModel, path, entry) : false;
		const bool isDir = found ? entry.isNavigableFolder() : false;
		const QString name = (found && entry.name.isEmpty() == false)
								 ? entry.name
								 : RemoteFileSystemClient::fileName(path);
		if (name.isEmpty())
		{
			continue;
		}

		const QString localTop = tempDir->filePath(name);
		if (topLevelItems.contains(localTop) == false)
		{
			topLevelItems.append(localTop);
		}

		if (isDir)
		{
			DownloadJob job;
			job.sourceDir = path;
			job.pattern.clear();
			job.targetLocalDir = localTop;
			job.subfolderMode = FileCollectController::SubfolderHandling::Recursive;
			job.label = name;
			jobs.append(job);
		}
		else
		{
			const QString parentDir = RemoteFileSystemClient::parentPath(path, sourceStdPaths);
			if (filesByParent.contains(parentDir) == false)
			{
				parentOrder.append(parentDir);
			}
			filesByParent[parentDir].append(name);
		}
	}

	for (const auto& parentDir : std::as_const(parentOrder))
	{
		const auto& fileNames = filesByParent.value(parentDir);
		if (fileNames.isEmpty())
		{
			continue;
		}
		DownloadJob job;
		job.sourceDir = parentDir;
		job.pattern = fileNames.join(QLatin1Char(';'));
		job.targetLocalDir = tempDir->path();
		job.subfolderMode = FileCollectController::SubfolderHandling::NonRecursive;
		job.label = (fileNames.size() == 1) ? fileNames.constFirst() : tr("%1 files").arg(fileNames.size());
		jobs.append(job);
	}

	if (jobs.isEmpty())
	{
		return;
	}

	clearRelayState();
	m_relay.active = true;
	m_relay.downloadingPhase = true;
	m_relay.uploadingPhase = false;
	m_relay.sourceInterface = sourceInterface;
	m_relay.targetInterfaces = targetInterfaces;
	m_relay.sourceStdPaths = sourceStdPaths;
	m_relay.targetStdPaths = targetStdPaths;
	m_relay.targetRemoteDir = targetRemoteDir;
	m_relay.sourceLabel = sourceInterface->computer().displayName();
	m_relay.targetLabel = (targetInterfaces.size() == 1)
							  ? targetInterfaces.constFirst()->computer().displayName()
							  : (fmIsRu() ? QStringLiteral("%1 ПК").arg(targetInterfaces.size())
										  : QStringLiteral("%1 PCs").arg(targetInterfaces.size()));
	m_relay.topLevelItems = topLevelItems;
	m_relay.refreshLeft = refreshLeft;
	m_relay.refreshRight = refreshRight;
	m_relay.tempDir = std::move(tempDir);

	m_downloadQueue = std::move(jobs);
	m_downloadJobIndex = 0;
	m_downloadJobTotal = m_downloadQueue.size();
	m_downloadInProgress = true;

	setTransferBusy(true, fmIsRu()
							  ? QStringLiteral("Шаг 1/2 — получение с %1…").arg(m_relay.sourceLabel)
							  : tr("Step 1/2 — fetching from %1...").arg(m_relay.sourceLabel));
	startNextDownloadJob();
}



void FileManagerWindow::beginRelayUploadPhase()
{
	if (m_relay.active == false || !m_relay.tempDir)
	{
		clearRelayState();
		setTransferBusy(false);
		return;
	}

	QStringList existingItems;
	for (const auto& itemPath : std::as_const(m_relay.topLevelItems))
	{
		if (QFileInfo::exists(itemPath))
		{
			existingItems.append(itemPath);
		}
	}

	auto* ctrl = m_plugin->fileTransferController();
	if (ctrl == nullptr || existingItems.isEmpty())
	{
		clearRelayState();
		setTransferBusy(false);
		showErrorBanner(fmText("Не удалось получить выбранные файлы с исходного ПК.",
							   tr("Failed to fetch the selected files from the source PC.")));
		return;
	}

	QString effectiveDest = m_relay.targetRemoteDir;
	if (m_relay.targetInterfaces.size() > 1)
	{
		effectiveDest = RemoteFileSystemClient::normalizePathRelativeToHome(m_relay.targetRemoteDir, m_relay.targetStdPaths);
	}

	ctrl->clearDropTarget();
	ctrl->setInterfaces(m_relay.targetInterfaces);
	ctrl->setFiles(existingItems);
	if (ctrl->files().isEmpty())
	{
		clearRelayState();
		setTransferBusy(false);
		showErrorBanner(fmText("Выбранная папка пуста или не содержит файлов для отправки.",
							   tr("The selected folder is empty or contains no files to send.")));
		return;
	}
	ctrl->setDestinationDirectory(effectiveDest);
	ctrl->setFlags(FileTransferController::Flags(FileTransferController::Transfer) | FileTransferController::OverwriteExistingFiles);

	m_relay.downloadingPhase = false;
	m_relay.uploadingPhase = true;
	m_lastUploadRemoteDir = m_relay.targetRemoteDir;
	m_transferProgress->setValue(50);
	m_transferLabel->setText(fmIsRu()
								 ? QStringLiteral("Шаг 2/2 — отправка на %1…").arg(m_relay.targetLabel)
								 : tr("Step 2/2 — sending to %1...").arg(m_relay.targetLabel));
	ctrl->start();
}



void FileManagerWindow::downloadRemotePaths(const QStringList& remotePaths, const QString& targetLocalDir, bool sourceIsLeft)
{
	const auto sourceInterface = sourceIsLeft ? m_leftRemoteInterface : m_activeInterface;
	const auto* sourceModel = sourceIsLeft ? m_leftRemoteModel : m_remoteModel;
	const auto& sourceStdPaths = sourceIsLeft ? m_leftRemoteStdPaths : m_remoteStdPaths;

	if (remotePaths.isEmpty() || targetLocalDir.isEmpty() || sourceInterface.isNull())
	{
		return;
	}
	if (m_transferActive)
	{
		showErrorBanner(fmText("Уже выполняется другая передача файлов.", tr("Another file transfer is already in progress.")));
		return;
	}

	auto* ctrl = m_plugin->fileCollectController();
	if (ctrl == nullptr)
	{
		return;
	}

	// Build sequential download jobs so single folders, multiple folders, and mixed
	// file+folder selections all preserve folder names and download recursively.
	QList<DownloadJob> jobs;
	QHash<QString, QStringList> filesByParent;
	QStringList parentOrder;

	for (const auto& path : remotePaths)
	{
		if (path.isEmpty() || path == RemoteFileSystem::virtualDrivesPath())
		{
			continue;
		}

		RemoteFileSystem::Entry entry;
		const bool found = findRemoteEntryRecursive(sourceModel, path, entry);
		const bool isDir = found ? entry.isNavigableFolder() : false;
		const QString name = (found && entry.name.isEmpty() == false)
								 ? entry.name
								 : RemoteFileSystemClient::fileName(path);

		if (isDir)
		{
			DownloadJob job;
			job.sourceDir = path;
			job.pattern.clear();
			job.targetLocalDir = QDir(targetLocalDir).filePath(name);
			job.subfolderMode = FileCollectController::SubfolderHandling::Recursive;
			job.label = name;
			job.sourceIsLeft = sourceIsLeft;
			jobs.append(job);
		}
		else
		{
			const QString parentDir = RemoteFileSystemClient::parentPath(path, sourceStdPaths);
			if (filesByParent.contains(parentDir) == false)
			{
				parentOrder.append(parentDir);
			}
			filesByParent[parentDir].append(name);
		}
	}

	for (const auto& parentDir : std::as_const(parentOrder))
	{
		const auto& fileNames = filesByParent.value(parentDir);
		if (fileNames.isEmpty())
		{
			continue;
		}
		DownloadJob job;
		job.sourceDir = parentDir;
		job.pattern = fileNames.join(QLatin1Char(';'));
		job.targetLocalDir = targetLocalDir;
		job.subfolderMode = FileCollectController::SubfolderHandling::NonRecursive;
		job.label = (fileNames.size() == 1) ? fileNames.constFirst() : tr("%1 files").arg(fileNames.size());
		job.sourceIsLeft = sourceIsLeft;
		jobs.append(job);
	}

	if (jobs.isEmpty())
	{
		return;
	}

	clearStagedDownloadState();
	const bool downloadFromAll = (!sourceIsLeft && m_downloadFromAllCheck && m_downloadFromAllCheck->isChecked() && m_interfaces.size() > 1);
	const bool groupByPc = (downloadFromAll && m_groupByComputerCheck && m_groupByComputerCheck->isChecked());
	if (groupByPc == false)
	{
		auto tempDir = std::make_unique<QTemporaryDir>(QDir::tempPath() + QStringLiteral("/veyon-dl-XXXXXX"));
		if (tempDir->isValid())
		{
			m_stagedDownload.active = true;
			m_stagedDownload.targetLocalDir = targetLocalDir;
			m_stagedDownload.sourceIsLeft = sourceIsLeft;
			m_stagedDownload.multiPc = downloadFromAll;
			m_stagedDownload.tempDir = std::move(tempDir);

			for (int i = 0; i < jobs.size(); ++i)
			{
				auto& job = jobs[i];
				const QString stagingDir = m_stagedDownload.tempDir->filePath(QStringLiteral("job-%1").arg(i));
				QDir().mkpath(stagingDir);
				if (job.subfolderMode == FileCollectController::SubfolderHandling::Recursive)
				{
					job.destRelPrefix = job.label;
				}
				job.targetLocalDir = stagingDir;
			}
		}
	}

	m_downloadQueue = std::move(jobs);
	m_downloadJobIndex = 0;
	m_downloadJobTotal = m_downloadQueue.size();
	m_downloadInProgress = true;

	setTransferBusy(true, fmText("Скачивание в ", tr("Downloading to ")) + targetLocalDir + QStringLiteral("…"));
	startNextDownloadJob();
}



void FileManagerWindow::startNextDownloadJob()
{
	if (m_downloadInProgress == false || m_downloadQueue.isEmpty() || (m_relay.active == false && m_activeInterface.isNull()))
	{
		m_downloadInProgress = false;
		m_downloadQueue.clear();
		m_downloadJobIndex = 0;
		m_downloadJobTotal = 0;
		clearRelayState();
		clearStagedDownloadState();
		setTransferBusy(false);
		return;
	}

	auto* ctrl = m_plugin->fileCollectController();
	if (ctrl == nullptr)
	{
		m_downloadInProgress = false;
		m_downloadQueue.clear();
		clearRelayState();
		clearStagedDownloadState();
		setTransferBusy(false);
		return;
	}

	DownloadJob job = m_downloadQueue.takeFirst();
	m_downloadJobIndex++;

	if (job.subfolderMode == FileCollectController::SubfolderHandling::Recursive)
	{
		QDir().mkpath(job.targetLocalDir);
	}

	const bool isRelay = m_relay.active;
	const bool isStaged = (!isRelay && m_stagedDownload.active);
	const bool isLeftSingle = (!isRelay && job.sourceIsLeft);
	const bool downloadFromAll = (!isRelay && !isLeftSingle && m_downloadFromAllCheck && m_downloadFromAllCheck->isChecked() && m_interfaces.size() > 1);
	ComputerControlInterfaceList targets;
	if (isRelay)
	{
		if (m_relay.sourceInterface)
		{
			targets.append(m_relay.sourceInterface);
		}
	}
	else if (isLeftSingle)
	{
		if (m_leftRemoteInterface)
		{
			targets.append(m_leftRemoteInterface);
		}
	}
	else if (downloadFromAll)
	{
		// When we know exactly which PCs contain this merged folder, only download from those PCs
		// so laptops without that folder don't produce empty directories or errors.
		const auto knownPeers = m_mergedEntryPeers.value(job.sourceDir.toLower());
		if (knownPeers.isEmpty() == false)
		{
			for (const auto& cci : knownPeers)
			{
				targets.append(cci);
			}
		}
		else
		{
			for (const auto& cci : std::as_const(m_interfaces))
			{
				if (cci && cci->state() == ComputerControlInterface::State::Connected &&
					cci->userLoginName().isEmpty() == false)
				{
					targets.append(cci);
				}
			}
		}
	}
	else
	{
		targets.append(m_activeInterface);
	}

	ctrl->setInterfaces(targets);
	if (ctrl->collections().isEmpty())
	{
		showErrorBanner(fmText("Удалённый компьютер не подключён или пользователь не вошёл в систему.",
							   tr("The remote computer is not connected or no user is logged in.")));
		m_downloadQueue.clear();
		m_downloadInProgress = false;
		clearRelayState();
		clearStagedDownloadState();
		setTransferBusy(false);
		return;
	}

	if (isStaged)
	{
		job.targetInterfaces = targets;
		m_stagedDownload.jobs.append(job);
	}

	// For multi-PC downloads, use a Home-relative path so every student PC resolves its own profile.
	// On Windows agents, send native backslashes so even older 4.11.6/4.11.7 FileCollectWorker
	// instances match their toNativeSeparators() file list instead of dropping all files.
	const auto& sourceStdPaths = isRelay ? m_relay.sourceStdPaths : (isLeftSingle ? m_leftRemoteStdPaths : m_remoteStdPaths);
	QString effectiveSourceDir = downloadFromAll
									 ? RemoteFileSystemClient::normalizePathRelativeToHome(job.sourceDir, sourceStdPaths)
									 : job.sourceDir;
	if (sourceStdPaths.isWindows)
	{
		effectiveSourceDir.replace(QLatin1Char('/'), QLatin1Char('\\'));
	}

	ctrl->setCollectionName({});
	ctrl->setCollectionDirectory(FileCollectController::CollectionDirectory::DestinationDirectory);
	if (isStaged || (isRelay == false && downloadFromAll && m_groupByComputerCheck && m_groupByComputerCheck->isChecked()))
	{
		// Group by computer name (DeviceName) so identical classroom logins like "KiberONE" never collide.
		ctrl->setGroupingAttributes({
			FileCollectController::CollectedFilesGroupingAttribute::DeviceName,
			FileCollectController::CollectedFilesGroupingAttribute::None,
			FileCollectController::CollectedFilesGroupingAttribute::None,
		});
		ctrl->setGroupingMode(FileCollectController::CollectedFilesGroupingMode::CreateSubdirectories);
	}
	else
	{
		ctrl->setGroupingMode(FileCollectController::CollectedFilesGroupingMode::None);
	}
	ctrl->setDestinationDirectory(job.targetLocalDir);
	ctrl->setCollectSourceDirectory(effectiveSourceDir);
	ctrl->setFilePattern(job.pattern);
	ctrl->setSubfolderHandling(job.subfolderMode);

	if (isRelay)
	{
		m_transferLabel->setText(fmIsRu()
			? QStringLiteral("Шаг 1/2 (%1/%2) — %3 с %4…").arg(m_downloadJobIndex).arg(m_downloadJobTotal).arg(job.label, m_relay.sourceLabel)
			: tr("Step 1/2 (%1/%2) — %3 from %4...").arg(m_downloadJobIndex).arg(m_downloadJobTotal).arg(job.label, m_relay.sourceLabel));
	}
	else
	{
		const QString suffix = downloadFromAll
								   ? (fmIsRu() ? QStringLiteral(" (%1 ПК)").arg(targets.size())
											   : QStringLiteral(" (%1 PCs)").arg(targets.size()))
								   : QString{};
		if (m_downloadJobTotal > 1)
		{
			m_transferLabel->setText(fmIsRu()
				? QStringLiteral("Скачивание (%1/%2): %3%4…").arg(m_downloadJobIndex).arg(m_downloadJobTotal).arg(job.label, suffix)
				: tr("Downloading (%1/%2): %3%4...").arg(m_downloadJobIndex).arg(m_downloadJobTotal).arg(job.label, suffix));
		}
		else
		{
			m_transferLabel->setText(fmIsRu()
				? QStringLiteral("Скачивание: %1%2…").arg(job.label, suffix)
				: tr("Downloading %1%2...").arg(job.label, suffix));
		}
	}

	ctrl->start();
}



void FileManagerWindow::uploadSelectedLocal()
{
	if (isLeftRemoteMode())
	{
		QStringList paths;
		for (const auto& proxyIdx : m_leftRemoteTreeView->selectionModel()->selectedRows())
		{
			const auto e = m_leftRemoteModel->entryForIndex(m_leftRemoteProxy->mapToSource(proxyIdx));
			if (e.path.isEmpty() == false)
			{
				paths.append(e.path);
			}
		}
		if (paths.isEmpty() == false)
		{
			startRelayTransfer(paths, /*sourceIsLeft=*/true, m_remoteModel->rootPath(), /*targetIsLeft=*/false);
		}
		return;
	}

	QStringList paths;
	for (const auto& idx : m_localTreeView->selectionModel()->selectedRows())
	{
		paths.append(m_localModel->filePath(idx));
	}
	if (paths.isEmpty() == false)
	{
		uploadLocalPaths(paths, m_remoteModel->rootPath());
	}
}



void FileManagerWindow::downloadSelectedRemote()
{
	QStringList paths;
	for (const auto& proxyIdx : m_remoteTreeView->selectionModel()->selectedRows())
	{
		const auto e = m_remoteModel->entryForIndex(m_remoteProxy->mapToSource(proxyIdx));
		if (e.path.isEmpty() == false)
		{
			paths.append(e.path);
		}
	}
	if (paths.isEmpty() == false)
	{
		if (isLeftRemoteMode())
		{
			startRelayTransfer(paths, /*sourceIsLeft=*/false, m_leftRemoteModel->rootPath(), /*targetIsLeft=*/true);
		}
		else
		{
			downloadRemotePaths(paths, m_localCurrentPath);
		}
	}
}



void FileManagerWindow::createRemoteFolder()
{
	const QString currentDir = m_remoteModel->rootPath();
	if (currentDir.isEmpty())
	{
		return;
	}

	bool ok = false;
	const QString name = QInputDialog::getText(
							 this,
							 fmText("Новая папка", tr("New folder")),
							 fmIsRu() ? QStringLiteral("Имя новой папки в «%1»:").arg(currentDir)
									  : tr("Enter a name for the new folder in \"%1\":").arg(currentDir),
							 QLineEdit::Normal, QString(), &ok)
							 .trimmed();
	if (ok && name.isEmpty() == false)
	{
		m_remoteClient->requestCreateDirectory(currentDir, name);
	}
}



void FileManagerWindow::renameSelectedRemote()
{
	const auto rows = m_remoteTreeView->selectionModel()->selectedRows();
	if (rows.size() != 1)
	{
		return;
	}

	const auto entry = m_remoteModel->entryForIndex(m_remoteProxy->mapToSource(rows.first()));
	if (entry.path.isEmpty())
	{
		return;
	}

	bool ok = false;
	const QString newName = QInputDialog::getText(
								this,
								fmText("Переименовать", tr("Rename")),
								fmIsRu() ? QStringLiteral("Новое имя для «%1»:").arg(entry.name)
										 : tr("New name for \"%1\":").arg(entry.name),
								QLineEdit::Normal, entry.name, &ok)
								.trimmed();
	if (ok && newName.isEmpty() == false && newName != entry.name)
	{
		const QString parentDir = RemoteFileSystemClient::parentPath(entry.path, m_remoteStdPaths);
		const QString newPath = RemoteFileSystemClient::joinPath(parentDir, newName);
		m_remoteClient->requestRenameEntry(entry.path, newPath);
	}
}



void FileManagerWindow::deleteSelectedRemote()
{
	QStringList paths;
	QStringList names;
	for (const auto& proxyIdx : m_remoteTreeView->selectionModel()->selectedRows())
	{
		const auto entry = m_remoteModel->entryForIndex(m_remoteProxy->mapToSource(proxyIdx));
		if (entry.path.isEmpty() == false)
		{
			paths.append(entry.path);
			names.append(entry.name);
		}
	}

	if (paths.isEmpty())
	{
		return;
	}

	const QString msg = paths.size() == 1
							? (fmIsRu() ? QStringLiteral("Переместить «%1» в корзину на удалённом компьютере?").arg(names.first())
										: tr("Move \"%1\" to Trash on the remote computer?").arg(names.first()))
							: (fmIsRu() ? QStringLiteral("Переместить выбранные объекты (%1) в корзину на удалённом компьютере?").arg(paths.size())
										: tr("Move %1 selected items to Trash on the remote computer?").arg(paths.size()));

	if (QMessageBox::question(this, fmText("Переместить в корзину", tr("Move to Trash")), msg, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
	{
		m_remoteClient->requestDeleteEntries(paths);
	}
}



void FileManagerWindow::openSelectedRemote(bool revealInFinder)
{
	const auto rows = m_remoteTreeView->selectionModel()->selectedRows();
	if (rows.isEmpty())
	{
		return;
	}
	const auto entry = m_remoteModel->entryForIndex(m_remoteProxy->mapToSource(rows.first()));
	if (entry.path.isEmpty() == false)
	{
		m_remoteClient->requestOpenEntry(entry.path, revealInFinder);
	}
}



void FileManagerWindow::copySelectedRemotePath()
{
	const auto rows = m_remoteTreeView->selectionModel()->selectedRows();
	QString path = m_remoteModel->rootPath();
	if (rows.isEmpty() == false)
	{
		path = m_remoteModel->entryForIndex(m_remoteProxy->mapToSource(rows.first())).path;
	}
	if (path.isEmpty() == false)
	{
		QApplication::clipboard()->setText(path);
		m_statusLabel->setText(fmText("Путь скопирован: ", tr("Copied path: ")) + path);
	}
}



void FileManagerWindow::createLeftRemoteFolder()
{
	const QString currentDir = m_leftRemoteModel->rootPath();
	if (currentDir.isEmpty())
	{
		return;
	}

	bool ok = false;
	const QString name = QInputDialog::getText(
							 this,
							 fmText("Новая папка", tr("New folder")),
							 fmIsRu() ? QStringLiteral("Имя новой папки в «%1»:").arg(currentDir)
									  : tr("Enter a name for the new folder in \"%1\":").arg(currentDir),
							 QLineEdit::Normal, QString(), &ok)
							 .trimmed();
	if (ok && name.isEmpty() == false)
	{
		m_leftRemoteClient->requestCreateDirectory(currentDir, name);
	}
}



void FileManagerWindow::showRemoteContextMenu(const QPoint& pos)
{
	const auto rows = m_remoteTreeView->selectionModel()->selectedRows();
	const bool hasSelection = rows.isEmpty() == false;

	QStringList selectedPaths;
	for (const auto& proxyIdx : rows)
	{
		const auto entry = m_remoteModel->entryForIndex(m_remoteProxy->mapToSource(proxyIdx));
		if (entry.path.isEmpty() == false)
		{
			selectedPaths.append(entry.path);
		}
	}

	QMenu menu(this);
	if (hasSelection)
	{
		if (isLeftRemoteMode())
		{
			menu.addAction(fmText("← Копировать на левый ПК", tr("← Copy to left PC")), this, &FileManagerWindow::downloadSelectedRemote);
		}
		else
		{
			menu.addAction(fmText("Скачать на мой Mac", tr("Download to local folder")), this, &FileManagerWindow::downloadSelectedRemote);
		}

		if (m_interfaces.size() > 1 && selectedPaths.isEmpty() == false)
		{
			auto* sendMenu = menu.addMenu(fmText("Отправить на другой ПК", tr("Send to another PC")));
			ComputerControlInterfaceList otherPcs;
			for (const auto& cci : std::as_const(m_interfaces))
			{
				if (cci && cci != m_activeInterface && cci->state() == ComputerControlInterface::State::Connected)
				{
					otherPcs.append(cci);
					sendMenu->addAction(cci->computer().displayName(), this, [this, selectedPaths, cci]() {
						const QString relDir = RemoteFileSystemClient::normalizePathRelativeToHome(m_remoteModel->rootPath(), m_remoteStdPaths);
						startRelayToInterfaces(selectedPaths,
											   m_activeInterface,
											   m_remoteModel,
											   m_remoteStdPaths,
											   {cci},
											   m_remoteStdPaths,
											   relDir,
											   isLeftRemoteMode() && m_leftRemoteInterface == cci,
											   false);
					});
				}
			}
			if (otherPcs.size() > 1)
			{
				sendMenu->addSeparator();
				sendMenu->addAction(
					fmIsRu() ? QStringLiteral("Все остальные ПК (%1)").arg(otherPcs.size())
							 : tr("All other PCs (%1)").arg(otherPcs.size()),
					this, [this, selectedPaths, otherPcs]() {
						const QString relDir = RemoteFileSystemClient::normalizePathRelativeToHome(m_remoteModel->rootPath(), m_remoteStdPaths);
						startRelayToInterfaces(selectedPaths,
											   m_activeInterface,
											   m_remoteModel,
											   m_remoteStdPaths,
											   otherPcs,
											   m_remoteStdPaths,
											   relDir,
											   isLeftRemoteMode() && otherPcs.contains(m_leftRemoteInterface),
											   false);
					});
			}
		}

		menu.addSeparator();
		menu.addAction(fmText("Открыть на удалённом ПК", tr("Open on remote computer")), this, [this]() { openSelectedRemote(false); });
		menu.addAction(m_remoteStdPaths.isWindows
						   ? fmText("Показать в Проводнике (на ПК ученика)", tr("Show in Explorer on remote computer"))
						   : fmText("Показать в Finder (на удалённом Mac)", tr("Show in Finder on remote computer")),
					   this, [this]() { openSelectedRemote(true); });
		menu.addSeparator();
		if (rows.size() == 1)
		{
			menu.addAction(fmText("Переименовать…", tr("Rename...")), this, &FileManagerWindow::renameSelectedRemote);
		}
		menu.addAction(fmText("Переместить в корзину", tr("Move to Trash")), this, &FileManagerWindow::deleteSelectedRemote);
		menu.addSeparator();
	}

	menu.addAction(fmText("Новая папка…", tr("New folder...")), this, &FileManagerWindow::createRemoteFolder);
	menu.addAction(fmText("Копировать путь", tr("Copy path")), this, &FileManagerWindow::copySelectedRemotePath);
	menu.addAction(fmText("Обновить", tr("Refresh")), this, [this]() { m_remoteModel->refresh(); });

	menu.exec(m_remoteTreeView->viewport()->mapToGlobal(pos));
}



void FileManagerWindow::showLeftRemoteContextMenu(const QPoint& pos)
{
	const auto rows = m_leftRemoteTreeView->selectionModel()->selectedRows();
	const bool hasSelection = rows.isEmpty() == false;

	QStringList paths;
	for (const auto& proxyIdx : rows)
	{
		const auto entry = m_leftRemoteModel->entryForIndex(m_leftRemoteProxy->mapToSource(proxyIdx));
		if (entry.path.isEmpty() == false)
		{
			paths.append(entry.path);
		}
	}

	QMenu menu(this);
	if (hasSelection)
	{
		menu.addAction(fmText("Копировать на правый ПК →", tr("Copy to right PC →")), this, &FileManagerWindow::uploadSelectedLocal);
		menu.addAction(fmText("Скачать на мой Mac (Загрузки)", tr("Download to Mac (Downloads)")), this, [this, paths]() {
			const QString downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
			const QString targetDir = QFileInfo(downloads).isDir() ? downloads : QDir::homePath();
			downloadRemotePaths(paths, targetDir, /*sourceIsLeft=*/true);
		});
		menu.addSeparator();
		menu.addAction(fmText("Открыть на удалённом ПК", tr("Open on remote computer")), this, [this, paths]() {
			if (paths.isEmpty() == false)
			{
				m_leftRemoteClient->requestOpenEntry(paths.first(), false);
			}
		});
		menu.addAction(m_leftRemoteStdPaths.isWindows
						   ? fmText("Показать в Проводнике (на ПК ученика)", tr("Show in Explorer on remote computer"))
						   : fmText("Показать в Finder (на удалённом Mac)", tr("Show in Finder on remote computer")),
					   this, [this, paths]() {
						   if (paths.isEmpty() == false)
						   {
							   m_leftRemoteClient->requestOpenEntry(paths.first(), true);
						   }
					   });
		menu.addSeparator();
		menu.addAction(fmText("Переместить в корзину", tr("Move to Trash")), this, [this, paths]() {
			const QString msg = paths.size() == 1
									? (fmIsRu() ? QStringLiteral("Переместить выбранный объект в корзину на левом ПК?")
												: tr("Move selected item to Trash on the left PC?"))
									: (fmIsRu() ? QStringLiteral("Переместить выбранные объекты (%1) в корзину на левом ПК?").arg(paths.size())
												: tr("Move %1 selected items to Trash on the left PC?").arg(paths.size()));
			if (QMessageBox::question(this, fmText("Переместить в корзину", tr("Move to Trash")), msg, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
			{
				m_leftRemoteClient->requestDeleteEntries(paths);
			}
		});
		menu.addSeparator();
	}

	menu.addAction(fmText("Новая папка…", tr("New folder...")), this, &FileManagerWindow::createLeftRemoteFolder);
	menu.addAction(fmText("Обновить", tr("Refresh")), this, [this]() { m_leftRemoteModel->refresh(); });

	menu.exec(m_leftRemoteTreeView->viewport()->mapToGlobal(pos));
}



void FileManagerWindow::showLocalContextMenu(const QPoint& pos)
{
	const auto rows = m_localTreeView->selectionModel()->selectedRows();
	if (rows.isEmpty())
	{
		return;
	}

	QMenu menu(this);
	menu.addAction(fmText("Загрузить на удалённый ПК", tr("Upload to remote folder")), this, &FileManagerWindow::uploadSelectedLocal);
	menu.addAction(fmText("Показать в Finder", tr("Show in Finder")), this, [this, rows]() {
		const QString path = m_localModel->filePath(rows.first());
#ifdef Q_OS_MACOS
		QProcess::startDetached(QStringLiteral("/usr/bin/open"), {QStringLiteral("-R"), path});
#else
		QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
#endif
	});
	menu.exec(m_localTreeView->viewport()->mapToGlobal(pos));
}



void FileManagerWindow::showErrorBanner(const QString& message)
{
	m_errorBanner->setText(message);
	m_errorBanner->setVisible(true);
}



void FileManagerWindow::hideErrorBanner()
{
	m_errorBanner->clear();
	m_errorBanner->setVisible(false);
}



void FileManagerWindow::setTransferBusy(bool busy, const QString& label)
{
	m_transferActive = busy;
	m_transferBar->setVisible(busy);
	m_transferLabel->setText(label);
	if (busy)
	{
		m_transferProgress->setValue(0);
	}
	m_uploadBtn->setEnabled(busy == false);
	m_downloadBtn->setEnabled(busy == false);
}



void FileManagerWindow::ensurePeerClients()
{
	if (m_peerClients.isEmpty() == false)
	{
		return;
	}

	for (const auto& cci : std::as_const(m_interfaces))
	{
		if (cci.isNull() || cci->state() != ComputerControlInterface::State::Connected)
		{
			continue;
		}

		auto* client = new RemoteFileSystemClient(cci, this);
		m_peerClients.append(client);
		m_peerInterfaces.insert(client, cci);

		connect(client, &RemoteFileSystemClient::standardPathsReceived,
				this, [this, client](QUuid, const RemoteFileSystem::StandardPaths& paths) {
					m_peerStdPaths.insert(client, paths);
					const auto queued = m_peerQueuedRelativeDirs.take(client);
					for (const auto& primaryDir : queued)
					{
						const QString rel = RemoteFileSystemClient::normalizePathRelativeToHome(primaryDir, m_remoteStdPaths);
						const QString peerPath = rel.isEmpty()
													 ? paths.home
													 : RemoteFileSystemClient::joinPath(paths.home, rel);
						const auto reqId = client->requestListDirectory(peerPath, m_remoteModel->showHidden());
						m_peerRequestTargetDir.insert(reqId, primaryDir);
					}
				});

		connect(client, &RemoteFileSystemClient::directoryListed,
				this, [this, client](QUuid reqId, const QString&, const QList<RemoteFileSystem::Entry>& entries) {
					const QString primaryDir = m_peerRequestTargetDir.take(reqId);
					if (primaryDir.isEmpty())
					{
						return;
					}
					const auto cci = m_peerInterfaces.value(client);
					if (cci.isNull())
					{
						return;
					}
					const QString pcName = cci->computer().displayName();
					for (const auto& entry : entries)
					{
						const QString key = RemoteFileSystemClient::joinPath(primaryDir, entry.name).toLower();
						auto& peers = m_mergedEntryPeers[key];
						if (peers.contains(cci) == false)
						{
							peers.append(cci);
						}
					}

					const QString dirKey = primaryDir.toLower();
					if (m_primaryLoadedDirs.contains(dirKey))
					{
						m_remoteModel->mergeDirectoryEntries(primaryDir, entries, pcName);
					}
					else
					{
						m_bufferedPeerEntries[dirKey].append(BufferedPeerBatch{pcName, entries});
					}
				});

		connect(client, &RemoteFileSystemClient::directoryListFailed,
				this, [this](QUuid reqId, const QString&, RemoteFileSystem::ErrorCode, const QString&) {
					m_peerRequestTargetDir.remove(reqId);
				});

		client->requestStandardPaths();
	}
}



void FileManagerWindow::fetchPeersForDirectory(const QString& primaryDirPath)
{
	if (primaryDirPath.isEmpty() || primaryDirPath == RemoteFileSystem::virtualDrivesPath())
	{
		return;
	}

	ensurePeerClients();

	const QString rel = RemoteFileSystemClient::normalizePathRelativeToHome(primaryDirPath, m_remoteStdPaths);
	for (auto* client : std::as_const(m_peerClients))
	{
		const auto cci = m_peerInterfaces.value(client);
		if (cci.isNull() || cci == m_activeInterface)
		{
			continue;
		}
		if (m_peerStdPaths.contains(client) == false)
		{
			m_peerQueuedRelativeDirs[client].append(primaryDirPath);
			continue;
		}
		const auto& peerPaths = m_peerStdPaths[client];
		const QString peerTarget = rel.isEmpty()
									   ? peerPaths.home
									   : RemoteFileSystemClient::joinPath(peerPaths.home, rel);
		const auto reqId = client->requestListDirectory(peerTarget, m_remoteModel->showHidden());
		m_peerRequestTargetDir.insert(reqId, primaryDirPath);
	}
}



void FileManagerWindow::flushBufferedPeerEntries(const QString& primaryDirPath)
{
	const QString dirKey = primaryDirPath.toLower();
	if (m_activeInterface)
	{
		const QString pcName = m_activeInterface->computer().displayName();
		m_remoteModel->markPrimaryEntries(primaryDirPath, pcName);

		std::function<void(const QModelIndex&)> recordChildren = [&](const QModelIndex& parent) {
			const int count = m_remoteModel->rowCount(parent);
			for (int r = 0; r < count; ++r)
			{
				const auto idx = m_remoteModel->index(r, 0, parent);
				const auto e = m_remoteModel->entryForIndex(idx);
				if (e.path.isEmpty() == false)
				{
					auto& peers = m_mergedEntryPeers[e.path.toLower()];
					if (peers.contains(m_activeInterface) == false)
					{
						peers.append(m_activeInterface);
					}
				}
			}
		};
		if (primaryDirPath.compare(m_remoteModel->rootPath(), Qt::CaseInsensitive) == 0)
		{
			recordChildren({});
		}
		else
		{
			std::function<QModelIndex(const QModelIndex&)> findIdx = [&](const QModelIndex& parent) -> QModelIndex {
				for (int r = 0; r < m_remoteModel->rowCount(parent); ++r)
				{
					const auto idx = m_remoteModel->index(r, 0, parent);
					const auto e = m_remoteModel->entryForIndex(idx);
					if (e.path.compare(primaryDirPath, Qt::CaseInsensitive) == 0)
					{
						return idx;
					}
					if (e.isDir && m_remoteModel->hasChildren(idx))
					{
						const auto sub = findIdx(idx);
						if (sub.isValid())
						{
							return sub;
						}
					}
				}
				return {};
			};
			const auto found = findIdx({});
			if (found.isValid())
			{
				recordChildren(found);
			}
		}
	}

	const auto batches = m_bufferedPeerEntries.take(dirKey);
	for (const auto& batch : batches)
	{
		m_remoteModel->mergeDirectoryEntries(primaryDirPath, batch.entries, batch.sourceName);
	}
}
