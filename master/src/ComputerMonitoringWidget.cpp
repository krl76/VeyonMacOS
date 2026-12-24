// SPDX-FileCopyrightText: 2017-2026 Tobias Junghans <tobydox@veyon.io>
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QApplication>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QKeyEvent>
#include <QLocale>
#include <QMenu>
#include <QMimeData>
#include <QScrollBar>
#include <QShowEvent>
#include <QTimer>
#include <QUrl>

#include "ComputerControlListModel.h"
#include "ComputerItemDelegate.h"
#include "ComputerMonitoringModel.h"
#include "ComputerMonitoringWidget.h"
#include "FeatureManager.h"
#include "UserConfig.h"
#include "VeyonConfiguration.h"
#include "VeyonMaster.h"

namespace {
constexpr auto ComputerUidMimeType = "application/x-veyon-computer-uid";
}


ComputerMonitoringWidget::ComputerMonitoringWidget(QWidget* parent) :
	FlexibleListView(parent),
	m_featureMenu(new QMenu(this)),
	m_itemsLayoutDebounceTimer(new QTimer(this))
{
	const auto computerMonitoringThumbnailSpacing = VeyonCore::config().computerMonitoringThumbnailSpacing();

	setContextMenuPolicy(Qt::CustomContextMenu);
	setAcceptDrops(true);
	setDragEnabled(true);
	setDragDropMode(QAbstractItemView::DragDrop);
	setDefaultDropAction(Qt::MoveAction);
	setDropIndicatorShown(true);
	setSelectionMode(QAbstractItemView::ExtendedSelection);
	setFlow(QListView::LeftToRight);
	setWrapping(true);
	setResizeMode(QListView::Adjust);
	setSpacing(computerMonitoringThumbnailSpacing);
	setViewMode(QListView::IconMode);
	setUniformItemSizes(true);
	setSelectionRectVisible(true);

	const auto fullLengthLabels = VeyonCore::config().computerMonitoringGridSizingMode() ==
		ComputerListModel::GridSizingMode::FullLengthLabels;
	setTextElideMode(fullLengthLabels ? Qt::ElideNone : Qt::ElideRight);
	setItemDelegate(new ComputerItemDelegate(fullLengthLabels, this));

	setUidRole(ComputerControlListModel::UidRole);

	connect(this, &QListView::doubleClicked, this, &ComputerMonitoringWidget::runDoubleClickFeature);
	connect(this, &QListView::customContextMenuRequested,
			this, [this](QPoint pos) {
		const auto clickedIndex = indexAt(pos);
		if (clickedIndex.isValid())
		{
			if (selectionModel()->isSelected(clickedIndex) == false)
			{
				selectionModel()->setCurrentIndex(clickedIndex, QItemSelectionModel::ClearAndSelect);
			}
		}
		else
		{
			clearSelection();
		}
		showContextMenu(mapToGlobal(pos));
	});

	connect(dataModel(), &ComputerMonitoringModel::dataChanged,
			this, &ComputerMonitoringWidget::handleSizeHintChanges);

	m_itemsLayoutDebounceTimer->setInterval(ItemsLayoutDebounceTimeout);
	m_itemsLayoutDebounceTimer->setSingleShot(true);
	connect(m_itemsLayoutDebounceTimer, &QTimer::timeout, this, &ComputerMonitoringWidget::doItemsLayout);

	initializeView(this);

	setModel(dataModel());
}



ComputerControlInterfaceList ComputerMonitoringWidget::selectedComputerControlInterfaces() const
{
	ComputerControlInterfaceList computerControlInterfaces;

	const auto selectedIndices = selectionModel()->selectedIndexes(); // clazy:exclude=inefficient-qlist
	computerControlInterfaces.reserve(selectedIndices.size());

	for (const auto& index : selectedIndices)
	{
		computerControlInterfaces.append(model()->data(index, ComputerControlListModel::ControlInterfaceRole).value<ComputerControlInterface::Pointer>());
	}

	return computerControlInterfaces;
}



