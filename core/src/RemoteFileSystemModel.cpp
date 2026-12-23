// SPDX-FileCopyrightText: 2026 Veyon Community
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QApplication>
#include <QDataStream>
#include <QDateTime>
#include <QFileInfo>
#include <QIODevice>
#include <QLocale>
#include <QMimeData>
#include <QStyle>

#include "RemoteFileSystemModel.h"

RemoteFileSystemModel::RemoteFileSystemModel(RemoteFileSystemClient* client, QObject* parent) :
	QAbstractItemModel(parent),
	m_client(client),
	m_rootNode(new Node())
{
	if (m_client)
	{
		connect(m_client, &RemoteFileSystemClient::directoryListed,
				this, &RemoteFileSystemModel::onDirectoryListed);
		connect(m_client, &RemoteFileSystemClient::directoryListFailed,
				this, &RemoteFileSystemModel::onDirectoryListFailed);
	}
}



RemoteFileSystemModel::~RemoteFileSystemModel()
{
	delete m_rootNode;
}



void RemoteFileSystemModel::setRootPath(const QString& path)
{
	beginResetModel();
	m_pendingNodes.clear();
	m_entrySources.clear();
	delete m_rootNode;
	m_rootNode = new Node();
	m_rootNode->entry.path = path;
	m_rootNode->entry.isDir = true;
	m_rootPath = path;
	endResetModel();

	fetchNode(m_rootNode);
}



void RemoteFileSystemModel::setMergeMode(bool enabled, const QString& primarySourceName)
{
	const bool changed = (m_mergeMode != enabled || m_primarySourceName != primarySourceName);
	m_mergeMode = enabled;
	m_primarySourceName = primarySourceName;
	if (changed && m_rootPath.isEmpty() == false)
	{
		refresh();
	}
}



void RemoteFileSystemModel::markPrimaryEntries(const QString& targetDirPath, const QString& sourceName)
{
	if (sourceName.isEmpty())
	{
		return;
	}
	auto* node = findNodeByPath(m_rootNode, targetDirPath);
	if (node == nullptr)
	{
		return;
	}
	for (auto* child : std::as_const(node->children))
	{
		auto& list = m_entrySources[child->entry.path.toLower()];
		if (list.contains(sourceName) == false)
		{
			list.append(sourceName);
		}
	}
	if (node->children.isEmpty() == false)
	{
		const QModelIndex parentIdx = indexForNode(node);
		Q_EMIT dataChanged(index(0, SizeColumn, parentIdx), index(node->children.size() - 1, SizeColumn, parentIdx));
	}
}



void RemoteFileSystemModel::mergeDirectoryEntries(const QString& targetDirPath,
												  const QList<RemoteFileSystem::Entry>& entries,
												  const QString& sourceName)
{
	if (m_rootNode == nullptr)
	{
		return;
	}

	Node* node = nullptr;
	if (targetDirPath.compare(m_rootPath, Qt::CaseInsensitive) == 0 || targetDirPath.isEmpty())
	{
		node = m_rootNode;
	}
	else
	{
		node = findNodeByPath(m_rootNode, targetDirPath);
	}
	if (node == nullptr)
	{
		return;
	}

	const QModelIndex parentIdx = indexForNode(node);
	QList<RemoteFileSystem::Entry> toInsert;

	for (const auto& rawEntry : entries)
	{
		if (m_directoriesOnly && rawEntry.isNavigableFolder() == false)
		{
			continue;
		}

		bool exists = false;
		for (int row = 0; row < node->children.size(); ++row)
		{
			auto* child = node->children.at(row);
			if (child->entry.name.compare(rawEntry.name, Qt::CaseInsensitive) == 0)
			{
				exists = true;
				if (sourceName.isEmpty() == false)
				{
					auto& srcs = m_entrySources[child->entry.path.toLower()];
					if (srcs.contains(sourceName) == false)
					{
						srcs.append(sourceName);
						const QModelIndex sizeIdx = index(row, SizeColumn, parentIdx);
						Q_EMIT dataChanged(sizeIdx, sizeIdx);
					}
				}
				break;
			}
		}

		if (exists == false)
		{
			RemoteFileSystem::Entry normalized = rawEntry;
			normalized.path = RemoteFileSystemClient::joinPath(node->entry.path, rawEntry.name);
			toInsert.append(normalized);
		}
	}

	if (toInsert.isEmpty() == false)
	{
		const int firstRow = node->children.size();
		const int lastRow = firstRow + toInsert.size() - 1;
		beginInsertRows(parentIdx, firstRow, lastRow);
		for (const auto& entry : std::as_const(toInsert))
		{
			auto* child = new Node();
			child->entry = entry;
			child->parent = node;
			node->children.append(child);
			if (sourceName.isEmpty() == false)
			{
				m_entrySources[child->entry.path.toLower()].append(sourceName);
			}
		}
		endInsertRows();
	}
}



