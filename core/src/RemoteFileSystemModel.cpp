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
	delete m_rootNode;
	m_rootNode = new Node();
	m_rootNode->entry.path = path;
	m_rootNode->entry.isDir = true;
	m_rootPath = path;
	endResetModel();

	fetchNode(m_rootNode);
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
			return e.isNavigableFolder() ? QStringLiteral("--") : (e.isAppBundle ? tr("App") : formatSize(e.size));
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
		return e.path;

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
		}
		endInsertRows();
	}

	if (m_pendingNodes.isEmpty())
	{
		Q_EMIT loadingChanged(false);
	}

	if (isRoot)
	{
		Q_EMIT rootPathChanged(path);
	}
}



void RemoteFileSystemModel::onDirectoryListFailed(QUuid requestId, const QString& path, RemoteFileSystem::ErrorCode code, const QString& error)
{
	Q_UNUSED(path)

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