bool ComputerMonitoringWidget::performIconSizeAutoAdjust()
{
	if (isVisible() == false)
	{
		initiateIconSizeAutoAdjust();
		return false;
	}

	if (ComputerMonitoringView::performIconSizeAutoAdjust() == false)
	{
		return false;
	}

	m_ignoreResizeEvent = true;

	auto size = iconSize().width();

	setComputerScreenSize(size);
	QApplication::processEvents();

	while (verticalScrollBar()->isVisible() == false &&
		   horizontalScrollBar()->isVisible() == false &&
		   size < MaximumComputerScreenSize)
	{
		size += IncreaseIconSizeStepSize;
		setComputerScreenSize(size);
		QApplication::processEvents();
	}

	while ((verticalScrollBar()->isVisible() ||
			horizontalScrollBar()->isVisible()) &&
		   size > MinimumComputerScreenSize)
	{
		const auto scrollMax = std::max(verticalScrollBar()->maximum(), horizontalScrollBar()->maximum());
		size -= std::max(DecreaseIconSizeMinimumStepSize, std::min(size / 10, scrollMax / 5));
		setComputerScreenSize(size);
		QApplication::processEvents();
	}

	Q_EMIT computerScreenSizeAdjusted(size);

	m_ignoreResizeEvent = false;

	return true;
}



void ComputerMonitoringWidget::handleSizeHintChanges(const QModelIndex& topLeft, const QModelIndex& bottomRight, const QVector<int>& roles)
{
	Q_UNUSED(topLeft);
	Q_UNUSED(bottomRight);

	if (roles.contains(Qt::SizeHintRole))
	{
		m_itemsLayoutDebounceTimer->start();
	}
}



void ComputerMonitoringWidget::setUseCustomComputerPositions(bool enabled)
{
	setFlexible(enabled);
	initiateIconSizeAutoAdjust();
}



void ComputerMonitoringWidget::alignComputers()
{
	alignToGrid();
}



void ComputerMonitoringWidget::showContextMenu(QPoint globalPos)
{
	populateFeatureMenu(selectedComputerControlInterfaces());

	m_featureMenu->exec(globalPos);
}



bool ComputerMonitoringWidget::selectComputerByUid(NetworkObject::Uid uid)
{
	if (uid.isNull() || model() == nullptr)
	{
		return false;
	}

	for (int row = 0; row < model()->rowCount(); ++row)
	{
		const auto idx = model()->index(row, 0);
		if (model()->data(idx, ComputerControlListModel::UidRole).toUuid() == uid)
		{
			selectionModel()->setCurrentIndex(idx, QItemSelectionModel::ClearAndSelect);
			scrollTo(idx);
			return true;
		}
	}

	return false;
}



void ComputerMonitoringWidget::setIconSize(const QSize& size)
{
	QAbstractItemView::setIconSize(size);
}



void ComputerMonitoringWidget::setColors(const QColor& backgroundColor, const QColor& textColor)
{
	auto pal = palette();
	if (VeyonCore::useDarkMode())
	{
		pal.setColor(QPalette::Base, textColor);
		pal.setColor(QPalette::Text, backgroundColor);
	}
	else
	{
		pal.setColor(QPalette::Base, backgroundColor);
		pal.setColor(QPalette::Text, textColor);
	}
	setPalette(pal);
}



QJsonArray ComputerMonitoringWidget::saveComputerPositions()
{
	return savePositions();
}



bool ComputerMonitoringWidget::useCustomComputerPositions()
{
	return flexible();
}



void ComputerMonitoringWidget::loadComputerPositions(const QJsonArray& positions)
{
	loadPositions(positions);
}



