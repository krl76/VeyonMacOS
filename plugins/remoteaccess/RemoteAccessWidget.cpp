// SPDX-FileCopyrightText: 2006-2026 Tobias Junghans <tobydox@veyon.io>
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QActionGroup>
#include <QBitmap>
#include <QDir>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QLabel>
#include <QLayout>
#include <QLocale>
#include <QMenu>
#include <QMimeData>
#include <QPaintEvent>
#include <QPainter>
#include <QScreen>
#include <QShortcut>
#include <QTimer>
#include <QUrl>

#include "BuiltinFeatures.h"
#include "Computer.h"
#include "ComputerControlInterface.h"
#include "FeatureManager.h"
#include "Filesystem.h"
#include "H264Codec.h"
#include "H264StreamTransport.h"
#include "MonitoringMode.h"
#include "PlatformCoreFunctions.h"
#include "PluginManager.h"
#include "RemoteAccessFeaturePlugin.h"
#include "RemoteAccessWidget.h"
#include "Screenshot.h"
#include "ToolButton.h"
#include "VeyonConfiguration.h"
#include "VeyonConnection.h"
#include "VeyonMasterInterface.h"
#include "VncConnectionConfiguration.h"
#include "VncViewWidget.h"
#include "rfb/keysym.h"

namespace {
const Feature::Uid ScreenLockFeatureUid(QStringLiteral("ccb535a2-1d24-4cc1-a709-8b47d2b2ac79"));
const Feature::Uid DemoFeatureUid(QStringLiteral("6f4cd922-b63e-40bf-9451-536065c7cdf9"));
const Feature::Uid RemoteViewFeatureUid(QStringLiteral("a18e545b-1321-4d4e-ac34-adc421c6e9c8"));
const Feature::Uid RemoteControlFeatureUid(QStringLiteral("ca00ad68-1709-4abe-85e2-48dff6ccf8a2"));
const Feature::Uid ScreenshotFeatureUid(QStringLiteral("d5ee3aac-2a87-4d05-b827-0c20344490bd"));
const Feature::Uid DistributeFilesFeatureUid(QStringLiteral("4a70bd5a-fab2-4a4b-a92a-a1e81d2b75ed"));
const Feature::Uid H264StreamFeatureUid(QStringLiteral("f24d7c1b-7d9a-4e20-9a3f-09c44b2f6a11"));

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


// toolbar for remote-control-widget
RemoteAccessWidgetToolBar::RemoteAccessWidgetToolBar(RemoteAccessWidget* parent,
													 bool startViewOnly, bool showViewOnlyToggleButton) :
	QWidget(parent),
	m_parent(parent),
	m_showHideTimeLine(ShowHideAnimationDuration, this),
	m_pinButton(new ToolButton(QPixmap(QStringLiteral(":/core/go-up.png")),
							   QLocale().language() == QLocale::Russian ? QStringLiteral("Закрепить") : tr("Pin"),
							   QLocale().language() == QLocale::Russian ? QStringLiteral("Скрывать") : tr("Auto-hide"))),
	m_viewOnlyButton(showViewOnlyToggleButton ? new ToolButton(QPixmap(QStringLiteral(":/remoteaccess/kmag.png")), tr("View only"), tr("Remote control")) : nullptr),
	m_selectScreenButton(new ToolButton(QPixmap(QStringLiteral(":/remoteaccess/preferences-system-windows-effect-desktopgrid.png")), tr("Select screen"))),
	m_sendShortcutButton(new ToolButton(QPixmap(QStringLiteral(":/remoteaccess/preferences-desktop-keyboard.png")), tr("Send shortcut"))),
	m_screenshotButton(new ToolButton(QPixmap(QStringLiteral(":/remoteaccess/camera-photo.png")), tr("Screenshot"))),
	m_fullScreenButton(new ToolButton(QPixmap(QStringLiteral(":/core/view-fullscreen.png")), tr("Fullscreen"), tr("Window"))),
	m_exitButton(new ToolButton(QPixmap(QStringLiteral(":/remoteaccess/application-exit.png")), tr("Exit"))),
	m_screenSelectActions(new QActionGroup(this))
{
	setAttribute(Qt::WA_NoSystemBackground, true);
	move(0, 0);
	show();

	m_pinButton->setCheckable(true);
	connect(m_pinButton, &QAbstractButton::toggled, this, &RemoteAccessWidgetToolBar::setPinned);

	if (m_viewOnlyButton)
	{
		m_viewOnlyButton->setCheckable(true);
		m_viewOnlyButton->setChecked(startViewOnly);
		connect(m_viewOnlyButton, &ToolButton::toggled, this, &RemoteAccessWidgetToolBar::updateControls);
		connect(m_viewOnlyButton, &QAbstractButton::toggled, parent, &RemoteAccessWidget::setViewOnly);
	}

	m_fullScreenButton->setCheckable(true);
	m_fullScreenButton->setChecked(false);

	connect(m_fullScreenButton, &QAbstractButton::toggled, parent, &RemoteAccessWidget::toggleFullScreen);
	connect(m_screenshotButton, &QAbstractButton::clicked, parent, &RemoteAccessWidget::takeScreenshot);
	connect(m_exitButton, &QAbstractButton::clicked, parent, &QWidget::close);

	auto vncView = parent->vncView();
	connect(vncView->connection(), &VncConnection::stateChanged, this, &RemoteAccessWidgetToolBar::updateConnectionState);

	m_selectScreenButton->setMenu(new QMenu(this));
	m_selectScreenButton->setPopupMode(QToolButton::InstantPopup);
	m_selectScreenButton->setObjectName(QStringLiteral("screens"));

	updateScreens();

	auto shortcutMenu = new QMenu(this);
	shortcutMenu->addAction(tr("Ctrl+Alt+Del"), this, [=]() { vncView->sendShortcut(VncView::ShortcutCtrlAltDel); });
	shortcutMenu->addAction(tr("Ctrl+Esc"), this, [=]() { vncView->sendShortcut(VncView::ShortcutCtrlEscape); });
	shortcutMenu->addAction(tr("Alt+Tab"), this, [=]() { vncView->sendShortcut(VncView::ShortcutAltTab); });
	shortcutMenu->addAction(tr("Alt+F4"), this, [=]() { vncView->sendShortcut(VncView::ShortcutAltF4); });
	shortcutMenu->addAction(tr("Win+Tab"), this, [=]() { vncView->sendShortcut(VncView::ShortcutWinTab); });
	shortcutMenu->addAction(tr("Win"), this, [=]() { vncView->sendShortcut(VncView::ShortcutWin); });
	shortcutMenu->addAction(tr("Menu"), this, [=]() { vncView->sendShortcut(VncView::ShortcutMenu); });
	shortcutMenu->addAction(tr("Alt+Ctrl+F1"), this, [=]() { vncView->sendShortcut(VncView::ShortcutAltCtrlF1); });

	m_sendShortcutButton->setMenu(shortcutMenu);
	m_sendShortcutButton->setPopupMode(QToolButton::InstantPopup);
	m_sendShortcutButton->setObjectName(QStringLiteral("shortcuts"));

	const auto master = VeyonCore::instance()->findChild<VeyonMasterInterface*>();
	const auto disabledFeatures = VeyonCore::config().disabledFeatures();

	if (master)
	{
		const auto& lockFeature = VeyonCore::featureManager().feature(ScreenLockFeatureUid);
		if (lockFeature.isValid() && disabledFeatures.contains(lockFeature.uid().toString()) == false)
		{
			m_lockButton = new ToolButton(QPixmap(lockFeature.iconUrl()),
										  lockFeature.displayName(),
										  lockFeature.displayNameActive());
			m_lockButton->setCheckable(true);
			connect(m_lockButton, &QAbstractButton::clicked, this, [this](bool checked) {
				auto* m = VeyonCore::instance()->findChild<VeyonMasterInterface*>();
				auto cci = m_parent->computerControlInterface();
				if (m == nullptr || cci.isNull())
				{
					return;
				}
				const auto& feature = VeyonCore::featureManager().feature(ScreenLockFeatureUid);
				if (checked)
				{
					VeyonCore::featureManager().startFeature(*m, feature, {cci});
				}
				else
				{
					VeyonCore::featureManager().stopFeature(*m, feature, {cci});
				}
			});
		}

		const auto& demoFeature = VeyonCore::featureManager().feature(DemoFeatureUid);
		if (demoFeature.isValid() && disabledFeatures.contains(demoFeature.uid().toString()) == false)
		{
			auto activeLabel = demoFeature.displayNameActive();
			if (activeLabel == QStringLiteral("Оставить демонстрацию"))
			{
				activeLabel = QStringLiteral("Остановить демонстрацию");
			}
			m_demoButton = new ToolButton(QPixmap(demoFeature.iconUrl()),
										  demoFeature.displayName(),
										  activeLabel);
			m_demoButton->setCheckable(true);
			auto* demoMenu = new QMenu(this);
			connect(demoMenu, &QMenu::aboutToShow, this, &RemoteAccessWidgetToolBar::populateDemoMenu);
			m_demoButton->setMenu(demoMenu);
			m_demoButton->setPopupMode(QToolButton::InstantPopup);
		}

		const bool isRu = (QLocale().language() == QLocale::Russian);
		m_actionsButton = new ToolButton(QPixmap(QStringLiteral(":/core/presentation-none.png")),
										 isRu ? QStringLiteral("Функции") : tr("Actions"));
		auto* actionsMenu = new QMenu(this);
		connect(actionsMenu, &QMenu::aboutToShow, this, &RemoteAccessWidgetToolBar::populateActionsMenu);
		m_actionsButton->setMenu(actionsMenu);
		m_actionsButton->setPopupMode(QToolButton::InstantPopup);
	}

	const bool isRuUi = (QLocale().language() == QLocale::Russian);
	m_networkButton = new ToolButton(QPixmap(QStringLiteral(":/core/document-edit.png")),
									 isRuUi ? QStringLiteral("Сеть / Кодек") : tr("Network / Codec"));
	auto* networkMenu = new QMenu(this);
	connect(networkMenu, &QMenu::aboutToShow, this, &RemoteAccessWidgetToolBar::populateNetworkMenu);
	m_networkButton->setMenu(networkMenu);
	m_networkButton->setPopupMode(QToolButton::InstantPopup);

	auto layout = new QHBoxLayout(this);
	layout->setContentsMargins(1, 1, 1, 1);
	layout->setSpacing(1);
	layout->addSpacing(120);
	layout->addStretch(0);
	if (m_lockButton)
	{
		layout->addWidget(m_lockButton);
	}
	if (m_demoButton)
	{
		layout->addWidget(m_demoButton);
	}
	if (m_actionsButton)
	{
		layout->addWidget(m_actionsButton);
	}
	if (m_networkButton)
	{
		layout->addWidget(m_networkButton);
	}
	layout->addWidget(m_selectScreenButton);
	layout->addWidget(m_sendShortcutButton);
	if (m_viewOnlyButton)
	{
		layout->addWidget(m_viewOnlyButton);
	}
	layout->addWidget(m_screenshotButton);
	layout->addWidget(m_fullScreenButton);
	layout->addWidget(m_pinButton);
	layout->addWidget(m_exitButton);
	layout->addSpacing(5);

	setFixedHeight(m_exitButton->minimumSizeHint().height());

	connect(&m_showHideTimeLine, &QTimeLine::valueChanged, this, &RemoteAccessWidgetToolBar::updatePosition);

	connect(vncView->computerControlInterface().data(), &ComputerControlInterface::screensChanged,
			this, &RemoteAccessWidgetToolBar::updateScreens);
	connect(vncView->computerControlInterface().data(), &ComputerControlInterface::activeFeaturesChanged,
			this, &RemoteAccessWidgetToolBar::updateFeatureStates);

	updateFeatureStates();

	connect(m_parent, &RemoteAccessWidget::screenChangedInRemoteAccessWidget,
			this, &RemoteAccessWidgetToolBar::updateScreenSelectActions);

#ifdef Q_OS_MACOS
	// Keep the toolbar pinned and always visible by default on macOS so it never fights with
	// the macOS title bar or fullscreen menu bar; users can click Auto-hide or press Cmd+Shift+T anytime.
	m_pinButton->setChecked(true);
#endif
}



void RemoteAccessWidgetToolBar::appear()
{
	if (m_pinned)
	{
		move(x(), 0);
		return;
	}

	m_showHideTimeLine.setDirection(QTimeLine::Backward);
	if (m_showHideTimeLine.state() != QTimeLine::Running)
	{
		m_showHideTimeLine.resume();
	}
}



void RemoteAccessWidgetToolBar::disappear()
{
	if (m_pinned)
	{
		move(x(), 0);
		return;
	}

	if (rect().contains(mapFromGlobal(QCursor::pos())) == false)
	{
		QTimer::singleShot(DisappearDelay, this, [this]() {
			if (m_pinned == false && m_showHideTimeLine.state() != QTimeLine::Running)
			{
				m_showHideTimeLine.setDirection(QTimeLine::Forward);
				m_showHideTimeLine.resume();
			}
		});
	}
}



void RemoteAccessWidgetToolBar::setPinned(bool pinned)
{
	if (m_pinned == pinned)
	{
		return;
	}

	m_pinned = pinned;
	if (m_pinButton->isChecked() != pinned)
	{
		m_pinButton->setChecked(pinned);
	}

	m_showHideTimeLine.stop();
	if (m_pinned)
	{
		m_showHideTimeLine.setCurrentTime(0);
		move(x(), 0);
	}
	else
	{
		disappear();
	}

	m_parent->updateLayout();
	update();
}



void RemoteAccessWidgetToolBar::toggleVisible()
{
	if (m_pinned)
	{
		setPinned(false);
		return;
	}

	if (y() < 0)
	{
		appear();
	}
	else
	{
		disappear();
	}
}



void RemoteAccessWidgetToolBar::updateControls(bool viewOnly)
{
	m_sendShortcutButton->setVisible(viewOnly == false);
}



void RemoteAccessWidgetToolBar::updateScreenSelectActions(int newScreen)
{
	const auto screens = m_parent->vncView()->computerControlInterface()->screens();
	const auto m_screenSelectActions = m_selectScreenButton->menu()->actions();
	for (const auto& screenSelectAction : m_screenSelectActions)
	{
		if (newScreen == -1)
		{
			screenSelectAction->setChecked(true);
			break;
		}
		if (screenSelectAction->text() == screens[newScreen].name)
		{
			screenSelectAction->setChecked(true);
		}
	}
}



void RemoteAccessWidgetToolBar::leaveEvent(QEvent* event)
{
	disappear();
	QWidget::leaveEvent(event);
}



void RemoteAccessWidgetToolBar::paintEvent(QPaintEvent* paintEv)
{
	QPainter p(this);

	p.setOpacity(m_pinned ? 1.0 : 0.85);
	p.fillRect(paintEv->rect(), palette().brush(QPalette::Window));
	p.setOpacity(1);

	auto f = p.font();
	f.setPointSize(10);
	f.setBold(true);
	p.setFont(f);

	p.setPen(palette().color(QPalette::Text));
	p.drawText(height() / 2, height() / 2 + fontMetrics().height() / 2,
			   m_parent->vncView() && m_parent->vncView()->connection() &&
					   m_parent->vncView()->connection()->state() == VncConnection::State::Connected ?
				   tr("Connected.") :
				   tr("Connecting..."));
}



void RemoteAccessWidgetToolBar::updatePosition()
{
	const auto newY = static_cast<int>(m_showHideTimeLine.currentValue() * height());

	if (newY != -y())
	{
		move(x(), qMax(-height(), -newY));
	}
}



void RemoteAccessWidgetToolBar::updateConnectionState()
{
	if (m_parent->vncView()->connection()->state() == VncConnection::State::Connected)
	{
		disappear();
	}
	else
	{
		appear();
	}
}



void RemoteAccessWidgetToolBar::updateScreens()
{
	const auto checkedScreenName = m_screenSelectActions->checkedAction() ?
		m_screenSelectActions->checkedAction()->text() :
		QString{};

	const auto screens = m_parent->vncView()->computerControlInterface()->screens();
	m_selectScreenButton->setVisible(screens.size() > 1);

	const auto menu = m_selectScreenButton->menu();
	menu->clear();

	if (screens.size() > 1)
	{
		const auto showAllScreens = menu->addAction(tr("All screens"), this, [=, this]() {
			m_parent->vncView()->setViewport({});
		});

		m_screenSelectActions->addAction(showAllScreens);
		showAllScreens->setCheckable(true);
		showAllScreens->setChecked(checkedScreenName.isEmpty() ||
								   checkedScreenName == showAllScreens->text());

		menu->addSeparator();

		QPoint minimumScreenPosition{};
		for (const auto& screen : screens)
		{
			minimumScreenPosition.setX(qMin(minimumScreenPosition.x(), screen.geometry.x()));
			minimumScreenPosition.setY(qMin(minimumScreenPosition.y(), screen.geometry.y()));
		}

		for (const auto& screen : screens)
		{
			const auto action = menu->addAction(screen.name, this, [=, this]() {
				m_parent->vncView()->setViewport(screen.geometry.translated(-minimumScreenPosition));
			});
			action->setCheckable(true);
			if (action->text() == checkedScreenName)
			{
				action->setChecked(true);
			}
			m_screenSelectActions->addAction(action);
		}

		if (m_screenSelectActions->checkedAction())
		{
			m_screenSelectActions->checkedAction()->trigger();
		}
		else
		{
			showAllScreens->setChecked(true);
			showAllScreens->trigger();
		}
	}
	else
	{
		m_parent->vncView()->setViewport({});
	}
}



void RemoteAccessWidgetToolBar::updateFeatureStates()
{
	auto cci = m_parent->computerControlInterface();
	if (cci.isNull())
	{
		return;
	}

	const auto& active = cci->activeFeatures();

	if (m_lockButton)
	{
		const bool locked = active.contains(ScreenLockFeatureUid);
		m_lockButton->setChecked(locked);
	}

	if (m_demoButton)
	{
		bool demoActive = active.contains(DemoFeatureUid);
		if (!demoActive)
		{
			const auto& related = VeyonCore::featureManager().relatedFeatures(DemoFeatureUid);
			for (const auto& f : related)
			{
				if (active.contains(f.uid()))
				{
					demoActive = true;
					break;
				}
			}
		}
		m_demoButton->setChecked(demoActive);
	}
}



void RemoteAccessWidgetToolBar::populateDemoMenu()
{
	if (m_demoButton == nullptr || m_demoButton->menu() == nullptr)
	{
		return;
	}

	auto* menu = m_demoButton->menu();
	menu->clear();

	auto* master = VeyonCore::instance()->findChild<VeyonMasterInterface*>();
	auto cci = m_parent->computerControlInterface();
	if (master == nullptr || cci.isNull())
	{
		return;
	}

	const auto& demoFeature = VeyonCore::featureManager().feature(DemoFeatureUid);
	const auto disabledFeatures = VeyonCore::config().disabledFeatures();

	if (m_demoButton->isChecked())
	{
		auto stopLabel = demoFeature.displayNameActive().isEmpty()
			? tr("Stop demo")
			: demoFeature.displayNameActive();
		if (stopLabel == QStringLiteral("Оставить демонстрацию"))
		{
			stopLabel = QStringLiteral("Остановить демонстрацию");
		}
		menu->addAction(QIcon(QStringLiteral(":/core/media-playback-stop.png")), stopLabel, this, [master]() {
			master->resetToMonitoringMode();
		});
		menu->addSeparator();
	}

	const auto& related = VeyonCore::featureManager().relatedFeatures(DemoFeatureUid);
	for (const auto& subFeature : related)
	{
		if (subFeature.testFlag(Feature::Flag::Master) &&
			subFeature.parentUid() == DemoFeatureUid &&
			disabledFeatures.contains(subFeature.uid().toString()) == false)
		{
			menu->addAction(QIcon(subFeature.iconUrl()), subFeature.displayName(), this, [master, cci, subFeature]() {
				QMetaObject::invokeMethod(master, "selectComputerByUid",
										  Q_ARG(NetworkObject::Uid, cci->computer().networkObjectUid()));
				QMetaObject::invokeMethod(master, "runFeature",
										  Q_ARG(Feature, subFeature));
			});
		}
	}
}



void RemoteAccessWidgetToolBar::populateNetworkMenu()
{
	if (m_networkButton == nullptr || m_networkButton->menu() == nullptr)
	{
		return;
	}

	auto* menu = m_networkButton->menu();
	menu->clear();

	const bool isRu = (QLocale().language() == QLocale::Russian);
	auto* conn = m_parent->vncView()->connection();
	const auto currentProfile = VeyonCore::config().vncNetworkProfile();

	auto profileLabel = [isRu](VncConnectionConfiguration::NetworkProfile p) {
		switch (p)
		{
		case VncConnectionConfiguration::NetworkProfile::Auto:
			return isRu ? QStringLiteral("Авто (адаптивно)") : tr("Auto (Adaptive)");
		case VncConnectionConfiguration::NetworkProfile::LanFast:
			return isRu ? QStringLiteral("LAN (макс. скорость)") : tr("LAN (Fast)");
		case VncConnectionConfiguration::NetworkProfile::Balanced:
			return isRu ? QStringLiteral("Wi-Fi (баланс)") : tr("Wi-Fi (Balanced)");
		case VncConnectionConfiguration::NetworkProfile::LowBandwidth:
			return isRu ? QStringLiteral("Экономный (медленная сеть)") : tr("Low Bandwidth");
		}
		return QString();
	};

	auto* profileGroup = new QActionGroup(menu);
	for (const auto profile : {
			 VncConnectionConfiguration::NetworkProfile::Auto,
			 VncConnectionConfiguration::NetworkProfile::LanFast,
			 VncConnectionConfiguration::NetworkProfile::Balanced,
			 VncConnectionConfiguration::NetworkProfile::LowBandwidth})
	{
		auto* act = menu->addAction(profileLabel(profile), this, [this, conn, profile]() {
			VeyonCore::config().setVncNetworkProfile(profile);
			if (conn)
			{
				conn->setNetworkProfile(profile);
			}
			if (auto cci = m_parent->computerControlInterface(); cci && m_parent->isH264Active())
			{
				FeatureMessage msg{H264StreamFeatureUid, RemoteAccessFeaturePlugin::H264Command::SetProfile};
				msg.addArgument(RemoteAccessFeaturePlugin::Argument::H264NetworkProfile, static_cast<int>(profile));
				cci->sendFeatureMessage(msg);
			}
		});
		act->setCheckable(true);
		act->setChecked(currentProfile == profile);
		profileGroup->addAction(act);
	}

	menu->addSeparator();

	auto* h264Action = menu->addAction(
		isRu ? QStringLiteral("Предпочитать H.264 (авто-fallback на VNC)") : tr("Prefer H.264 (auto fallback to VNC)"),
		this, [this](bool checked) {
			VeyonCore::config().setH264StreamingEnabled(checked);
			if (!checked)
			{
				m_parent->stopH264Stream();
			}
			else if (auto cci = m_parent->computerControlInterface())
			{
				FeatureMessage msg{H264StreamFeatureUid, RemoteAccessFeaturePlugin::H264Command::Start};
				msg.addArgument(RemoteAccessFeaturePlugin::Argument::H264NetworkProfile,
								static_cast<int>(VeyonCore::config().vncNetworkProfile()));
				cci->sendFeatureMessage(msg);
			}
		});
	h264Action->setCheckable(true);
	h264Action->setChecked(VeyonCore::config().h264StreamingEnabled());

	menu->addSeparator();

	QString statusLine;
	if (m_parent->isH264Active() && m_parent->h264Client())
	{
		auto* hc = m_parent->h264Client();
		statusLine = QStringLiteral("H.264 %1 · %2 ms · %3 fps · %4 kbps")
						 .arg(H264Decoder::isHardwareAccelerated() ? QStringLiteral("HW") : QStringLiteral("SW"))
						 .arg(hc->rttMs())
						 .arg(QString::number(hc->decodedFps(), 'f', 1))
						 .arg(hc->throughputKbps());
	}
	else if (conn)
	{
		const auto st = conn->streamStats();
		statusLine = QStringLiteral("VNC (%1) · %2 ms · %3 fps · z%4/q%5")
						 .arg(profileLabel(st.effectiveProfile))
						 .arg(st.rttMs)
						 .arg(QString::number(st.fps, 'f', 1))
						 .arg(st.compressLevel)
						 .arg(st.qualityLevel);
	}
	if (!statusLine.isEmpty())
	{
		auto* infoAction = menu->addAction(statusLine);
		infoAction->setEnabled(false);
	}
}



void RemoteAccessWidgetToolBar::populateActionsMenu()
{
	if (m_actionsButton == nullptr || m_actionsButton->menu() == nullptr)
	{
		return;
	}

	auto* menu = m_actionsButton->menu();
	menu->clear();

	auto* master = VeyonCore::instance()->findChild<VeyonMasterInterface*>();
	auto cci = m_parent->computerControlInterface();
	if (master == nullptr || cci.isNull())
	{
		return;
	}

	const auto disabledFeatures = VeyonCore::config().disabledFeatures();
	const auto monitoringModeUid = VeyonCore::builtinFeatures().monitoringMode().feature().uid();

	auto pluginUids = VeyonCore::pluginManager().pluginUids();
	std::sort(pluginUids.begin(), pluginUids.end(), [](const Plugin::Uid a, const Plugin::Uid b) {
		return a.toString() < b.toString();
	});

	for (const auto& pluginUid : std::as_const(pluginUids))
	{
		for (const auto& feature : VeyonCore::featureManager().features(pluginUid))
		{
			if (feature.testFlag(Feature::Flag::Master) == false ||
				feature.testFlag(Feature::Flag::Meta) ||
				feature.parentUid().isNull() == false ||
				disabledFeatures.contains(feature.uid().toString()))
			{
				continue;
			}

			// Skip features already represented directly on the Remote Access toolbar
			if (feature.uid() == monitoringModeUid ||
				feature.uid() == ScreenLockFeatureUid ||
				feature.uid() == DemoFeatureUid ||
				feature.uid() == RemoteViewFeatureUid ||
				feature.uid() == RemoteControlFeatureUid ||
				feature.uid() == ScreenshotFeatureUid)
			{
				continue;
			}

			// Collect enabled sub-features if any (e.g. predefined apps or websites)
			FeatureList subFeatures;
			const auto& related = VeyonCore::featureManager().relatedFeatures(feature.uid());
			for (const auto& rf : related)
			{
				if (rf.testFlag(Feature::Flag::Master) &&
					rf.parentUid() == feature.uid() &&
					disabledFeatures.contains(rf.uid().toString()) == false)
				{
					subFeatures.append(rf);
				}
			}

			if (subFeatures.isEmpty() == false)
			{
				auto* subMenu = menu->addMenu(QIcon(feature.iconUrl()), feature.displayName());
				for (const auto& subFeature : subFeatures)
				{
					subMenu->addAction(QIcon(subFeature.iconUrl()), subFeature.displayName(), this,
									   [master, cci, subFeature]() {
						VeyonCore::featureManager().startFeature(*master, subFeature, {cci});
					});
				}
				subMenu->addSeparator();
				subMenu->addAction(QIcon(feature.iconUrl()), feature.displayName(), this,
								   [master, cci, feature]() {
					VeyonCore::featureManager().startFeature(*master, feature, {cci});
				});
			}
			else
			{
				menu->addAction(QIcon(feature.iconUrl()), feature.displayName(), this,
								[master, cci, feature]() {
					VeyonCore::featureManager().startFeature(*master, feature, {cci});
				});
			}
		}
	}
}



RemoteAccessWidget::RemoteAccessWidget(const ComputerControlInterface::Pointer& computerControlInterface,
									   bool startViewOnly, bool showViewOnlyToggleButton) :
	QWidget(nullptr),
	m_computerControlInterface(computerControlInterface),
	m_vncView(new VncViewWidget(computerControlInterface, {}, this)),
	m_toolBar(new RemoteAccessWidgetToolBar(this, startViewOnly, showViewOnlyToggleButton))
{
	const auto openOnMasterScreen = VeyonCore::config().showFeatureWindowsOnSameScreen();
	const auto master = VeyonCore::instance()->findChild<VeyonMasterInterface*>();
	if (master && openOnMasterScreen)
	{
		const auto masterWindow = master->mainWindow();
		move(masterWindow->x(), masterWindow->y());
	}
	else
	{
		move(0, 0);
	}

	updateRemoteAccessTitle();
	connect(m_computerControlInterface.data(), &ComputerControlInterface::userChanged, this, &RemoteAccessWidget::updateRemoteAccessTitle);

	setWindowIcon(QPixmap(QStringLiteral(":/remoteaccess/kmag.png")));
	setAttribute(Qt::WA_DeleteOnClose, true);
	setAcceptDrops(true);

	m_vncView->move(0, 0);
	m_vncView->setAcceptDrops(false);
	m_vncView->installEventFilter(this);

	const bool isRu = (QLocale().language() == QLocale::Russian);
	m_dropOverlay = new QLabel(
		isRu ? QStringLiteral("Отпустите файлы или папки, чтобы отправить сюда")
			 : tr("Drop files or folders here to send to this point"),
		this);
	m_dropOverlay->setAlignment(Qt::AlignCenter);
	m_dropOverlay->setAttribute(Qt::WA_TransparentForMouseEvents, true);
	m_dropOverlay->setStyleSheet(QStringLiteral(
		"QLabel {"
		"  background-color: rgba(24, 118, 210, 88);"
		"  border: 3px dashed rgba(255, 255, 255, 220);"
		"  color: #ffffff;"
		"  font-size: 16px;"
		"  font-weight: 600;"
		"}"));
	m_dropOverlay->hide();

	m_dropToast = new QLabel(this);
	m_dropToast->setAlignment(Qt::AlignCenter);
	m_dropToast->setAttribute(Qt::WA_TransparentForMouseEvents, true);
	m_dropToast->hide();

	m_dropToastTimer = new QTimer(this);
	m_dropToastTimer->setSingleShot(true);
	connect(m_dropToastTimer, &QTimer::timeout, m_dropToast, &QWidget::hide);
	connect(m_vncView, &VncViewWidget::mouseAtBorder, m_toolBar, &RemoteAccessWidgetToolBar::appear);
	connect(m_vncView, &VncViewWidget::sizeHintChanged, this, &RemoteAccessWidget::updateSize);

	auto* toggleToolbarShortcut = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+T")), this);
	connect(toggleToolbarShortcut, &QShortcut::activated, m_toolBar, &RemoteAccessWidgetToolBar::toggleVisible);

	showMaximized();
	VeyonCore::platform().coreFunctions().raiseWindow(this, false);

	showNormal();

	updateSize();
	updateLayout();

	setViewOnly(startViewOnly);

	// Request optional H.264 stream from updated peers (older peers ignore cleanly and stay on VNC)
	if (VeyonCore::config().h264StreamingEnabled() && H264Decoder::isAvailable())
	{
		m_h264Requested = true;
		QTimer::singleShot(400, this, [this]() {
			if (m_computerControlInterface && VeyonCore::config().h264StreamingEnabled())
			{
				FeatureMessage msg{H264StreamFeatureUid, RemoteAccessFeaturePlugin::H264Command::Start};
				msg.addArgument(RemoteAccessFeaturePlugin::Argument::H264NetworkProfile,
								static_cast<int>(VeyonCore::config().vncNetworkProfile()));
				m_computerControlInterface->sendFeatureMessage(msg);
			}
		});
	}
}



RemoteAccessWidget::~RemoteAccessWidget()
{
	stopH264Stream();
	delete m_vncView;
}



void RemoteAccessWidget::startH264Stream(int port, const QByteArray& token)
{
	if (!VeyonCore::config().h264StreamingEnabled() || !H264Decoder::isAvailable() || m_computerControlInterface.isNull())
	{
		return;
	}

	stopH264Stream(false);

	m_h264Client = new H264StreamClient(this);
	connect(m_h264Client, &H264StreamClient::frameDecoded, this, [this](const QImage& frame) {
		if (m_vncView)
		{
			if (!m_vncView->hasExternalFrame() && m_vncView->connection())
			{
				m_vncView->connection()->setSkipFramebufferUpdates(true);
				vInfo() << "RemoteAccessWidget: switched to H.264 stream for" << m_computerControlInterface->computerName();
			}
			m_vncView->setExternalFrame(frame);
		}
	});
	connect(m_h264Client, &H264StreamClient::disconnected, this, [this]() {
		stopH264Stream(true);
	});
	connect(m_h264Client, &H264StreamClient::errorOccurred, this, [this](const QString& reason) {
		vDebug() << "RemoteAccessWidget H.264 fallback to VNC:" << reason;
		stopH264Stream(true);
	});

	QString host = m_computerControlInterface->computer().hostAddress().toString();
	const int colonIdx = host.lastIndexOf(QLatin1Char(':'));
	if (colonIdx > 0 && host.contains(QLatin1Char('[')) == false && host.count(QLatin1Char(':')) == 1)
	{
		host = host.left(colonIdx);
	}
	m_h264Client->connectToHost(host, port, token);
}



void RemoteAccessWidget::stopH264Stream(bool notifyServer)
{
	if (m_h264Client)
	{
		m_h264Client->disconnect(this);
		m_h264Client->disconnectFromHost();
		m_h264Client->deleteLater();
		m_h264Client = nullptr;
	}
	if (m_vncView)
	{
		m_vncView->clearExternalFrame();
		if (m_vncView->connection())
		{
			m_vncView->connection()->setSkipFramebufferUpdates(false);
			m_vncView->connection()->requestFullFramebufferUpdate();
		}
	}
	if (notifyServer && m_h264Requested && m_computerControlInterface)
	{
		FeatureMessage msg{H264StreamFeatureUid, RemoteAccessFeaturePlugin::H264Command::Stop};
		m_computerControlInterface->sendFeatureMessage(msg);
		m_h264Requested = false;
	}
}



bool RemoteAccessWidget::isH264Active() const
{
	return m_h264Client != nullptr && m_h264Client->isConnected() && m_h264Client->hasDecodedFrame();
}



VncView* RemoteAccessWidget::vncView() const
{
	return m_vncView;
}



bool RemoteAccessWidget::eventFilter(QObject* object, QEvent* event)
{
	if (event->type() == QEvent::KeyRelease &&
		dynamic_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape &&
		m_vncView->connection()->isConnected() == false)
	{
		close();
		return true;
	}

	if (object == m_vncView && event->type() == QEvent::FocusOut)
	{
		m_toolBar->disappear();
	}

	if (event->type() == QEvent::KeyPress && m_vncView->viewOnly())
	{
		const auto screens = m_vncView->computerControlInterface()->screens();
		const auto key = static_cast<QKeyEvent*>(event)->key();
		if (screens.size() > 1 && (key == Qt::Key_Tab || key == Qt::Key_Backtab))
		{
			if (key == Qt::Key_Tab)
			{
				if (m_currentScreen < screens.size() - 1)
				{
					m_currentScreen++;
				}
				else
				{
					m_currentScreen = -1;
				}
			}

			if (key == Qt::Key_Backtab)
			{
				if (m_currentScreen == -1)
				{
					m_currentScreen = screens.size() - 1;
				}
				else if (m_currentScreen > 0)
				{
					m_currentScreen--;
				}
				else
				{
					m_currentScreen = -1;
				}
			}

			if (m_currentScreen == -1)
			{
				m_vncView->setViewport({});
			}
			else
			{
				QPoint minimumScreenPosition{};
				for (const auto& screen : screens)
				{
					minimumScreenPosition.setX(qMin(minimumScreenPosition.x(), screen.geometry.x()));
					minimumScreenPosition.setY(qMin(minimumScreenPosition.y(), screen.geometry.y()));
				}
				m_vncView->setViewport(screens[m_currentScreen].geometry.translated(-minimumScreenPosition));
			}
			Q_EMIT screenChangedInRemoteAccessWidget(m_currentScreen);
			return true;
		}

		return false;
	}

	return QWidget::eventFilter(object, event);
}



#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
void RemoteAccessWidget::enterEvent(QEnterEvent* event)
#else
void RemoteAccessWidget::enterEvent(QEvent* event)
#endif
{
	m_toolBar->disappear();

	QWidget::enterEvent(event);
}



void RemoteAccessWidget::leaveEvent(QEvent* event)
{
	QTimer::singleShot(AppearDelay, this, [this]() {
		if (underMouse() == false && window()->isActiveWindow())
		{
			m_toolBar->appear();
		}
	});

	QWidget::leaveEvent(event);
}



void RemoteAccessWidget::updateLayout()
{
	if (m_toolBar == nullptr || m_vncView == nullptr)
	{
		return;
	}

	m_toolBar->setFixedSize(width(), m_toolBar->height());
	if (m_toolBar->isPinned())
	{
		const int barHeight = m_toolBar->height();
		m_vncView->move(0, barHeight);
		m_vncView->setFixedSize(width(), qMax(1, height() - barHeight));
	}
	else
	{
		m_vncView->move(0, 0);
		m_vncView->setFixedSize(size());
	}
	if (m_dropOverlay)
	{
		m_dropOverlay->setGeometry(m_vncView->geometry());
	}
	positionDropToast();
	m_toolBar->raise();
}



void RemoteAccessWidget::dragEnterEvent(QDragEnterEvent* event)
{
	if (extractLocalDropPaths(event->mimeData()).isEmpty() == false)
	{
		event->setDropAction(Qt::CopyAction);
		event->accept();
		if (m_dropOverlay)
		{
			m_dropOverlay->setGeometry(m_vncView->geometry());
			m_dropOverlay->show();
			m_dropOverlay->raise();
			m_toolBar->raise();
		}
		return;
	}

	event->ignore();
}



void RemoteAccessWidget::dragMoveEvent(QDragMoveEvent* event)
{
	if (extractLocalDropPaths(event->mimeData()).isEmpty() == false)
	{
		event->setDropAction(Qt::CopyAction);
		event->accept();
		return;
	}

	event->ignore();
}



void RemoteAccessWidget::dragLeaveEvent(QDragLeaveEvent* event)
{
	if (m_dropOverlay)
	{
		m_dropOverlay->hide();
	}

	QWidget::dragLeaveEvent(event);
}



void RemoteAccessWidget::dropEvent(QDropEvent* event)
{
	if (m_dropOverlay)
	{
		m_dropOverlay->hide();
	}

	const QStringList paths = extractLocalDropPaths(event->mimeData());
	if (paths.isEmpty() || m_computerControlInterface.isNull())
	{
		event->ignore();
		return;
	}

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	const QPoint dropPos = event->position().toPoint();
#else
	const QPoint dropPos = event->pos();
#endif
	const QPoint posInVncView = m_vncView->mapFromParent(dropPos);

	QPoint fbPos(-1, -1);
	const QSize scaled = m_vncView->scaledSize();
	const QRect vp = m_vncView->viewport();
	const QSize effSize = m_vncView->effectiveFramebufferSize();
	if (scaled.width() > 0 && scaled.height() > 0 && effSize.width() > 0 && effSize.height() > 0)
	{
		const int clampedX = qBound(0, posInVncView.x(), scaled.width() - 1);
		const int clampedY = qBound(0, posInVncView.y(), scaled.height() - 1);
		const int rawX = clampedX * effSize.width() / scaled.width() + vp.x();
		const int rawY = clampedY * effSize.height() / scaled.height() + vp.y();
		fbPos = QPoint(qMax(0, rawX), qMax(0, rawY));
	}

	QVariantMap args{
		{QStringLiteral("files"), paths},
		{QStringLiteral("destinationDirectory"), QStringLiteral("Desktop")},
		{QStringLiteral("overwriteExistingFile"), true},
	};
	if (fbPos.x() >= 0 && fbPos.y() >= 0)
	{
		args.insert(QStringLiteral("dropTargetPoint"), fbPos);
	}

	const ComputerControlInterfaceList targets{m_computerControlInterface};
	const bool isRu = (QLocale().language() == QLocale::Russian);

	VeyonCore::featureManager().controlFeature(DistributeFilesFeatureUid,
											   FeatureProviderInterface::Operation::Start,
											   args, targets);
	event->setDropAction(Qt::CopyAction);
	event->accept();

	const QString label = (paths.size() == 1)
		? (isRu ? QStringLiteral("Отправка: %1").arg(QFileInfo(paths.constFirst()).fileName())
				: tr("Sending: %1").arg(QFileInfo(paths.constFirst()).fileName()))
		: (isRu ? QStringLiteral("Отправка объектов: %1").arg(paths.size())
				: tr("Sending %1 items…").arg(paths.size()));
	showDropToast(label, false);
}



void RemoteAccessWidget::showDropToast(const QString& text, bool isError)
{
	if (m_dropToast == nullptr || m_dropToastTimer == nullptr)
	{
		return;
	}

	m_dropToast->setStyleSheet(isError
		? QStringLiteral("QLabel { background-color: rgba(183, 28, 28, 220); color: #ffffff; "
						 "border-radius: 10px; padding: 8px 16px; font-size: 13px; font-weight: 600; }")
		: QStringLiteral("QLabel { background-color: rgba(24, 24, 28, 215); color: #ffffff; "
						 "border-radius: 10px; padding: 8px 16px; font-size: 13px; font-weight: 600; }"));
	m_dropToast->setText(text);
	m_dropToast->adjustSize();
	positionDropToast();
	m_dropToast->show();
	m_dropToast->raise();
	m_dropToastTimer->start(3000);
}



void RemoteAccessWidget::positionDropToast()
{
	if (m_dropToast == nullptr || m_vncView == nullptr)
	{
		return;
	}

	const QRect viewRect = m_vncView->geometry();
	const int x = viewRect.x() + (viewRect.width() - m_dropToast->width()) / 2;
	const int y = viewRect.bottom() - m_dropToast->height() - 24;
	m_dropToast->move(qMax(12, x), qMax(viewRect.top() + 12, y));
}



void RemoteAccessWidget::resizeEvent(QResizeEvent* event)
{
	updateLayout();

	QWidget::resizeEvent(event);
}



void RemoteAccessWidget::updateSize()
{
	// don't resize or move maximized or fullscreen windows
	if (isMaximized() || isFullScreen())
	{
		return;
	}

	if (!(windowState() & Qt::WindowFullScreen))
	{
		auto newSize = m_vncView->sizeHint();
		const int extraHeight = (m_toolBar && m_toolBar->isPinned()) ? m_toolBar->height() : 0;
		newSize.setHeight(newSize.height() + extraHeight);

		// the size hint may span multiple screens, so don't exceed the available area of the current screen
		const auto* windowScreen = screen();
		if (windowScreen)
		{
			const auto maximumSize = windowScreen->availableGeometry().size() - (frameSize() - size());
			if (newSize.width() > maximumSize.width() || newSize.height() > maximumSize.height())
			{
				const QSize maxViewSize(maximumSize.width(), qMax(1, maximumSize.height() - extraHeight));
				newSize = m_vncView->sizeHint().scaled(maxViewSize, Qt::KeepAspectRatio);
				newSize.setHeight(newSize.height() + extraHeight);
			}
		}

		resize(newSize);

		// also keep the window within the available area of the screen, e.g. if it has been
		// moved to the position of the master window
		if (windowScreen)
		{
			const auto availableGeometry = windowScreen->availableGeometry();
			QRect frame{frameGeometry().topLeft(), newSize + (frameSize() - size())};
			frame.moveRight(qMin(frame.right(), availableGeometry.right()));
			frame.moveBottom(qMin(frame.bottom(), availableGeometry.bottom()));
			frame.moveLeft(qMax(frame.left(), availableGeometry.left()));
			frame.moveTop(qMax(frame.top(), availableGeometry.top()));
			if (frame.topLeft() != frameGeometry().topLeft())
			{
				move(frame.topLeft());
			}
		}
	}
}



void RemoteAccessWidget::toggleFullScreen(bool _on)
{
	if (_on)
	{
		setWindowState(windowState() | Qt::WindowFullScreen);
	}
	else
	{
		setWindowState(windowState() & ~Qt::WindowFullScreen);
	}
}



void RemoteAccessWidget::setViewOnly(bool viewOnly)
{
	m_vncView->setViewOnly(viewOnly);
	m_toolBar->updateControls(viewOnly);
	m_toolBar->update();
}



void RemoteAccessWidget::takeScreenshot()
{
	if (m_vncView && m_vncView->hasExternalFrame())
	{
		const auto user = m_computerControlInterface->userLoginName();
		const auto host = m_computerControlInterface->computer().hostAddress().toString();
		const auto fileName = Screenshot::constructFileName(user, host);
		const auto dir = VeyonCore::filesystem().expandPath(VeyonCore::config().screenshotDirectory());
		VeyonCore::filesystem().ensurePathExists(dir);
		m_vncView->externalFrame().save(QDir(dir).filePath(fileName), "PNG");
		return;
	}
	Screenshot().take(m_computerControlInterface);
}



void RemoteAccessWidget::updateRemoteAccessTitle()
{
	const auto username = m_computerControlInterface->userFullName().isEmpty() ?
		VeyonCore::stripDomain(m_computerControlInterface->userLoginName()) :
		m_computerControlInterface->userFullName();

	if (username.isEmpty())
	{
		setWindowTitle(tr("%1 - Veyon Remote Access").arg(m_computerControlInterface->computerName()));
	}
	else
	{
		setWindowTitle(tr("%1 - %2 - Veyon Remote Access").arg(username, m_computerControlInterface->computerName()));
	}
}