QStringList RemoteFileSystemModel::sourcesForPath(const QString& path) const
{
	return m_entrySources.value(path.toLower());
}



void RemoteFileSystemModel::setDirectoriesOnly(bool dirsOnly)
{
	if (m_directoriesOnly != dirsOnly)
	{
		m_directoriesOnly = dirsOnly;
		if (m_rootPath.isEmpty() == false)
		{
			refresh();
		}
	}
}



void RemoteFileSystemModel::setShowHidden(bool showHidden)
{
	if (m_showHidden != showHidden)
	{
		m_showHidden = showHidden;
		if (m_rootPath.isEmpty() == false)
		{
			refresh();
		}
	}
}



void RemoteFileSystemModel::refresh()
{
	setRootPath(m_rootPath);
}



void RemoteFileSystemModel::refreshPath(const QString& path)
{
	if (path == m_rootPath || path.isEmpty())
	{
		refresh();
		return;
	}

	if (auto* node = findNodeByPath(m_rootNode, path))
	{
		node->fetched = false;
		node->fetching = false;
		fetchNode(node);
	}
	else
	{
		refresh();
	}
}



RemoteFileSystem::Entry RemoteFileSystemModel::entryForIndex(const QModelIndex& index) const
{
	if (const auto* node = nodeForIndex(index))
	{
		return node->entry;
	}
	return {};
}



QString RemoteFileSystemModel::pathForIndex(const QModelIndex& index) const
{
	if (const auto* node = nodeForIndex(index))
	{
		return node->entry.path;
	}
	return m_rootPath;
}



QModelIndex RemoteFileSystemModel::index(int row, int column, const QModelIndex& parent) const
{
	if (hasIndex(row, column, parent) == false)
	{
		return {};
	}

	Node* parentNode = parent.isValid() ? static_cast<Node*>(parent.internalPointer()) : m_rootNode;
	if (parentNode == nullptr || row < 0 || row >= parentNode->children.size())
	{
		return {};
	}

	return createIndex(row, column, parentNode->children.at(row));
}



QModelIndex RemoteFileSystemModel::parent(const QModelIndex& child) const
{
	if (child.isValid() == false)
	{
		return {};
	}

	auto* childNode = static_cast<Node*>(child.internalPointer());
	if (childNode == nullptr || childNode->parent == nullptr || childNode->parent == m_rootNode)
	{
		return {};
	}

	Node* parentNode = childNode->parent;
	Node* grandParent = parentNode->parent;
	if (grandParent == nullptr)
	{
		return {};
	}

	const int row = grandParent->children.indexOf(parentNode);
	if (row < 0)
	{
		return {};
	}

	return createIndex(row, 0, parentNode);
}



int RemoteFileSystemModel::rowCount(const QModelIndex& parent) const
{
	if (parent.column() > 0)
	{
		return 0;
	}

	Node* parentNode = parent.isValid() ? static_cast<Node*>(parent.internalPointer()) : m_rootNode;
	return parentNode ? parentNode->children.size() : 0;
}



int RemoteFileSystemModel::columnCount(const QModelIndex& parent) const
{
	Q_UNUSED(parent)
	return ColumnCount;
}