void ComputerMonitoringWidget::populateFeatureMenu(const ComputerControlInterfaceList& computerControlInterfaces)
{
	Plugin::Uid previousPluginUid;

	m_featureMenu->clear();

	// Show a clear target header so the teacher immediately sees which PC(s) the menu affects
	const bool isRu = (QLocale::system().language() == QLocale::Russian);
	QString targetLabel;
	if (computerControlInterfaces.size() == 1)
	{
		targetLabel = computerControlInterfaces.constFirst()->computerName();
	}
	else if (computerControlInterfaces.size() > 1)
	{
		targetLabel = isRu
			? QStringLiteral("Выбрано компьютеров: %1").arg(computerControlInterfaces.size())
			: tr("Selected computers: %1").arg(computerControlInterfaces.size());
	}
	else
	{
		const int totalCount = master() ? master()->filteredComputerControlInterfaces().size() : 0;
		targetLabel = isRu
			? QStringLiteral("Все компьютеры (%1)").arg(totalCount)
			: tr("All computers (%1)").arg(totalCount);
	}

	auto* headerAction = m_featureMenu->addAction(targetLabel);
	headerAction->setEnabled(false);
	QFont headerFont = headerAction->font();
	headerFont.setBold(true);
	headerAction->setFont(headerFont);
	m_featureMenu->addSeparator();

	for (const auto& feature : master()->features())
	{
		if (feature.testFlag(Feature::Flag::Meta))
		{
			continue;
		}

		Plugin::Uid pluginUid = VeyonCore::featureManager().pluginUid(feature.uid());

		if (previousPluginUid.isNull() == false &&
			pluginUid != previousPluginUid &&
			feature.testFlag(Feature::Flag::Mode) == false)
		{
			m_featureMenu->addSeparator();
		}

		previousPluginUid = pluginUid;

		if (feature.displayNameActive().isEmpty() == false &&
			isFeatureOrRelatedFeatureActive(computerControlInterfaces, feature.uid()))
		{
			addFeatureToMenu(feature, feature.displayNameActive());
		}
		else
		{
			const auto subFeatures = master()->subFeatures(feature.uid());
			if (subFeatures.isEmpty())
			{
				addFeatureToMenu(feature, feature.displayName());
			}
			else
			{
				addSubFeaturesToMenu(feature, subFeatures, feature.displayName());
			}
		}
	}
}



void ComputerMonitoringWidget::addFeatureToMenu(const Feature& feature, const QString& label)
{
	m_featureMenu->addAction(QIcon(feature.iconUrl()),
							 label,
							 this, [=, this]() { runFeature(feature); });
}



void ComputerMonitoringWidget::addSubFeaturesToMenu(const Feature& parentFeature, const FeatureList& subFeatures, const QString& label)
{
	auto menu = m_featureMenu->addMenu(QIcon(parentFeature.iconUrl()), label);

	for (const auto& subFeature : subFeatures)
	{
		menu->addAction(QIcon(subFeature.iconUrl()), subFeature.displayName(),
#if QT_VERSION >= QT_VERSION_CHECK(6, 3, 0)
						subFeature.shortcut(),
#endif
						this, [=, this]() { runFeature(subFeature); }
#if QT_VERSION < QT_VERSION_CHECK(6, 3, 0)
						,
						subFeature.shortcut()
#endif
		);
	}
}



void ComputerMonitoringWidget::runDoubleClickFeature(const QModelIndex& index)
{
	const Feature& feature = VeyonCore::featureManager().feature(VeyonCore::config().computerDoubleClickFeature());

	if (index.isValid() && feature.isValid())
	{
		selectionModel()->select(index, QItemSelectionModel::SelectCurrent);
		runFeature(feature);
	}
}



void ComputerMonitoringWidget::resetIgnoreNumberOfMouseEvents()
{
	m_ignoreNumberOfMouseEvents = IgnoredNumberOfMouseEventsWhileHold;
}



void ComputerMonitoringWidget::runMousePressAndHoldFeature()
{
	m_mousePressAndHold.stop();
	const auto selectedInterfaces = selectedComputerControlInterfaces();
	if (!m_ignoreMousePressAndHoldEvent &&
		selectedInterfaces.count() > 0 &&
		selectedInterfaces.count() < 2 &&
		selectedInterfaces.first()->state() == ComputerControlInterface::State::Connected &&
		selectedInterfaces.first()->hasValidFramebuffer())
	{
		m_ignoreMousePressAndHoldEvent = true;
		resetIgnoreNumberOfMouseEvents();
		delete m_computerZoomWidget;
		m_computerZoomWidget = new ComputerZoomWidget(selectedInterfaces.first());
		connect(m_computerZoomWidget, &ComputerZoomWidget::keypressInComputerZoomWidget, this, &ComputerMonitoringWidget::resetIgnoreNumberOfMouseEvents);
	}
}



void ComputerMonitoringWidget::stopMousePressAndHoldFeature()
{
	m_ignoreMousePressAndHoldEvent = false;
	m_ignoreNumberOfMouseEvents = 0;
	if (m_computerZoomWidget)
	{
		disconnect(m_computerZoomWidget, &ComputerZoomWidget::keypressInComputerZoomWidget, this, &ComputerMonitoringWidget::resetIgnoreNumberOfMouseEvents);
		m_computerZoomWidget->close();
		delete m_computerZoomWidget;
		m_computerZoomWidget = nullptr;
	}
}



