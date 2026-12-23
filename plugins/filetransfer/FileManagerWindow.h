// SPDX-FileCopyrightText: 2026 Veyon Community
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QMainWindow>
#include <QStack>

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

	// Local navigation
	void navigateLocal(const QString& path);
	void navigateLocalUp();
	void updateLocalSidebar();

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
	};

	void uploadLocalPaths(const QStringList& localPaths, const QString& targetRemoteDir);
	void downloadRemotePaths(const QStringList& remotePaths, const QString& targetLocalDir);
	void startNextDownloadJob();
	void uploadSelectedLocal();
	void downloadSelectedRemote();
	void createRemoteFolder();
	void renameSelectedRemote();
	void deleteSelectedRemote();
	void openSelectedRemote(bool revealInFinder);
	void copySelectedRemotePath();
	void showRemoteContextMenu(const QPoint& pos);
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

	// Header / toolbar controls
	QComboBox* m_computerCombo = nullptr;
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

	// Local pane widgets
	QToolButton* m_localUpBtn = nullptr;
	QLineEdit* m_localPathEdit = nullptr;
	QListWidget* m_localSidebar = nullptr;
	QTreeView* m_localTreeView = nullptr;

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