QVariant RemoteFileSystemModel::data(const QModelIndex& index, int role) const
{
	if (index.isValid() == false)
	{
		return {};
	}

	const auto* node = static_cast<Node*>(index.internalPointer());
	if (node == nullptr)
	{
		return {};
	}

	const auto& e = node->entry;

	switch (role)
	{
	case Qt::DisplayRole:
		switch (index.column())
		{
		case NameColumn:
			return e.name;
		case SizeColumn:
		{
			const QString baseSize = e.isNavigableFolder()
										 ? QStringLiteral("--")
										 : (e.isAppBundle ? tr("App") : formatSize(e.size));
			if (m_mergeMode)
			{
				const auto srcs = m_entrySources.value(e.path.toLower());
				if (srcs.isEmpty() == false)
				{
					const bool isRu = (QLocale().language() == QLocale::Russian);
					const QString badge = (srcs.size() == 1)
											  ? srcs.constFirst()
											  : (isRu ? QStringLiteral("%1 ПК").arg(srcs.size())
													  : QStringLiteral("%1 PCs").arg(srcs.size()));
					return e.isNavigableFolder() ? badge : QStringLiteral("%1 · %2").arg(baseSize, badge);
				}
			}
			return baseSize;
		}
		case TypeColumn:
			return typeDescription(e);
		case ModifiedColumn:
			return e.modifiedSecs > 0
					   ? QLocale().toString(QDateTime::fromSecsSinceEpoch(e.modifiedSecs), QLocale::ShortFormat)
					   : QString();
		default:
			break;
		}
		break;

	case Qt::DecorationRole:
		if (index.column() == NameColumn)
		{
			return iconForEntry(e);
		}
		break;

	case Qt::TextAlignmentRole:
		if (index.column() == SizeColumn)
		{
			return int(Qt::AlignRight | Qt::AlignVCenter);
		}
		break;

	case Qt::ToolTipRole:
	{
		if (m_mergeMode)
		{
			const auto srcs = m_entrySources.value(e.path.toLower());
			if (srcs.isEmpty() == false)
			{
				const bool isRu = (QLocale().language() == QLocale::Russian);
				return (isRu ? QStringLiteral("%1\nНа ПК: %2") : QStringLiteral("%1\nOn PCs: %2"))
					.arg(e.path, srcs.join(QStringLiteral(", ")));
			}
		}
		return e.path;
	}

	case PathRole:
		return e.path;
	case IsDirRole:
		return e.isDir;
	case IsAppBundleRole:
		return e.isAppBundle;
	case IsNavigableFolderRole:
		return e.isNavigableFolder();
	case SizeRole:
		return e.size;
	case ModifiedRole:
		return e.modifiedSecs;
	default:
		break;
	}

	return {};
}



QVariant RemoteFileSystemModel::headerData(int section, Qt::Orientation orientation, int role) const
{
	if (orientation == Qt::Horizontal && role == Qt::DisplayRole)
	{
		const bool isRu = (QLocale().language() == QLocale::Russian);
		switch (section)
		{
		case NameColumn:
			return isRu ? QStringLiteral("Имя") : tr("Name");
		case SizeColumn:
			return isRu ? QStringLiteral("Размер") : tr("Size");
		case TypeColumn:
			return isRu ? QStringLiteral("Тип") : tr("Kind");
		case ModifiedColumn:
			return isRu ? QStringLiteral("Изменён") : tr("Date Modified");
		default:
			break;
		}
	}
	return {};
}



bool RemoteFileSystemModel::hasChildren(const QModelIndex& parent) const
{
	Node* node = parent.isValid() ? static_cast<Node*>(parent.internalPointer()) : m_rootNode;
	if (node == nullptr)
	{
		return false;
	}
	if (node == m_rootNode)
	{
		return node->children.isEmpty() == false || node->fetched == false;
	}
	if (node->entry.isNavigableFolder() == false)
	{
		return false;
	}
	return node->fetched ? (node->children.isEmpty() == false) : true;
}



bool RemoteFileSystemModel::canFetchMore(const QModelIndex& parent) const
{
	Node* node = parent.isValid() ? static_cast<Node*>(parent.internalPointer()) : m_rootNode;
	if (node == nullptr)
	{
		return false;
	}
	if (node != m_rootNode && node->entry.isNavigableFolder() == false)
	{
		return false;
	}
	return node->fetched == false && node->fetching == false;
}



void RemoteFileSystemModel::fetchMore(const QModelIndex& parent)
{
	Node* node = parent.isValid() ? static_cast<Node*>(parent.internalPointer()) : m_rootNode;
	if (node && node->fetched == false && node->fetching == false)
	{
		fetchNode(node);
	}
}



Qt::ItemFlags RemoteFileSystemModel::flags(const QModelIndex& index) const
{
	if (index.isValid() == false)
	{
		return Qt::ItemIsDropEnabled;
	}

	Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled;
	const auto* node = static_cast<Node*>(index.internalPointer());
	if (node && node->entry.isNavigableFolder())
	{
		f |= Qt::ItemIsDropEnabled;
	}
	return f;
}