void ComputerMonitoringWidget::mousePressEvent(QMouseEvent* event)
{
	if (event->buttons() == Qt::LeftButton && indexAt(event->pos()).isValid())
	{
		if (!m_ignoreMousePressAndHoldEvent)
		{
			m_mousePressAndHold.setInterval(500);
			m_mousePressAndHold.start();
			connect(&m_mousePressAndHold, &QTimer::timeout, this, &ComputerMonitoringWidget::runMousePressAndHoldFeature, Qt::UniqueConnection);
		}
	}
	QListView::mousePressEvent(event);
}



void ComputerMonitoringWidget::mouseReleaseEvent(QMouseEvent* event)
{
	m_mousePressAndHold.stop();
	if (m_ignoreMousePressAndHoldEvent)
	{
		stopMousePressAndHoldFeature();
	}
	QListView::mouseReleaseEvent(event);
}



void ComputerMonitoringWidget::mouseMoveEvent(QMouseEvent* event)
{
	m_mousePressAndHold.stop();
	if (m_ignoreNumberOfMouseEvents <= 0)
	{
		if (m_ignoreMousePressAndHoldEvent)
		{
			stopMousePressAndHoldFeature();
		}

		QListView::mouseMoveEvent(event);
	}
	else
	{
		m_ignoreNumberOfMouseEvents--;
		event->accept();
	}
}



void ComputerMonitoringWidget::keyPressEvent(QKeyEvent* event)
{
	if (event->key() == Qt::Key_Escape && selectionModel() && selectionModel()->hasSelection())
	{
		clearSelection();
		event->accept();
		return;
	}

	FlexibleListView::keyPressEvent(event);
}



void ComputerMonitoringWidget::resizeEvent(QResizeEvent* event)
{
	FlexibleListView::resizeEvent(event);

	if (m_ignoreResizeEvent == false)
	{
		initiateIconSizeAutoAdjust();
	}
}



void ComputerMonitoringWidget::showEvent(QShowEvent* event)
{
	if (event->spontaneous() == false)
	{
		initiateIconSizeAutoAdjust();
	}

	FlexibleListView::showEvent(event);
}



void ComputerMonitoringWidget::wheelEvent(QWheelEvent* event)
{
	if (m_ignoreWheelEvent == false &&
		event->modifiers().testFlag(Qt::ControlModifier))
	{
		setComputerScreenSize(iconSize().width() + event->angleDelta().y() / 8);

		Q_EMIT computerScreenSizeAdjusted(computerScreenSize());

		event->accept();
	}
	else
	{
		QListView::wheelEvent(event);
	}
}



namespace {
QStringList extractLocalDropPaths(const QMimeData* mimeData)
{
	QStringList paths;
	if (mimeData == nullptr || mimeData->hasUrls() == false)
	{
		return paths;
	}

	const auto urls = mimeData->urls();
	for (const auto& url : urls)
	{
		if (url.isLocalFile())
		{
			const QString localPath = url.toLocalFile();
			if (localPath.isEmpty() == false && QFileInfo::exists(localPath))
			{
				paths.append(localPath);
			}
		}
	}

	return paths;
}
}



void ComputerMonitoringWidget::startDrag(Qt::DropActions supportedActions)
{
	if (flexible())
	{
		FlexibleListView::startDrag(supportedActions);
		return;
	}

	const auto index = currentIndex();
	if (index.isValid() == false || model() == nullptr)
	{
		return;
	}

	const auto uid = model()->data(index, ComputerControlListModel::UidRole).toUuid();
	if (uid.isNull())
	{
		return;
	}

	auto* mimeData = new QMimeData();
	mimeData->setData(QLatin1String(ComputerUidMimeType), uid.toByteArray(QUuid::WithoutBraces));

	auto* drag = new QDrag(this);
	drag->setMimeData(mimeData);

	const QRect itemRect = visualRect(index);
	if (itemRect.isValid())
	{
		QPixmap pixmap = viewport()->grab(itemRect);
		drag->setPixmap(pixmap);
		drag->setHotSpot(QPoint(pixmap.width() / 2, pixmap.height() / 2));
	}

	drag->exec(Qt::MoveAction);
}



