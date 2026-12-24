// SPDX-FileCopyrightText: 2018-2026 Tobias Junghans <tobydox@veyon.io>
// SPDX-License-Identifier: GPL-2.0-or-later

#include "ComputerControlListModel.h"
#include "ComputerMonitoringModel.h"

#if defined(QT_TESTLIB_LIB)
#include <QAbstractItemModelTester>
#endif


ComputerMonitoringModel::ComputerMonitoringModel(QObject* parent) :
	QSortFilterProxyModel(parent)
{
#if defined(QT_TESTLIB_LIB)
	new QAbstractItemModelTester(this, QAbstractItemModelTester::FailureReportingMode::Warning, this);
#endif

	setFilterCaseSensitivity(Qt::CaseInsensitive);
	setUserLoginNameRole(ComputerControlListModel::UserLoginNameRole);
	m_collator.setNumericMode(true);
	m_collator.setCaseSensitivity(Qt::CaseInsensitive);
	setDynamicSortFilter(true);
	sort(0);
}



void ComputerMonitoringModel::setStateRole(int role)
{
	beginResetModel();
	m_stateRole = role;
	endResetModel();
}



void ComputerMonitoringModel::setUserLoginNameRole(int role)
{
	beginResetModel();
	m_userLoginNameRole = role;
	endResetModel();
}



void ComputerMonitoringModel::setStateFilter(ComputerControlInterface::State state)
{
	beginResetModel();
	m_stateFilter = state;
	endResetModel();
}



void ComputerMonitoringModel::setFilterNonEmptyUserLoginNames(bool enabled)
{
	if (enabled != m_filterNonEmptyUserLoginNames)
	{
		beginResetModel();
		m_filterNonEmptyUserLoginNames = enabled;
		endResetModel();
	}
}



bool ComputerMonitoringModel::filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const
{
	if (m_stateFilter != ComputerControlInterface::State::None &&
		m_stateRole >= 0 &&
		sourceModel()->data(sourceModel()->index(sourceRow, 0, sourceParent),
							m_stateRole)
				.value<ComputerControlInterface::State>() != m_stateFilter)
	{
		return false;
	}

	if (m_filterNonEmptyUserLoginNames &&
		userLoginNameRole() >= 0 &&
		sourceModel()->data(sourceModel()->index(sourceRow, 0, sourceParent),
							m_userLoginNameRole)
			.toString()
			.isEmpty())
	{
		return false;
	}

	return QSortFilterProxyModel::filterAcceptsRow(sourceRow, sourceParent);
}



void ComputerMonitoringModel::rebuildOrderIndex()
{
	m_customOrderIndex.clear();
	m_customOrderIndex.reserve(m_customOrder.size());
	for (int i = 0; i < m_customOrder.size(); ++i)
	{
		m_customOrderIndex.insert(m_customOrder[i], i);
	}
}



void ComputerMonitoringModel::setCustomOrder(const QList<QUuid>& order)
{
	m_customOrder = order;
	rebuildOrderIndex();
	invalidate();
	sort(0);
}



void ComputerMonitoringModel::clearCustomOrder()
{
	if (m_customOrder.isEmpty() == false)
	{
		m_customOrder.clear();
		m_customOrderIndex.clear();
		invalidate();
		sort(0);
	}
}



bool ComputerMonitoringModel::moveComputer(const QUuid& draggedUid, const QUuid& targetUid)
{
	if (draggedUid.isNull() || targetUid.isNull() || draggedUid == targetUid)
	{
		return false;
	}

	// Build full order from currently visible rows + any previously saved hidden items
	QList<QUuid> order;
	order.reserve(rowCount() + m_customOrder.size());
	for (int r = 0; r < rowCount(); ++r)
	{
		const auto uid = data(index(r, 0), ComputerControlListModel::UidRole).toUuid();
		if (uid.isNull() == false && order.contains(uid) == false)
		{
			order.append(uid);
		}
	}
	for (const auto& uid : std::as_const(m_customOrder))
	{
		if (uid.isNull() == false && order.contains(uid) == false)
		{
			order.append(uid);
		}
	}

	const int fromIdx = order.indexOf(draggedUid);
	const int toIdx = order.indexOf(targetUid);
	if (fromIdx < 0 || toIdx < 0 || fromIdx == toIdx)
	{
		return false;
	}

	order.move(fromIdx, toIdx);
	setCustomOrder(order);
	return true;
}



bool ComputerMonitoringModel::lessThan(const QModelIndex& sourceLeft, const QModelIndex& sourceRight) const
{
	const auto leftUid = sourceModel()->data(sourceLeft, ComputerControlListModel::UidRole).toUuid();
	const auto rightUid = sourceModel()->data(sourceRight, ComputerControlListModel::UidRole).toUuid();

	const auto leftIt = m_customOrderIndex.constFind(leftUid);
	const auto rightIt = m_customOrderIndex.constFind(rightUid);
	const bool hasLeft = (leftIt != m_customOrderIndex.constEnd());
	const bool hasRight = (rightIt != m_customOrderIndex.constEnd());

	if (hasLeft && hasRight)
	{
		return leftIt.value() < rightIt.value();
	}
	if (hasLeft != hasRight)
	{
		return hasLeft;
	}

	const QString leftName = sourceModel()->data(sourceLeft, Qt::DisplayRole).toString();
	const QString rightName = sourceModel()->data(sourceRight, Qt::DisplayRole).toString();
	const int cmp = m_collator.compare(leftName, rightName);
	if (cmp != 0)
	{
		return cmp < 0;
	}

	return leftUid < rightUid;
}