Qt::DropActions RemoteFileSystemModel::supportedDropActions() const
{
	return Qt::CopyAction | Qt::MoveAction;
}



Qt::DropActions RemoteFileSystemModel::supportedDragActions() const
{
	return Qt::CopyAction | Qt::MoveAction;
}



QStringList RemoteFileSystemModel::mimeTypes() const
{
	return {QString::fromLatin1(RemotePathsMimeType), QStringLiteral("text/uri-list")};
}



QMimeData* RemoteFileSystemModel::mimeData(const QModelIndexList& indexes) const
{
	QStringList paths;
	for (const auto& idx : indexes)
	{
		if (idx.column() == NameColumn)
		{
			const auto p = idx.data(PathRole).toString();
			if (p.isEmpty() == false && paths.contains(p) == false)
			{
				paths.append(p);
			}
		}
	}

	if (paths.isEmpty())
	{
		return nullptr;
	}

	auto* mime = new QMimeData();
	QByteArray encoded;
	QDataStream stream(&encoded, QIODevice::WriteOnly);
	stream << paths;
	mime->setData(QString::fromLatin1(RemotePathsMimeType), encoded);
	return mime;
}



bool RemoteFileSystemModel::canDropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column, const QModelIndex& parent) const
{
	Q_UNUSED(row)
	Q_UNUSED(column)

	if (data == nullptr || action == Qt::IgnoreAction)
	{
		return false;
	}

	if (data->hasUrls() == false && data->hasFormat(QString::fromLatin1(RemotePathsMimeType)) == false)
	{
		return false;
	}

	if (parent.isValid())
	{
		const auto* node = static_cast<Node*>(parent.internalPointer());
		return node != nullptr && node->entry.isNavigableFolder();
	}

	return m_rootPath.isEmpty() == false;
}



bool RemoteFileSystemModel::dropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column, const QModelIndex& parent)
{
	if (canDropMimeData(data, action, row, column, parent) == false)
	{
		return false;
	}

	QString targetDir = m_rootPath;
	if (parent.isValid())
	{
		if (const auto* node = static_cast<Node*>(parent.internalPointer()))
		{
			if (node->entry.isNavigableFolder())
			{
				targetDir = node->entry.path;
			}
		}
	}

	if (data->hasFormat(QString::fromLatin1(RemotePathsMimeType)))
	{
		QByteArray encoded = data->data(QString::fromLatin1(RemotePathsMimeType));
		QDataStream stream(&encoded, QIODevice::ReadOnly);
		QStringList paths;
		stream >> paths;
		if (paths.isEmpty() == false)
		{
			Q_EMIT remotePathsDropped(paths, targetDir);
			return true;
		}
	}

	if (data->hasUrls())
	{
		QList<QUrl> localUrls;
		for (const auto& url : data->urls())
		{
			if (url.isLocalFile())
			{
				localUrls.append(url);
			}
		}
		if (localUrls.isEmpty() == false)
		{
			Q_EMIT localUrlsDropped(localUrls, targetDir);
			return true;
		}
	}

	return false;
}



RemoteFileSystemModel::Node* RemoteFileSystemModel::nodeForIndex(const QModelIndex& index) const
{
	if (index.isValid() == false)
	{
		return m_rootNode;
	}
	return static_cast<Node*>(index.internalPointer());
}



QModelIndex RemoteFileSystemModel::indexForNode(Node* node, int column) const
{
	if (node == nullptr || node == m_rootNode || node->parent == nullptr)
	{
		return {};
	}
	const int row = node->parent->children.indexOf(node);
	if (row < 0)
	{
		return {};
	}
	return createIndex(row, column, node);
}



RemoteFileSystemModel::Node* RemoteFileSystemModel::findNodeByPath(Node* root, const QString& path) const
{
	if (root == nullptr)
	{
		return nullptr;
	}
	if (root->entry.path == path)
	{
		return root;
	}
	for (auto* child : root->children)
	{
		if (auto* found = findNodeByPath(child, path))
		{
			return found;
		}
	}
	return nullptr;
}



