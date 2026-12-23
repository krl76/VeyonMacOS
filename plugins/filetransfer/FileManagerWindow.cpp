// SPDX-FileCopyrightText: 2026 Veyon Community
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDataStream>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QFileSystemModel>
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

FileManagerWindow::FileManagerWindow(FileTransferPlugin* plugin,
									 const ComputerControlInterfaceList& interfaces,
									 QWidget* parent) :
	QMainWindow(parent),
	m_plugin(plugin),
	m_interfaces(interfaces),
	m_remoteClient(new RemoteFileSystemClient({}, this)),
	m_remoteModel(new RemoteFileSystemModel(m_remoteClient, this)),
	m_remoteProxy(new QSortFilterProxyModel(this)),
	m_localModel(new QFileSystemModel(this))
{
	setAttribute(Qt::WA_DeleteOnClose);
	setupUi();

	// Configure local model
	m_localModel->setRootPath(QDir::rootPath());
	m_localModel->setFilter(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::AllDirs);
	m_localTreeView->setModel(m_localModel);
	m_localTreeView->setColumnWidth(0, 260);
	m_localTreeView->setColumnWidth(1, 80);
	m_localTreeView->setColumnWidth(2, 90);
	updateLocalSidebar();
	navigateLocal(QDir::homePath());

	// Configure remote model
	m_remoteProxy->setSourceModel(m_remoteModel);
	m_remoteProxy->setFilterCaseSensitivity(Qt::CaseInsensitive);
	m_remoteProxy->setFilterKeyColumn(RemoteFileSystemModel::NameColumn);
	m_remoteProxy->setRecursiveFilteringEnabled(true);
	m_remoteTreeView->setModel(m_remoteProxy);
	m_remoteTreeView->setColumnWidth(RemoteFileSystemModel::NameColumn, 260);
	m_remoteTreeView->setColumnWidth(RemoteFileSystemModel::SizeColumn, 80);
	m_remoteTreeView->setColumnWidth(RemoteFileSystemModel::TypeColumn, 95);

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
					showErrorBanner(error.isEmpty() ? tr("Remote operation failed.") : error);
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
		m_statusLabel->setText(tr("Remote: %1").arg(resolvedPath));
	});

	connect(m_remoteModel, &RemoteFileSystemModel::loadingChanged, this, [this](bool loading) {
		if (loading)
		{
			m_statusLabel->setText(tr("Loading remote folder..."));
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
				m_transferProgress->setValue(pct);
			}
		});
		connect(transferCtrl, &FileTransferController::finished, this, [this]() {
			if (m_transferActive)
			{
				setTransferBusy(false);
				m_statusLabel->setText(tr("Upload finished."));
				if (m_lastUploadRemoteDir.isEmpty() == false)
				{
					m_remoteModel->refreshPath(m_lastUploadRemoteDir);
				}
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
				const int overall = (done * 100 + collectCtrl->overallProgress()) / total;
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
				setTransferBusy(false);
				m_statusLabel->setText(tr("Download finished."));
			}
			else if (m_transferActive)
			{
				setTransferBusy(false);
				m_statusLabel->setText(tr("Download finished."));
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
		showErrorBanner(tr("No connected remote computers available."));
	}

	const auto avail = screen()->availableSize();
	resize(qMin(1280, avail.width() * 4 / 5), qMin(760, avail.height() * 4 / 5));
}



FileManagerWindow::~FileManagerWindow() = default;



void FileManagerWindow::closeEvent(QCloseEvent* event)
{
	if (m_remoteClient)
	{
		m_remoteClient->stopRemoteWorker();
	}
	QMainWindow::closeEvent(event);
}



bool FileManagerWindow::eventFilter(QObject* watched, QEvent* event)
{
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
	setWindowTitle(tr("File manager"));
	const QString darkSuffix = VeyonCore::useDarkMode() ? QStringLiteral("-dark") : QString();
	setWindowIcon(QIcon(QStringLiteral(":/core/document-open%1.png").arg(darkSuffix)));

	auto* central = new QWidget(this);
	auto* rootLayout = new QVBoxLayout(central);
	rootLayout->setContentsMargins(10, 8, 10, 8);
	rootLayout->setSpacing(8);
	setCentralWidget(central);

	// Top action bar
	auto* topBar = new QHBoxLayout();
	topBar->setSpacing(6);

	if (m_interfaces.size() > 1)
	{
		topBar->addWidget(new QLabel(tr("Computer:"), central));
		m_computerCombo = new QComboBox(central);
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
		topBar->addWidget(m_computerCombo);

		m_applyToAllCheck = new QCheckBox(tr("Upload to all %1 selected computers").arg(m_interfaces.size()), central);
		m_applyToAllCheck->setToolTip(tr("When enabled, files dropped or uploaded are sent to all selected computers using a Home-relative path."));
		topBar->addWidget(m_applyToAllCheck);
	}

	topBar->addStretch(1);

	m_uploadBtn = new QToolButton(central);
	m_uploadBtn->setText(tr("Upload →"));
	m_uploadBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	m_uploadBtn->setIcon(QIcon(QStringLiteral(":/filetransfer/distribute-files%1.png").arg(darkSuffix)));
	m_uploadBtn->setToolTip(tr("Upload selected local files or folders to the current remote folder"));
	connect(m_uploadBtn, &QToolButton::clicked, this, &FileManagerWindow::uploadSelectedLocal);
	topBar->addWidget(m_uploadBtn);

	m_downloadBtn = new QToolButton(central);
	m_downloadBtn->setText(tr("← Download"));
	m_downloadBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	m_downloadBtn->setIcon(QIcon(QStringLiteral(":/filetransfer/collect-files.png")));
	m_downloadBtn->setToolTip(tr("Download selected remote files to the current local folder"));
	connect(m_downloadBtn, &QToolButton::clicked, this, &FileManagerWindow::downloadSelectedRemote);
	topBar->addWidget(m_downloadBtn);

	m_newFolderBtn = new QToolButton(central);
	m_newFolderBtn->setText(tr("New folder"));
	m_newFolderBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	m_newFolderBtn->setIcon(QIcon(QStringLiteral(":/core/list-add.png")));
	connect(m_newFolderBtn, &QToolButton::clicked, this, &FileManagerWindow::createRemoteFolder);
	topBar->addWidget(m_newFolderBtn);

	m_refreshBtn = new QToolButton(central);
	m_refreshBtn->setIcon(style()->standardIcon(QStyle::SP_BrowserReload));
	m_refreshBtn->setToolTip(tr("Refresh remote folder"));
	connect(m_refreshBtn, &QToolButton::clicked, this, [this]() {
		m_remoteModel->refresh();
	});
	topBar->addWidget(m_refreshBtn);

	m_showHiddenCheck = new QCheckBox(tr("Hidden"), central);
	connect(m_showHiddenCheck, &QCheckBox::toggled, this, [this](bool checked) {
		m_remoteModel->setShowHidden(checked);
		auto filters = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::AllDirs;
		if (checked)
		{
			filters |= QDir::Hidden;
		}
		m_localModel->setFilter(filters);
	});
	topBar->addWidget(m_showHiddenCheck);

	m_toggleLocalPaneBtn = new QToolButton(central);
	m_toggleLocalPaneBtn->setText(tr("Local pane"));
	m_toggleLocalPaneBtn->setCheckable(true);
	m_toggleLocalPaneBtn->setChecked(true);
	m_toggleLocalPaneBtn->setToolTip(tr("Show or hide the local Mac pane (you can always drag & drop directly from Finder)"));
	connect(m_toggleLocalPaneBtn, &QToolButton::toggled, this, [this](bool visible) {
		m_localPane->setVisible(visible);
	});
	topBar->addWidget(m_toggleLocalPaneBtn);

	rootLayout->addLayout(topBar);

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

	// --- LEFT PANE (LOCAL) ---
	m_localPane = new QWidget(m_mainSplitter);
	auto* localLayout = new QVBoxLayout(m_localPane);
	localLayout->setContentsMargins(0, 0, 4, 0);
	localLayout->setSpacing(6);

	auto* localHeader = new QHBoxLayout();
	auto* localTitle = new QLabel(tr("This computer"), m_localPane);
	QFont boldFont = localTitle->font();
	boldFont.setBold(true);
	localTitle->setFont(boldFont);
	localHeader->addWidget(localTitle);

	m_localUpBtn = new QToolButton(m_localPane);
	m_localUpBtn->setIcon(QIcon(QStringLiteral(":/core/go-up%1.png").arg(darkSuffix)));
	m_localUpBtn->setToolTip(tr("Parent folder"));
	connect(m_localUpBtn, &QToolButton::clicked, this, &FileManagerWindow::navigateLocalUp);
	localHeader->addWidget(m_localUpBtn);

	m_localPathEdit = new QLineEdit(m_localPane);
	connect(m_localPathEdit, &QLineEdit::returnPressed, this, [this]() {
		const auto p = m_localPathEdit->text().trimmed();
		if (QFileInfo(p).isDir())
		{
			navigateLocal(p);
		}
	});
	localHeader->addWidget(m_localPathEdit, 1);
	localLayout->addLayout(localHeader);

	auto* localSplitter = new QSplitter(Qt::Horizontal, m_localPane);
	m_localSidebar = new QListWidget(localSplitter);
	m_localSidebar->setMinimumWidth(115);
	m_localSidebar->setMaximumWidth(160);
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
	localLayout->addWidget(localSplitter, 1);

	// --- RIGHT PANE (REMOTE) ---
	m_remotePane = new QWidget(m_mainSplitter);
	auto* remoteLayout = new QVBoxLayout(m_remotePane);
	remoteLayout->setContentsMargins(4, 0, 0, 0);
	remoteLayout->setSpacing(6);

	auto* remoteHeader = new QHBoxLayout();
	auto* remoteTitle = new QLabel(tr("Remote computer"), m_remotePane);
	remoteTitle->setFont(boldFont);
	remoteHeader->addWidget(remoteTitle);

	m_remoteBackBtn = new QToolButton(m_remotePane);
	m_remoteBackBtn->setIcon(QIcon(QStringLiteral(":/core/go-previous%1.png").arg(darkSuffix)));
	m_remoteBackBtn->setEnabled(false);
	connect(m_remoteBackBtn, &QToolButton::clicked, this, &FileManagerWindow::navigateRemoteBack);
	remoteHeader->addWidget(m_remoteBackBtn);

	m_remoteForwardBtn = new QToolButton(m_remotePane);
	m_remoteForwardBtn->setIcon(QIcon(QStringLiteral(":/core/go-next%1.png").arg(darkSuffix)));
	m_remoteForwardBtn->setEnabled(false);
	connect(m_remoteForwardBtn, &QToolButton::clicked, this, &FileManagerWindow::navigateRemoteForward);
	remoteHeader->addWidget(m_remoteForwardBtn);

	m_remoteUpBtn = new QToolButton(m_remotePane);
	m_remoteUpBtn->setIcon(QIcon(QStringLiteral(":/core/go-up%1.png").arg(darkSuffix)));
	connect(m_remoteUpBtn, &QToolButton::clicked, this, &FileManagerWindow::navigateRemoteUp);
	remoteHeader->addWidget(m_remoteUpBtn);

	remoteHeader->addStretch(1);

	m_remoteFilterEdit = new QLineEdit(m_remotePane);
	m_remoteFilterEdit->setPlaceholderText(tr("Filter remote files..."));
	m_remoteFilterEdit->setClearButtonEnabled(true);
	m_remoteFilterEdit->setMaximumWidth(220);
	connect(m_remoteFilterEdit, &QLineEdit::textChanged, this, [this](const QString& text) {
		m_remoteProxy->setFilterFixedString(text);
	});
	remoteHeader->addWidget(m_remoteFilterEdit);
	remoteLayout->addLayout(remoteHeader);

	// Remote breadcrumbs
	m_remoteBreadcrumbBar = new QWidget(m_remotePane);
	m_remoteBreadcrumbLayout = new QHBoxLayout(m_remoteBreadcrumbBar);
	m_remoteBreadcrumbLayout->setContentsMargins(2, 0, 2, 0);
	m_remoteBreadcrumbLayout->setSpacing(2);
	m_remoteBreadcrumbLayout->addStretch(1);
	remoteLayout->addWidget(m_remoteBreadcrumbBar);

	auto* remoteSplitter = new QSplitter(Qt::Horizontal, m_remotePane);
	m_remoteSidebar = new QListWidget(remoteSplitter);
	m_remoteSidebar->setMinimumWidth(115);
	m_remoteSidebar->setMaximumWidth(160);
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
	m_remoteTreeView->setExpandsOnDoubleClick(false);
	m_remoteTreeView->setSelectionMode(QAbstractItemView::ExtendedSelection);
	m_remoteTreeView->setDragEnabled(true);
	m_remoteTreeView->setAcceptDrops(true);
	m_remoteTreeView->setDropIndicatorShown(true);
	m_remoteTreeView->setDragDropMode(QAbstractItemView::DragDrop);
	m_remoteTreeView->setDefaultDropAction(Qt::CopyAction);
	m_remoteTreeView->setContextMenuPolicy(Qt::CustomContextMenu);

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
	m_transferLabel = new QLabel(m_transferBar);
	m_transferProgress = new QProgressBar(m_transferBar);
	m_transferProgress->setRange(0, 100);
	m_cancelTransferBtn = new QPushButton(tr("Cancel"), m_transferBar);
	connect(m_cancelTransferBtn, &QPushButton::clicked, this, [this]() {
		m_downloadQueue.clear();
		m_downloadInProgress = false;
		m_downloadJobIndex = 0;
		m_downloadJobTotal = 0;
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
	m_statusLabel = new QLabel(tr("Ready"), this);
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
	setWindowTitle(tr("File manager — %1").arg(m_activeInterface->computer().displayName()));

	m_remoteClient->setComputerControlInterface(m_activeInterface);
	m_remoteClient->requestStandardPaths();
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

	addPlace(tr("Home"), QDir::homePath(), homeIcon);
	addPlace(tr("Desktop"), QStandardPaths::writableLocation(QStandardPaths::DesktopLocation), folderIcon);
	addPlace(tr("Documents"), QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation), folderIcon);
	addPlace(tr("Downloads"), QStandardPaths::writableLocation(QStandardPaths::DownloadLocation), folderIcon);
#ifdef Q_OS_MACOS
	addPlace(tr("Applications"), QStringLiteral("/Applications"), appIcon);
#endif
	addPlace(tr("Root (/)"), QDir::rootPath(), driveIcon);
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

	addPlace(tr("Home"), m_remoteStdPaths.home, homeIcon);
	addPlace(tr("Desktop"), m_remoteStdPaths.desktop, folderIcon);
	addPlace(tr("Documents"), m_remoteStdPaths.documents, folderIcon);
	addPlace(tr("Downloads"), m_remoteStdPaths.downloads, folderIcon);
	addPlace(m_remoteStdPaths.isWindows ? tr("Program Files") : tr("Applications"),
			 m_remoteStdPaths.applications, appIcon);
	if (m_remoteStdPaths.applicationsX86.isEmpty() == false)
	{
		addPlace(tr("Program Files (x86)"), m_remoteStdPaths.applicationsX86, appIcon);
	}

	if (m_remoteStdPaths.isWindows)
	{
		addPlace(tr("This PC"), RemoteFileSystem::virtualDrivesPath(), driveIcon);
		for (const auto& drive : m_remoteStdPaths.drives)
		{
			const QString label = drive.endsWith(QLatin1Char('/')) ? drive.left(drive.size() - 1) : drive;
			addPlace(label, drive, driveIcon);
		}
	}
	else
	{
		addPlace(tr("Root (/)"), m_remoteStdPaths.root, driveIcon);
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
		showErrorBanner(tr("Another file transfer is already in progress."));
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
	ctrl->setInterfaces(targets);
	ctrl->setFiles(localPaths);
	ctrl->setDestinationDirectory(effectiveDest);
	ctrl->setFlags(FileTransferController::Flags(FileTransferController::Transfer) | FileTransferController::OverwriteExistingFiles);

	setTransferBusy(true, tr("Uploading to %1...").arg(targetRemoteDir));
	ctrl->start();
}



namespace {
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



void FileManagerWindow::downloadRemotePaths(const QStringList& remotePaths, const QString& targetLocalDir)
{
	if (remotePaths.isEmpty() || targetLocalDir.isEmpty() || m_activeInterface.isNull())
	{
		return;
	}
	if (m_transferActive)
	{
		showErrorBanner(tr("Another file transfer is already in progress."));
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
		const bool found = findRemoteEntryRecursive(m_remoteModel, path, entry);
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
			jobs.append(job);
		}
		else
		{
			const QString parentDir = RemoteFileSystemClient::parentPath(path, m_remoteStdPaths);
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
		jobs.append(job);
	}

	if (jobs.isEmpty())
	{
		return;
	}

	m_downloadQueue = std::move(jobs);
	m_downloadJobIndex = 0;
	m_downloadJobTotal = m_downloadQueue.size();
	m_downloadInProgress = true;

	setTransferBusy(true, tr("Downloading to %1...").arg(targetLocalDir));
	startNextDownloadJob();
}



void FileManagerWindow::startNextDownloadJob()
{
	if (m_downloadInProgress == false || m_downloadQueue.isEmpty() || m_activeInterface.isNull())
	{
		m_downloadInProgress = false;
		m_downloadQueue.clear();
		m_downloadJobIndex = 0;
		m_downloadJobTotal = 0;
		setTransferBusy(false);
		return;
	}

	auto* ctrl = m_plugin->fileCollectController();
	if (ctrl == nullptr)
	{
		m_downloadInProgress = false;
		m_downloadQueue.clear();
		setTransferBusy(false);
		return;
	}

	const DownloadJob job = m_downloadQueue.takeFirst();
	m_downloadJobIndex++;

	if (job.subfolderMode == FileCollectController::SubfolderHandling::Recursive)
	{
		QDir().mkpath(job.targetLocalDir);
	}

	ctrl->setInterfaces({m_activeInterface});
	if (ctrl->collections().isEmpty())
	{
		showErrorBanner(tr("The remote computer is not connected or no user is logged in."));
		m_downloadQueue.clear();
		m_downloadInProgress = false;
		setTransferBusy(false);
		return;
	}

	ctrl->setCollectionName({});
	ctrl->setGroupingMode(FileCollectController::CollectedFilesGroupingMode::None);
	ctrl->setDestinationDirectory(job.targetLocalDir);
	ctrl->setCollectSourceDirectory(job.sourceDir);
	ctrl->setFilePattern(job.pattern);
	ctrl->setSubfolderHandling(job.subfolderMode);

	if (m_downloadJobTotal > 1)
	{
		m_transferLabel->setText(tr("Downloading (%1/%2): %3...")
									 .arg(m_downloadJobIndex)
									 .arg(m_downloadJobTotal)
									 .arg(job.label));
	}
	else
	{
		m_transferLabel->setText(tr("Downloading %1...").arg(job.label));
	}

	ctrl->start();
}



void FileManagerWindow::uploadSelectedLocal()
{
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
		downloadRemotePaths(paths, m_localCurrentPath);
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
	const QString name = QInputDialog::getText(this, tr("New folder"),
											   tr("Enter a name for the new folder in \"%1\":").arg(currentDir),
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
	const QString newName = QInputDialog::getText(this, tr("Rename"),
												  tr("New name for \"%1\":").arg(entry.name),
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
							? tr("Move \"%1\" to Trash on the remote computer?").arg(names.first())
							: tr("Move %1 selected items to Trash on the remote computer?").arg(paths.size());

	if (QMessageBox::question(this, tr("Move to Trash"), msg, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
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
		m_statusLabel->setText(tr("Copied path: %1").arg(path));
	}
}



void FileManagerWindow::showRemoteContextMenu(const QPoint& pos)
{
	const auto rows = m_remoteTreeView->selectionModel()->selectedRows();
	const bool hasSelection = rows.isEmpty() == false;

	QMenu menu(this);
	if (hasSelection)
	{
		menu.addAction(tr("Download to local folder"), this, &FileManagerWindow::downloadSelectedRemote);
		menu.addSeparator();
		menu.addAction(tr("Open on remote computer"), this, [this]() { openSelectedRemote(false); });
		menu.addAction(m_remoteStdPaths.isWindows
						   ? tr("Show in Explorer on remote computer")
						   : tr("Show in Finder on remote computer"),
					   this, [this]() { openSelectedRemote(true); });
		menu.addSeparator();
		if (rows.size() == 1)
		{
			menu.addAction(tr("Rename..."), this, &FileManagerWindow::renameSelectedRemote);
		}
		menu.addAction(tr("Move to Trash"), this, &FileManagerWindow::deleteSelectedRemote);
		menu.addSeparator();
	}

	menu.addAction(tr("New folder..."), this, &FileManagerWindow::createRemoteFolder);
	menu.addAction(tr("Copy path"), this, &FileManagerWindow::copySelectedRemotePath);
	menu.addAction(tr("Refresh"), this, [this]() { m_remoteModel->refresh(); });

	menu.exec(m_remoteTreeView->viewport()->mapToGlobal(pos));
}



void FileManagerWindow::showLocalContextMenu(const QPoint& pos)
{
	const auto rows = m_localTreeView->selectionModel()->selectedRows();
	if (rows.isEmpty())
	{
		return;
	}

	QMenu menu(this);
	menu.addAction(tr("Upload to remote folder"), this, &FileManagerWindow::uploadSelectedLocal);
	menu.addAction(tr("Show in Finder"), this, [this, rows]() {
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