void ComputerMonitoringWidget::dragEnterEvent(QDragEnterEvent* event)
{
	if (extractLocalDropPaths(event->mimeData()).isEmpty() == false)
	{
		event->setDropAction(Qt::CopyAction);
		event->accept();
		return;
	}

	if (flexible() == false && event->mimeData()->hasFormat(QLatin1String(ComputerUidMimeType)))
	{
		event->setDropAction(Qt::MoveAction);
		event->accept();
		return;
	}

	FlexibleListView::dragEnterEvent(event);
}



void ComputerMonitoringWidget::dragMoveEvent(QDragMoveEvent* event)
{
	if (extractLocalDropPaths(event->mimeData()).isEmpty() == false)
	{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
		const QPoint pos = event->position().toPoint();
#else
		const QPoint pos = event->pos();
#endif
		if (indexAt(pos).isValid() || selectedComputerControlInterfaces().isEmpty() == false)
		{
			event->setDropAction(Qt::CopyAction);
			event->accept();
		}
		else
		{
			event->ignore();
		}
		return;
	}

	if (flexible() == false && event->mimeData()->hasFormat(QLatin1String(ComputerUidMimeType)))
	{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
		const QPoint pos = event->position().toPoint();
#else
		const QPoint pos = event->pos();
#endif
		if (indexAt(pos).isValid())
		{
			event->setDropAction(Qt::MoveAction);
			event->accept();
		}
		else
		{
			event->ignore();
		}
		return;
	}

	FlexibleListView::dragMoveEvent(event);
}



void ComputerMonitoringWidget::dropEvent(QDropEvent* event)
{
	const QStringList paths = extractLocalDropPaths(event->mimeData());
	if (paths.isEmpty() == false)
	{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
		const QPoint pos = event->position().toPoint();
#else
		const QPoint pos = event->pos();
#endif
		const QModelIndex idx = indexAt(pos);
		ComputerControlInterfaceList targets;
		if (idx.isValid())
		{
			if (selectionModel() && selectionModel()->isSelected(idx))
			{
				targets = selectedComputerControlInterfaces();
			}
			else if (model())
			{
				const auto cci = model()->data(idx, ComputerControlListModel::ControlInterfaceRole)
					.value<ComputerControlInterface::Pointer>();
				if (cci.isNull() == false)
				{
					targets.append(cci);
				}
			}
		}
		else
		{
			targets = selectedComputerControlInterfaces();
		}

		if (targets.isEmpty() == false)
		{
			static const Feature::Uid DistributeFilesFeatureUid(QStringLiteral("4a70bd5a-fab2-4a4b-a92a-a1e81d2b75ed"));
			const QVariantMap args{
				{QStringLiteral("files"), paths},
				{QStringLiteral("destinationDirectory"), QStringLiteral("Desktop")},
				{QStringLiteral("overwriteExistingFile"), true},
			};
			VeyonCore::featureManager().controlFeature(DistributeFilesFeatureUid,
													   FeatureProviderInterface::Operation::Start,
													   args, targets);
			event->setDropAction(Qt::CopyAction);
			event->accept();
			return;
		}

		event->ignore();
		return;
	}

	if (flexible() == false && event->mimeData()->hasFormat(QLatin1String(ComputerUidMimeType)))
	{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
		const QPoint pos = event->position().toPoint();
#else
		const QPoint pos = event->pos();
#endif
		const QModelIndex targetIndex = indexAt(pos);
		if (targetIndex.isValid() && model())
		{
			const QUuid draggedUid = QUuid::fromString(
				QString::fromLatin1(event->mimeData()->data(QLatin1String(ComputerUidMimeType))));
			const QUuid targetUid = model()->data(targetIndex, ComputerControlListModel::UidRole).toUuid();
			if (dataModel()->moveComputer(draggedUid, targetUid))
			{
				QStringList orderStrings;
				const auto order = dataModel()->customOrder();
				orderStrings.reserve(order.size());
				for (const auto& uid : order)
				{
					orderStrings.append(uid.toString(QUuid::WithoutBraces));
				}
				master()->userConfig().setComputerOrder(orderStrings);
				event->setDropAction(Qt::MoveAction);
				event->accept();
				return;
			}
		}
		event->ignore();
		return;
	}

	FlexibleListView::dropEvent(event);
}