void RemoteFileSystemModel::fetchNode(Node* node)
{
	if (m_client == nullptr || node == nullptr)
	{
		return;
	}

	node->fetching = true;
	Q_EMIT loadingChanged(true);

	const auto reqId = m_client->requestListDirectory(node->entry.path, m_showHidden);
	m_pendingNodes.insert(reqId, node);
	Q_EMIT directoryRequested(node->entry.path);
}



void RemoteFileSystemModel::onDirectoryListed(QUuid requestId, const QString& path, const QList<RemoteFileSystem::Entry>& entries)
{
	auto* node = m_pendingNodes.take(requestId);
	if (node == nullptr)
	{
		return;
	}

	node->fetching = false;
	node->fetched = true;

	const bool isRoot = (node == m_rootNode);
	if (isRoot)
	{
		m_rootPath = path;
		m_rootNode->entry.path = path;
	}

	QList<RemoteFileSystem::Entry> filtered;
	filtered.reserve(entries.size());
	for (const auto& entry : entries)
	{
		if (m_directoriesOnly && entry.isNavigableFolder() == false)
		{
			continue;
		}
		filtered.append(entry);
	}

	const QModelIndex parentIdx = indexForNode(node);
	if (node->children.isEmpty() == false)
	{
		beginRemoveRows(parentIdx, 0, node->children.size() - 1);
		qDeleteAll(node->children);
		node->children.clear();
		endRemoveRows();
	}

	if (filtered.isEmpty() == false)
	{
		beginInsertRows(parentIdx, 0, filtered.size() - 1);
		for (const auto& entry : filtered)
		{
			auto* child = new Node();
			child->entry = entry;
			child->parent = node;
			node->children.append(child);
			if (m_mergeMode && m_primarySourceName.isEmpty() == false)
			{
				auto& srcs = m_entrySources[child->entry.path.toLower()];
				if (srcs.contains(m_primarySourceName) == false)
				{
					srcs.append(m_primarySourceName);
				}
			}
		}
		endInsertRows();
	}

	if (m_pendingNodes.isEmpty())
	{
		Q_EMIT loadingChanged(false);
	}

	Q_EMIT primaryDirectoryLoaded(path);

	if (isRoot)
	{
		Q_EMIT rootPathChanged(path);
	}
}



void RemoteFileSystemModel::onDirectoryListFailed(QUuid requestId, const QString& path, RemoteFileSystem::ErrorCode code, const QString& error)
{
	auto* node = m_pendingNodes.take(requestId);
	if (node == nullptr)
	{
		return;
	}

	node->fetching = false;
	node->fetched = true;

	if (m_pendingNodes.isEmpty())
	{
		Q_EMIT loadingChanged(false);
	}

	// In multi-PC merge mode, a folder may exist only on other PCs (not on the active one).
	// Keep it silent so peer results still populate the merged view cleanly.
	if (m_mergeMode)
	{
		Q_EMIT primaryDirectoryLoaded(path);
		if (node == m_rootNode)
		{
			Q_EMIT rootPathChanged(path);
		}
		return;
	}

	Q_EMIT errorOccurred(code, error);
}



QIcon RemoteFileSystemModel::iconForEntry(const RemoteFileSystem::Entry& entry) const
{
	if (entry.isAppBundle ||
		entry.name.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive) ||
		entry.name.endsWith(QStringLiteral(".lnk"), Qt::CaseInsensitive))
	{
		return QApplication::style()->standardIcon(QStyle::SP_DesktopIcon);
	}
	if (entry.isDir)
	{
		return m_iconProvider.icon(QFileIconProvider::Folder);
	}
	return m_iconProvider.icon(QFileIconProvider::File);
}



QString RemoteFileSystemModel::formatSize(qint64 bytes)
{
	return QLocale().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat);
}



QString RemoteFileSystemModel::typeDescription(const RemoteFileSystem::Entry& entry)
{
	const bool isRu = (QLocale().language() == QLocale::Russian);
	if (entry.isAppBundle)
	{
		return isRu ? QStringLiteral("Программа") : tr("Application");
	}
	if (entry.isDir)
	{
		return isRu ? QStringLiteral("Папка") : tr("Folder");
	}
	const auto suffix = QFileInfo(entry.name).suffix().toUpper();
	if (suffix.isEmpty())
	{
		return isRu ? QStringLiteral("Файл") : tr("File");
	}
	return isRu ? QStringLiteral("Файл %1").arg(suffix) : tr("%1 File").arg(suffix);
}
