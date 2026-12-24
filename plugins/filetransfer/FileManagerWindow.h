// SPDX-FileCopyrightText: 2026 Veyon Community
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <memory>

#include <QMainWindow>
#include <QStack>
#include <QTemporaryDir>

#include "ComputerControlInterface.h"
#include "RemoteFileSystemClient.h"

class QCheckBox;
class QComboBox;
class QFileSystemModel;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QProgressBar;
class QPushButton;
class QSortFilterProxyModel;
class QSplitter;
class QStackedWidget;
class QToolButton;
class QTreeView;

class FileTransferPlugin;
class RemoteFileSystemModel;

class FileManagerWindow : public QMainWindow
{
	Q_OBJECT
public:
	explicit FileManagerWindow(FileTransferPlugin* plugin,
							   const ComputerControlInterfaceList& interfaces,
							   QWidget* parent = nullptr);
	~FileManagerWindow() override;

protected:
	bool eventFilter(QObject* watched, QEvent* event) override;
	void closeEvent(QCloseEvent* event) override;

private:
	void setupUi();
	void connectToComputer(int index);
	void connectLeftRemoteComputer(int interfaceIndex);
	void setLeftSourceIndex(int comboIndex);
	bool isLeftRemoteMode() const;
	void updateTransferButtonLabels();

	// Local navigation
	void navigateLocal(const QString& path);
	void navigateLocalUp();
	void updateLocalSidebar();

	// Left remote navigation (PC-to-PC mode)
	void navigateLeftRemote(const QString& path, bool recordHistory = true);
	void navigateLeftRemoteBack();
	void navigateLeftRemoteForward();
	void navigateLeftRemoteUp();
	void updateLeftRemoteBreadcrumbs(const QString& path);
	void updateLeftRemoteSidebar();

	// Remote navigation
	void navigateRemote(const QString& path, bool recordHistory = true);
	void navigateRemoteBack();
	void navigateRemoteForward();
	void navigateRemoteUp();
	void updateRemoteBreadcrumbs(const QString& path);
	void updateRemoteSidebar();

	// File operations
	struct DownloadJob
	{
		QString sourceDir;
		QString pattern;
		QString targetLocalDir;
		FileCollectController::SubfolderHandling subfolderMode = FileCollectController::SubfolderHandling::NonRecursive;
		QString label;
		bool sourceIsLeft = false;
		QString destRelPrefix;
		QString effectiveSourceDir;
		ComputerControlInterfaceList targetInterfaces;
	};

	struct StagedDownloadState
	{
		bool active = false;
		QString targetLocalDir;
		bool sourceIsLeft = false;
		bool multiPc = false;
		std::unique_ptr<QTemporaryDir> tempDir;
		QList<DownloadJob> jobs;
	};

	struct RelayState
	{
		bool active = false;
		bool downloadingPhase = false;
		bool uploadingPhase = false;
		ComputerControlInterface::Pointer sourceInterface;
		ComputerControlInterfaceList targetInterfaces;
		RemoteFileSystem::StandardPaths sourceStdPaths;
		RemoteFileSystem::StandardPaths targetStdPaths;
		QString targetRemoteDir;
		QString sourceLabel;
		QString targetLabel;
		QStringList topLevelItems;
		bool refreshLeft = false;
		bool refreshRight = false;
		std::unique_ptr<QTemporaryDir> tempDir;
	};

	void uploadLocalPaths(const QStringList& localPaths, const QString& targetRemoteDir);
	void downloadRemotePaths(const QStringList& remotePaths, const QString& targetLocalDir, bool sourceIsLeft = false);
	void startRelayTransfer(const QStringList& sourcePaths,
							bool sourceIsLeft,
							const QString& targetRemoteDir,
							bool targetIsLeft);
	void startRelayToInterfaces(const QStringList& sourcePaths,
								const ComputerControlInterface::Pointer& sourceInterface,
								const RemoteFileSystemModel* sourceModel,
								const RemoteFileSystem::StandardPaths& sourceStdPaths,
								const ComputerControlInterfaceList& targetInterfaces,
								const RemoteFileSystem::StandardPaths& targetStdPaths,
								const QString& targetRemoteDir,
								bool refreshLeft,
								bool refreshRight);
	void beginRelayUploadPhase();
	void clearRelayState();
	void clearStagedDownloadState();
	void resolveStagedDownloads();
	void startNextDownloadJob();
	void uploadSelectedLocal();
	void downloadSelectedRemote();
	void createRemoteFolder();
	void createLeftRemoteFolder();
	void renameSelectedRemote();
	void deleteSelectedRemote();
	void openSelectedRemote(bool revealInFinder);
	void copySelectedRemotePath();
	void showRemoteContextMenu(const QPoint& pos);
	void showLeftRemoteContextMenu(const QPoint& pos);
	void showLocalContextMenu(const QPoint& pos);

	void showErrorBanner(const QString& message);
	void hideErrorBanner();
	void setTransferBusy(bool busy, const QString& label = {});
	void ensurePeerClients();
	void fetchPeersForDirectory(const QString& primaryDirPath);
	void flushBufferedPeerEntries(const QString& primaryDirPath);
	ComputerControlInterfaceList uploadTargetInterfaces() const;

