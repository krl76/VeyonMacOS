// SPDX-FileCopyrightText: 2026 Veyon Community
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QAbstractItemModel>
#include <QFileIconProvider>
#include <QHash>
#include <QList>
#include <QUrl>
#include <QUuid>

#include "RemoteFileSystemClient.h"

class VEYON_CORE_EXPORT RemoteFileSystemModel : public QAbstractItemModel
{
	Q_OBJECT
public:
	enum Column
	{
		NameColumn = 0,
		SizeColumn,
		TypeColumn,
		ModifiedColumn,
		ColumnCount
	};

	enum CustomRole
	{
		PathRole = Qt::UserRole + 1,
		IsDirRole,
		IsAppBundleRole,
		IsNavigableFolderRole,
		SizeRole,
		ModifiedRole,
	};

	static constexpr auto RemotePathsMimeType = "application/x-veyon-remote-paths";

	explicit RemoteFileSystemModel(RemoteFileSystemClient* client, QObject* parent = nullptr);
	~RemoteFileSystemModel() override;

	void setRootPath(const QString& path);
	QString rootPath() const
	{
		return m_rootPath;
	}

	void setDirectoriesOnly(bool dirsOnly);
	void setShowHidden(bool showHidden);
	bool showHidden() const
	{
		return m_showHidden;
	}

	void setMergeMode(bool enabled, const QString& primarySourceName = {});
	bool mergeMode() const
	{
		return m_mergeMode;
	}
	void mergeDirectoryEntries(const QString& targetDirPath,
							   const QList<RemoteFileSystem::Entry>& entries,
							   const QString& sourceName);
	void markPrimaryEntries(const QString& targetDirPath, const QString& sourceName);
	QStringList sourcesForPath(const QString& path) const;

	void refresh();
	void refreshPath(const QString& path);

	RemoteFileSystem::Entry entryForIndex(const QModelIndex& index) const;
	QString pathForIndex(const QModelIndex& index) const;

	// QAbstractItemModel interface
	QModelIndex index(int row, int column, const QModelIndex& parent = {}) const override;
	QModelIndex parent(const QModelIndex& child) const override;
	int rowCount(const QModelIndex& parent = {}) const override;
	int columnCount(const QModelIndex& parent = {}) const override;
	QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
	QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;
	bool hasChildren(const QModelIndex& parent = {}) const override;
	bool canFetchMore(const QModelIndex& parent) const override;
	void fetchMore(const QModelIndex& parent) override;

	// Drag & Drop support
	Qt::ItemFlags flags(const QModelIndex& index) const override;
	Qt::DropActions supportedDropActions() const override;
	Qt::DropActions supportedDragActions() const override;
	QStringList mimeTypes() const override;
	QMimeData* mimeData(const QModelIndexList& indexes) const override;
	bool canDropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column, const QModelIndex& parent) const override;
	bool dropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column, const QModelIndex& parent) override;

Q_SIGNALS:
	void rootPathChanged(const QString& resolvedPath);
	void loadingChanged(bool loading);
	void errorOccurred(RemoteFileSystem::ErrorCode code, const QString& message);
	void directoryRequested(const QString& path);
	void primaryDirectoryLoaded(const QString& path);
	void localUrlsDropped(const QList<QUrl>& urls, const QString& targetRemoteDir);
	void remotePathsDropped(const QStringList& remotePaths, const QString& targetRemoteDir);

private:
	struct Node
	{
		RemoteFileSystem::Entry entry;
		Node* parent = nullptr;
		QList<Node*> children;
		bool fetched = false;
		bool fetching = false;

		~Node()
		{
			qDeleteAll(children);
		}
	};

	Node* nodeForIndex(const QModelIndex& index) const;
	QModelIndex indexForNode(Node* node, int column = 0) const;
	Node* findNodeByPath(Node* root, const QString& path) const;
	void fetchNode(Node* node);
	void onDirectoryListed(QUuid requestId, const QString& path, const QList<RemoteFileSystem::Entry>& entries);
	void onDirectoryListFailed(QUuid requestId, const QString& path, RemoteFileSystem::ErrorCode code, const QString& error);
	QIcon iconForEntry(const RemoteFileSystem::Entry& entry) const;
	static QString formatSize(qint64 bytes);
	static QString typeDescription(const RemoteFileSystem::Entry& entry);

	RemoteFileSystemClient* m_client = nullptr;
	Node* m_rootNode = nullptr;
	QString m_rootPath;
	bool m_directoriesOnly = false;
	bool m_showHidden = false;
	bool m_mergeMode = false;
	QString m_primarySourceName;
	QHash<QString, QStringList> m_entrySources;
	QHash<QUuid, Node*> m_pendingNodes;
	mutable QFileIconProvider m_iconProvider;
};