	FileTransferPlugin* m_plugin = nullptr;
	ComputerControlInterfaceList m_interfaces;
	ComputerControlInterface::Pointer m_activeInterface;

	RemoteFileSystemClient* m_remoteClient = nullptr;
	RemoteFileSystemModel* m_remoteModel = nullptr;
	QSortFilterProxyModel* m_remoteProxy = nullptr;
	RemoteFileSystem::StandardPaths m_remoteStdPaths;

	// Left-pane remote browser for PC-to-PC drag & drop
	ComputerControlInterface::Pointer m_leftRemoteInterface;
	RemoteFileSystemClient* m_leftRemoteClient = nullptr;
	RemoteFileSystemModel* m_leftRemoteModel = nullptr;
	QSortFilterProxyModel* m_leftRemoteProxy = nullptr;
	RemoteFileSystem::StandardPaths m_leftRemoteStdPaths;
	QStack<QString> m_leftBackHistory;
	QStack<QString> m_leftForwardHistory;
	bool m_initialLeftRemoteNavDone = false;

	struct BufferedPeerBatch
	{
		QString sourceName;
		QList<RemoteFileSystem::Entry> entries;
	};
	QList<RemoteFileSystemClient*> m_peerClients;
	QHash<RemoteFileSystemClient*, ComputerControlInterface::Pointer> m_peerInterfaces;
	QHash<RemoteFileSystemClient*, RemoteFileSystem::StandardPaths> m_peerStdPaths;
	QHash<RemoteFileSystemClient*, QStringList> m_peerQueuedRelativeDirs;
	QHash<QUuid, QString> m_peerRequestTargetDir;
	QHash<QString, QList<BufferedPeerBatch>> m_bufferedPeerEntries;
	QSet<QString> m_primaryLoadedDirs;
	QHash<QString, QList<ComputerControlInterface::Pointer>> m_mergedEntryPeers;

	QFileSystemModel* m_localModel = nullptr;
	QString m_localCurrentPath;

	QStack<QString> m_backHistory;
	QStack<QString> m_forwardHistory;
	bool m_initialRemoteNavDone = false;
	bool m_transferActive = false;
	bool m_downloadInProgress = false;
	QList<DownloadJob> m_downloadQueue;
	int m_downloadJobIndex = 0;
	int m_downloadJobTotal = 0;
	QString m_lastUploadRemoteDir;
	RelayState m_relay;
	StagedDownloadState m_stagedDownload;

	// Header / toolbar controls
	QComboBox* m_computerCombo = nullptr;
	QComboBox* m_leftSourceCombo = nullptr;
	QCheckBox* m_applyToAllCheck = nullptr;
	QCheckBox* m_downloadFromAllCheck = nullptr;
	QCheckBox* m_groupByComputerCheck = nullptr;
	QToolButton* m_toggleLocalPaneBtn = nullptr;
	QToolButton* m_uploadBtn = nullptr;
	QToolButton* m_downloadBtn = nullptr;
	QToolButton* m_newFolderBtn = nullptr;
	QToolButton* m_refreshBtn = nullptr;
	QCheckBox* m_showHiddenCheck = nullptr;

	// Main splitter
	QSplitter* m_mainSplitter = nullptr;
	QWidget* m_localPane = nullptr;
	QWidget* m_remotePane = nullptr;
	QStackedWidget* m_leftStack = nullptr;

	// Local pane widgets
	QToolButton* m_localUpBtn = nullptr;
	QLineEdit* m_localPathEdit = nullptr;
	QListWidget* m_localSidebar = nullptr;
	QTreeView* m_localTreeView = nullptr;

	// Left remote pane widgets (PC-to-PC mode)
	QToolButton* m_leftRemoteBackBtn = nullptr;
	QToolButton* m_leftRemoteForwardBtn = nullptr;
	QToolButton* m_leftRemoteUpBtn = nullptr;
	QLineEdit* m_leftRemoteFilterEdit = nullptr;
	QWidget* m_leftRemoteBreadcrumbBar = nullptr;
	QHBoxLayout* m_leftRemoteBreadcrumbLayout = nullptr;
	QListWidget* m_leftRemoteSidebar = nullptr;
	QTreeView* m_leftRemoteTreeView = nullptr;

	// Remote pane widgets
	QToolButton* m_remoteBackBtn = nullptr;
	QToolButton* m_remoteForwardBtn = nullptr;
	QToolButton* m_remoteUpBtn = nullptr;
	QLineEdit* m_remoteFilterEdit = nullptr;
	QWidget* m_remoteBreadcrumbBar = nullptr;
	QHBoxLayout* m_remoteBreadcrumbLayout = nullptr;
	QLabel* m_errorBanner = nullptr;
	QListWidget* m_remoteSidebar = nullptr;
	QTreeView* m_remoteTreeView = nullptr;

	// Bottom transfer bar
	QWidget* m_transferBar = nullptr;
	QLabel* m_transferLabel = nullptr;
	QProgressBar* m_transferProgress = nullptr;
	QPushButton* m_cancelTransferBtn = nullptr;
	QLabel* m_statusLabel = nullptr;
};
