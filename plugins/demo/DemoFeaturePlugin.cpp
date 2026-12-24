// SPDX-FileCopyrightText: 2017-2026 Tobias Junghans <tobydox@veyon.io>
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QScreen>
#include <QTimer>

#include "AuthenticationCredentials.h"
#include "Computer.h"
#include "ComputerControlInterface.h"
#include "CryptoCore.h"
#include "DemoClient.h"
#include "DemoConfigurationPage.h"
#include "DemoFeaturePlugin.h"
#include "DemoServer.h"
#include "FeatureWorkerManager.h"
#include "HostAddress.h"
#include "Logger.h"
#ifdef Q_OS_MACOS
#include "MacOsDemoSourceDialog.h"
#include "MacOsScreenCaptureVncServer.h"
#endif
#include "PlatformPluginInterface.h"
#include "PlatformSessionFunctions.h"
#include "VeyonConfiguration.h"
#include "VeyonMasterInterface.h"
#include "VeyonServerInterface.h"


DemoFeaturePlugin::DemoFeaturePlugin(QObject* parent) :
	QObject(parent),
	m_demoFeature(QStringLiteral("Demo"),
				  Feature::Flag::Mode | Feature::Flag::AllComponents,
				  Feature::Uid("6f4cd922-b63e-40bf-9451-536065c7cdf9"),
				  Feature::Uid(),
				  tr("Demo"), tr("Stop demo"),
				  tr("Share your screen or allow a user to share his screen with other users."),
				  QStringLiteral(":/demo/demo.png")),
	m_demoClientFullScreenFeature(QStringLiteral("FullScreenDemo"),
								  Feature::Flag::Meta | Feature::Flag::AllComponents,
								  Feature::Uid("7b6231bd-eb89-45d3-af32-f70663b2f878"),
								  {}, tr("Full screen demo"), {}, {}),
	m_demoClientWindowFeature(QStringLiteral("WindowDemo"),
							  Feature::Flag::Meta | Feature::Flag::AllComponents,
							  Feature::Uid("ae45c3db-dc2e-4204-ae8b-374cdab8c62c"),
							  {}, tr("Window demo"), {}, {}),
	m_shareOwnScreenFullScreenFeature(QStringLiteral("ShareOwnScreenFullScreen"),
									  Feature::Flag::Mode | Feature::Flag::AllComponents,
									  Feature::Uid("07b375e1-8ab6-4b48-bcb7-75fb3d56035b"),
									  m_demoFeature.uid(),
									  tr("Share your own screen in fullscreen mode"), {},
									  tr("In this mode your screen is being displayed in "
										 "full screen mode on all computers while the input "
										 "devices of the users are locked."),
									  QStringLiteral(":/demo/presentation-fullscreen.png")),
	m_shareOwnScreenWindowFeature(QStringLiteral("ShareOwnScreenWindow"),
								  Feature::Flag::Mode | Feature::Flag::AllComponents,
								  Feature::Uid("68c55fb9-127e-4c9f-9c90-28b998bf1a47"),
								  m_demoFeature.uid(),
								  tr("Share your own screen in a window"), {},
								  tr("In this mode your screen being displayed in a "
									 "window on all computers. The users are "
									 "able to switch to other windows as needed."),
								  QStringLiteral(":/demo/presentation-window.png")),
	m_shareUserScreenFullScreenFeature(QStringLiteral("ShareUserScreenFullScreen"),
									   Feature::Flag::Mode | Feature::Flag::AllComponents,
									   Feature::Uid("b4e542e2-1deb-48ac-910a-bbf8ac9a0bde"),
									   m_demoFeature.uid(),
									   tr("Share selected user's screen in fullscreen mode"), {},
									   tr("In this mode the screen of the selected user is being displayed "
										  "in full screen mode on all computers while the input "
										  "devices of the users are locked."),
									   QStringLiteral(":/demo/presentation-fullscreen.png")),
	m_shareUserScreenWindowFeature(QStringLiteral("ShareUserScreenWindow"),
								   Feature::Flag::Mode | Feature::Flag::AllComponents,
								   Feature::Uid("ebfc5ec4-f725-4bfc-a93a-c6d4864c6806"),
								   m_demoFeature.uid(),
								   tr("Share selected user's screen in a window"), {},
								   tr("In this mode the screen of the selected user being displayed "
									  "in a window on all computers. The users are "
									  "able to switch to other windows as needed."),
								   QStringLiteral(":/demo/presentation-window.png")),
	m_demoServerFeature(QStringLiteral("DemoServer"),
						Feature::Flag::Session | Feature::Flag::Service | Feature::Flag::Worker,
						Feature::Uid("e4b6e743-1f5b-491d-9364-e091086200f4"),
						m_demoFeature.uid(),
						{}, {}, {}),
	m_staticFeatures({m_demoFeature, m_demoServerFeature,
					  m_demoClientFullScreenFeature, m_demoClientWindowFeature,
					  m_shareOwnScreenFullScreenFeature, m_shareOwnScreenWindowFeature,
					  m_shareUserScreenFullScreenFeature, m_shareUserScreenWindowFeature}),
	m_demoAccessToken(CryptoCore::generateChallenge()),
	m_configuration(&VeyonCore::config()),
	m_demoServer(nullptr),
	m_demoClient(nullptr)
{
	connect(qGuiApp, &QGuiApplication::screenAdded, this, &DemoFeaturePlugin::addScreen);
	connect(qGuiApp, &QGuiApplication::screenRemoved, this, &DemoFeaturePlugin::removeScreen);
	connect(&m_demoServerControlTimer, &QTimer::timeout, this, &DemoFeaturePlugin::controlDemoServer);

	updateFeatures();
}



DemoFeaturePlugin::~DemoFeaturePlugin()
{
#ifdef Q_OS_MACOS
	stopMacPreviewClient();
	stopMacDemoServer();
#endif
}



Feature::Uid DemoFeaturePlugin::metaFeature(Feature::Uid featureUid) const
{
	if (featureUid == m_shareOwnScreenFullScreenFeature.uid() ||
		featureUid == m_shareUserScreenFullScreenFeature.uid())
	{
		return m_demoClientFullScreenFeature.uid();
	}
	else if (featureUid == m_shareOwnScreenWindowFeature.uid() ||
			 featureUid == m_shareUserScreenWindowFeature.uid())
	{
		return m_demoClientWindowFeature.uid();
	}

	return FeatureProviderInterface::metaFeature(featureUid);
}



QStringList DemoFeaturePlugin::sensitiveArguments(Feature::Uid featureUid) const
{
	if (hasFeature(featureUid))
	{
		return sensitiveArgumentKeys({Argument::DemoAccessToken, Argument::VncServerPassword});
	}

	return {};
}



bool DemoFeaturePlugin::controlFeature(Feature::Uid featureUid,
									   Operation operation,
									   const QVariantMap& arguments,
									   const ComputerControlInterfaceList& computerControlInterfaces)
{
	if (featureUid == m_demoServerFeature.uid())
	{
		// controlFeature() may be called from a different thread (e.g. by the WebAPI plugin) than the
		// one the control timer runs in, so the demo server state is protected by a mutex
		if (operation == Operation::Start)
		{
			{
				QMutexLocker locker(&m_demoServerMutex);
				m_demoServerArguments = arguments;
				m_demoServerControlInterfaces = computerControlInterfaces;
			}
			setDemoServerActive(true);
			// send the start command right away since the control timer only repeats it
			controlDemoServer();
		}
		else if (operation == Operation::Stop)
		{
			setDemoServerActive(false);
			{
				QMutexLocker locker(&m_demoServerMutex);
				m_demoServerControlInterfaces = computerControlInterfaces;
			}
			controlDemoServer();
			QMutexLocker locker(&m_demoServerMutex);
			m_demoServerControlInterfaces.clear();
		}
		else
		{
			return false;
		}

		return true;
	}

	if (featureUid == m_demoClientFullScreenFeature.uid() || featureUid == m_demoClientWindowFeature.uid())
	{
		return controlDemoClient(featureUid, operation, arguments, computerControlInterfaces);
	}

	return false;
}



bool DemoFeaturePlugin::startFeature(VeyonMasterInterface& master, const Feature& feature,
									 const ComputerControlInterfaceList& computerControlInterfaces)
{
	if (feature == m_shareOwnScreenWindowFeature || feature == m_shareOwnScreenFullScreenFeature)
	{
#ifdef Q_OS_MACOS
		const auto demoClientUid = (feature == m_shareOwnScreenFullScreenFeature)
			? m_demoClientFullScreenFeature.uid()
			: m_demoClientWindowFeature.uid();

		// If the macOS demo server is already running (e.g. a student PC reconnected mid-demo
		// and enforceDesignatedMode() invoked startFeature), attach the student immediately
		// without re-opening the source picker dialog.
		if (m_macDemoRunning)
		{
			auto targetClients = computerControlInterfaces;
			targetClients.removeLocalHostInterfaces();
			QVariantMap args{{argToString(Argument::DemoServerPort), m_macDemoPort}};
			if (m_macDemoH264Port > 0 && !m_macDemoH264Token.isEmpty())
			{
				args.insert(argToString(Argument::H264StreamPort), m_macDemoH264Port);
				args.insert(argToString(Argument::H264StreamToken), m_macDemoH264Token);
			}
			controlFeature(demoClientUid, Operation::Start, args, targetClients);
			return true;
		}

		m_macMaster = &master;
		auto revertMode = [&master]() {
			QTimer::singleShot(0, &master, [&master]() {
				master.resetToMonitoringMode();
			});
		};

		if (!MacOsScreenCaptureVncServer::hasScreenCapturePermission())
		{
			MacOsScreenCaptureVncServer::requestScreenCapturePermission();
			showMacScreenRecordingPermissionDialog(master.mainWindow());
			revertMode();
			return false;
		}

		MacOsShareableContent shareableContent;
		QString enumError;
		if (!MacOsScreenCaptureVncServer::enumerateShareableContent(shareableContent, enumError))
		{
			showMacScreenRecordingPermissionDialog(master.mainWindow(), enumError);
			revertMode();
			return false;
		}

		MacOsDemoSourceDialog sourceDialog(shareableContent,
										   feature == m_shareOwnScreenFullScreenFeature,
										   master.mainWindow());
		if (sourceDialog.exec() != QDialog::Accepted)
		{
			revertMode();
			return false;
		}

		MacOsCaptureTarget target = sourceDialog.selectedTarget();
		const int intervalMs = qMax(33, m_configuration.framebufferUpdateInterval());
		target.maxFps = qBound(10, 1000 / intervalMs, 30);

		stopMacDemoServer();

		m_macCaptureServer = new MacOsScreenCaptureVncServer(this);
		connect(m_macCaptureServer, &MacOsScreenCaptureVncServer::streamStoppedUnexpectedly,
				this, [this](const QString& reason) {
			if (!m_macDemoRunning)
			{
				return;
			}
			vWarning() << "macOS demo capture stream stopped unexpectedly:" << reason;
			const bool isRu = (QLocale::system().language() == QLocale::Russian);
			QWidget* parentWidget = m_macMaster ? m_macMaster->mainWindow() : nullptr;

			if (m_macMaster)
			{
				m_macMaster->resetToMonitoringMode();
			}
			else
			{
				stopMacDemoServer();
			}

			QMessageBox::information(
				parentWidget,
				isRu ? QStringLiteral("Демонстрация завершена") : tr("Demo Stopped"),
				isRu ? QStringLiteral("Трансляция экрана остановлена (выбранное окно было закрыто или захват прерван системой).%1")
						   .arg(reason.isEmpty() ? QString() : QStringLiteral("\n\n") + reason)
					 : tr("Screen broadcasting stopped (the shared window was closed or capture was interrupted).%1")
						   .arg(reason.isEmpty() ? QString() : QStringLiteral("\n\n") + reason));
		});

		int vncPort = 0;
		QByteArray vncPassword;
		QString startError;
		if (!m_macCaptureServer->start(target, vncPort, vncPassword, startError))
		{
			stopMacDemoServer();
			QMessageBox::warning(master.mainWindow(), feature.name(), startError);
			revertMode();
			return false;
		}

		const int demoServerPort = VeyonCore::config().demoServerPort() + VeyonCore::sessionId();
		m_macDemoServer = new DemoServer(vncPort,
										 DemoServer::Password(vncPassword),
										 m_demoAccessToken,
										 m_configuration,
										 demoServerPort,
										 this);
		if (!m_macDemoServer->isListening())
		{
			const bool isRu = (QLocale::system().language() == QLocale::Russian);
			stopMacDemoServer();
			QMessageBox::warning(
				master.mainWindow(),
				feature.name(),
				isRu ? QStringLiteral("Не удалось открыть порт %1 для сервера демонстрации. Возможно, порт занят другим приложением.")
						   .arg(demoServerPort)
					 : tr("Could not listen on demo server port %1. Another application may be using it.")
						   .arg(demoServerPort));
			revertMode();
			return false;
		}

		m_macDemoRunning = true;
		m_macDemoPort = demoServerPort;
		m_macDemoH264Port = m_macCaptureServer->h264Port();
		m_macDemoH264Token = m_macCaptureServer->h264Token();

		auto targetClients = computerControlInterfaces;
		targetClients.removeLocalHostInterfaces();
		QVariantMap args{{argToString(Argument::DemoServerPort), demoServerPort}};
		if (m_macDemoH264Port > 0 && !m_macDemoH264Token.isEmpty())
		{
			args.insert(argToString(Argument::H264StreamPort), m_macDemoH264Port);
			args.insert(argToString(Argument::H264StreamToken), m_macDemoH264Token);
		}
		controlFeature(demoClientUid, Operation::Start, args, targetClients);

		return true;
#else
		// start demo clients
		controlFeature(feature == m_shareOwnScreenFullScreenFeature ? m_demoClientFullScreenFeature.uid() : m_demoClientWindowFeature.uid(),
					   Operation::Start, {}, computerControlInterfaces);

		// start demo server
		controlFeature(m_demoServerFeature.uid(), Operation::Start, {},
					   {master.localSessionControlInterface().weakPointer()});

		return true;
#endif
	}

	if (feature == m_shareUserScreenWindowFeature || feature == m_shareUserScreenFullScreenFeature)
	{
		const auto selectedComputerControlInterfaces = master.selectedComputerControlInterfaces();
		if (selectedComputerControlInterfaces.size() < 1)
		{
			QMessageBox::critical(master.mainWindow(), feature.name(),
								  tr("Please select a user screen to share."));
#ifdef Q_OS_MACOS
			QTimer::singleShot(0, &master, [&master]() { master.resetToMonitoringMode(); });
#endif
			return true;
		}

		if (selectedComputerControlInterfaces.size() > 1)
		{
			QMessageBox::critical(master.mainWindow(), feature.name(),
								  tr("Please select only one user screen to share."));
#ifdef Q_OS_MACOS
			QTimer::singleShot(0, &master, [&master]() { master.resetToMonitoringMode(); });
#endif
			return true;
		}

		auto vncServerPortOffset = 0;
		auto demoServerPort = VeyonCore::config().demoServerPort();

		const auto& demoServerInterface = selectedComputerControlInterfaces.constFirst();
		const auto demoServerHost = demoServerInterface->computer().hostName();
		const auto primaryServerPort = HostAddress::parsePortNumber(demoServerHost);

		if (primaryServerPort > 0)
		{
			const auto sessionId = primaryServerPort - VeyonCore::config().veyonServerPort();
			vncServerPortOffset = sessionId;
			demoServerPort += sessionId;
		}

		// start demo clients
		auto userDemoControlInterfaces = computerControlInterfaces;
		userDemoControlInterfaces.removeAll(demoServerInterface);

		// never send a (potentially fullscreen) demo client to the master
		// computer itself: it is listed as a regular room computer but has to
		// keep control over the running demonstration - it receives a dedicated
		// window demo below instead
		userDemoControlInterfaces.removeLocalHostInterfaces();

		const QVariantMap demoClientArgs{
			{argToString(Argument::DemoServerHost), HostAddress::parseHost(demoServerHost)},
			{argToString(Argument::DemoServerPort), demoServerPort},
		};

		controlFeature(feature == m_shareUserScreenFullScreenFeature ? m_demoClientFullScreenFeature.uid() : m_demoClientWindowFeature.uid(),
					   Operation::Start, demoClientArgs, userDemoControlInterfaces);

		// start demo server on the selected student PC
		controlFeature(m_demoServerFeature.uid(), Operation::Start,
					   {
						   {argToString(Argument::VncServerPortOffset), vncServerPortOffset},
						   {argToString(Argument::DemoServerPort), demoServerPort},
					   },
					   selectedComputerControlInterfaces);

#ifdef Q_OS_MACOS
		// macOS does not run a local veyon-service daemon, so open the teacher's preview
		// DemoClient window directly in-process once the student's DemoServer is up.
		stopMacPreviewClient();
		const auto previewHost = HostAddress::parseHost(demoServerHost);
		const auto previewToken = m_demoAccessToken.toByteArray();
		QTimer::singleShot(500, this, [this, previewHost, demoServerPort, previewToken]() {
			if (!m_demoServerActive)
			{
				return;
			}
			VeyonCore::authenticationCredentials().setToken(previewToken);
			m_macPreviewClient = new DemoClient(previewHost, demoServerPort, false, QRect(), this);
		});
#else
		controlFeature(m_demoClientWindowFeature.uid(), Operation::Start, demoClientArgs,
					   {master.localSessionControlInterface().weakPointer()});
#endif

		return true;
	}

	const auto screenIndex = m_screenSelectionFeatures.indexOf(feature);
	if (screenIndex >= 0)
	{
		m_screenSelection = screenIndex;

		updateFeatures();
	}

	return false;
}



bool DemoFeaturePlugin::stopFeature(VeyonMasterInterface& master, const Feature& feature,
									const ComputerControlInterfaceList& computerControlInterfaces)
{
	if (feature == m_demoFeature ||
		feature == m_shareOwnScreenWindowFeature || feature == m_shareOwnScreenFullScreenFeature ||
		feature == m_shareUserScreenWindowFeature || feature == m_shareUserScreenFullScreenFeature)
	{
		controlFeature(m_demoClientFullScreenFeature.uid(), Operation::Stop, {}, computerControlInterfaces);
		controlFeature(m_demoClientWindowFeature.uid(), Operation::Stop, {}, computerControlInterfaces);

		controlFeature(m_demoClientWindowFeature.uid(), Operation::Stop, {},
					   {master.localSessionControlInterface().weakPointer()});

		// no demo clients left?
		if (m_demoServerClients.isEmpty())
		{
#ifdef Q_OS_MACOS
			stopMacPreviewClient();
			stopMacDemoServer();
#endif
			// then we can stop the server
			setDemoServerActive(false);

			// reset demo access token
			m_demoAccessToken = CryptoCore::generateChallenge();
		}

		controlDemoServer();

		return true;
	}

	return false;
}



bool DemoFeaturePlugin::handleFeatureMessage(VeyonServerInterface& server,
											 const MessageContext& messageContext,
											 const FeatureMessage& message)
{
	if (message.featureUid() == m_demoServerFeature.uid())
	{
		if (message.command<FeatureCommand>() == FeatureCommand::StartDemoServer)
		{
			// add VNC server password to message
			server.featureWorkerManager().sendMessageToManagedSystemWorker(
				FeatureMessage{message}
					.addArgument(Argument::VncServerPassword, VeyonCore::authenticationCredentials().internalVncServerPassword().toByteArray())
					.addArgument(Argument::VncServerPort, server.vncServerBasePort() + message.argument(Argument::VncServerPortOffset).toInt()));
		}
		else if (message.command<FeatureCommand>() != FeatureCommand::StopDemoServer ||
				 server.featureWorkerManager().isWorkerRunning(m_demoServerFeature.uid()))
		{
			// forward message to worker
			server.featureWorkerManager().sendMessageToManagedSystemWorker(message);
		}

		return true;
	}

	if (message.featureUid() == m_demoClientFullScreenFeature.uid() ||
		message.featureUid() == m_demoClientWindowFeature.uid())
	{
		// if a demo server is started, it's likely that the demo accidentally was
		// started on master computer as well therefore we deny starting a demo on
		// hosts on which a demo server is running - exception: debug mode
		if (message.featureUid() == m_demoClientFullScreenFeature.uid() &&
			server.featureWorkerManager().isWorkerRunning(m_demoServerFeature.uid()) &&
			VeyonCore::config().logLevel() < Logger::LogLevel::Debug)
		{
			return false;
		}

		if (message.command<FeatureCommand>() == FeatureCommand::StopDemoClient &&
			server.featureWorkerManager().isWorkerRunning(message.featureUid()) == false)
		{
			return true;
		}

		if (VeyonCore::platform().sessionFunctions().currentSessionHasUser() == false)
		{
			vDebug() << "not starting demo client since not running in a user session";
			return true;
		}

		auto socket = qobject_cast<QTcpSocket*>(messageContext.ioDevice());
		if (socket == nullptr)
		{
			vCritical() << "invalid socket";
			return false;
		}

		if (message.command<FeatureCommand>() == FeatureCommand::StartDemoClient &&
			message.argument(Argument::DemoServerHost).toString().isEmpty())
		{
			// set the peer address as demo server host
			server.featureWorkerManager().sendMessageToManagedSystemWorker(
				FeatureMessage{message}
					.addArgument(Argument::DemoServerHost, socket->peerAddress().toString()));
		}
		else
		{
			// forward message to worker
			server.featureWorkerManager().sendMessageToManagedSystemWorker(message);
		}

		return true;
	}

	return false;
}



bool DemoFeaturePlugin::handleFeatureMessage(VeyonWorkerInterface& worker, const FeatureMessage& message)
{
	Q_UNUSED(worker)

	if (message.featureUid() == m_demoServerFeature.uid())
	{
		switch (message.command<FeatureCommand>())
		{
		case FeatureCommand::StartDemoServer:
			if (m_demoServer == nullptr)
			{
				m_demoServer = new DemoServer(message.argument(Argument::VncServerPort).toInt(),
											  message.argument(Argument::VncServerPassword).toByteArray(),
											  message.argument(Argument::DemoAccessToken).toByteArray(),
											  m_configuration,
											  message.argument(Argument::DemoServerPort).toInt(),
											  this);
			}
			return true;

		case FeatureCommand::StopDemoServer:
			if (m_demoServer)
			{
				m_demoServer->terminate();
			}
			m_demoServer = nullptr;

			QCoreApplication::quit();

			return true;

		default:
			break;
		}
	}
	else if (message.featureUid() == m_demoClientFullScreenFeature.uid() ||
			 message.featureUid() == m_demoClientWindowFeature.uid())
	{
		switch (message.command<FeatureCommand>())
		{
		case FeatureCommand::StartDemoClient:
			VeyonCore::authenticationCredentials().setToken(message.argument(Argument::DemoAccessToken).toByteArray());

			if (m_demoClient == nullptr)
			{
				const auto demoServerHost = message.argument(Argument::DemoServerHost).toString();
				const auto demoServerPort = message.argument(Argument::DemoServerPort).toInt();
				const auto isFullscreenDemo = message.featureUid() == m_demoClientFullScreenFeature.uid();
				const auto viewport = message.argument(Argument::Viewport).toRect();
				const auto h264Port = message.argument(Argument::H264StreamPort).toInt();
				const auto h264Token = message.argument(Argument::H264StreamToken).toByteArray();

				vDebug() << "connecting with master" << demoServerHost << "h264Port:" << h264Port;
				m_demoClient = new DemoClient(demoServerHost, demoServerPort, isFullscreenDemo, viewport, nullptr, h264Port, h264Token);
			}
			return true;

		case FeatureCommand::StopDemoClient:
			delete m_demoClient;
			m_demoClient = nullptr;

			QCoreApplication::quit();

			return true;

		default:
			break;
		}
	}

	return false;
}



bool DemoFeaturePlugin::isFeatureActive(VeyonServerInterface& server, Feature::Uid featureUid) const
{
	return featureUid == m_demoFeature.uid() &&
		(server.featureWorkerManager().isWorkerRunning(m_demoClientFullScreenFeature.uid()) ||
		 server.featureWorkerManager().isWorkerRunning(m_demoClientWindowFeature.uid()));
}



ConfigurationPage* DemoFeaturePlugin::createConfigurationPage()
{
	return new DemoConfigurationPage(m_configuration);
}



void DemoFeaturePlugin::addScreen(QScreen* screen)
{
	m_screens = QGuiApplication::screens();

	const auto screenIndex = m_screens.indexOf(screen) + 1;
	if (m_screenSelection > ScreenSelectionNone &&
		screenIndex <= m_screenSelection)
	{
		m_screenSelection++;
	}

	updateFeatures();
}



void DemoFeaturePlugin::removeScreen(QScreen* screen)
{
	const auto screenIndex = m_screens.indexOf(screen) + 1;
	if (screenIndex == m_screenSelection)
	{
		m_screenSelection = ScreenSelectionNone;
	}

	m_screens = QGuiApplication::screens();

	m_screenSelection = qMin(m_screenSelection, m_screens.size());

	updateFeatures();
}



void DemoFeaturePlugin::updateFeatures()
{
	m_screenSelectionFeatures.clear();

	if (m_screens.size() > 1)
	{
		m_screenSelectionFeatures.reserve(m_screens.size() + 1);

		auto allScreensFlags = Feature::Flag::Option | Feature::Flag::Master;
		if (m_screenSelection <= ScreenSelectionNone)
		{
			allScreensFlags |= Feature::Flag::Checked;
		}

		m_screenSelectionFeatures.append(Feature{QStringLiteral("DemoAllScreens"),
												 allScreensFlags,
												 Feature::Uid("2aca1e9f-25f9-4d0f-9729-01b03c80ab28"),
												 m_demoFeature.uid(),
												 tr("All screens"),
												 {},
												 {},
												 {}});

		int index = 1;
		for (auto screen : std::as_const(m_screens))
		{
			const auto name = QStringLiteral("DemoScreen%1").arg(index);
			const auto screenName = VeyonCore::screenName(*screen, index);

			auto flags = Feature::Flag::Option | Feature::Flag::Master;
			if (index == m_screenSelection)
			{
				flags |= Feature::Flag::Checked;
			}

			m_screenSelectionFeatures.append(Feature{name, flags, Feature::Uid::createUuidV5(m_demoFeature.uid(), name), m_demoFeature.uid(), screenName, {}, {}, {}});
			++index;
		}
	}

	m_features = m_staticFeatures + m_screenSelectionFeatures;

	const auto master = VeyonCore::instance()->findChild<VeyonMasterInterface*>();
	if (master)
	{
		master->reloadSubFeatures();
	}
}



QRect DemoFeaturePlugin::viewportFromScreenSelection() const
{
	if (m_screenSelection <= ScreenSelectionNone)
	{
		return {};
	}

	QPoint minimumScreenPosition{};
	for (const auto* screen : m_screens)
	{
		minimumScreenPosition.setX(qMin(minimumScreenPosition.x(), screen->geometry().x()));
		minimumScreenPosition.setY(qMin(minimumScreenPosition.y(), screen->geometry().y()));
	}

	const auto screen = m_screens.value(m_screenSelection - 1);
	if (screen)
	{
		// QScreen::geometry() keeps the native position of the screen but scales its size by the
		// screen's scale factor, while the demo framebuffer always has native pixels
		const auto geometry = screen->geometry();
		return QRect{geometry.topLeft(), geometry.size() * screen->devicePixelRatio()}.translated(-minimumScreenPosition);
	}

	return {};
}



void DemoFeaturePlugin::setDemoServerActive(bool active)
{
	{
		QMutexLocker locker(&m_demoServerMutex);
		m_demoServerActive = active;
	}

	// controlFeature() may be called from a different thread (e.g. by the WebAPI plugin)
	// while timers can only be started and stopped from the thread they belong to - don't block
	// since that thread may not run an event loop (e.g. in the Windows service), in which case
	// the timer never fires and StartDemoServer is only sent once by controlFeature()
	QMetaObject::invokeMethod(&m_demoServerControlTimer, [this, active]() {
		if (active)
		{
			m_demoServerControlTimer.start(DemoServerControlInterval);
		}
		else
		{
			m_demoServerControlTimer.stop();
		}
	});
}



void DemoFeaturePlugin::controlDemoServer()
{
	bool demoServerActive = false;
	QVariantMap demoServerArguments;
	ComputerControlInterfaceList demoServerControlInterfaces;
	{
		QMutexLocker locker(&m_demoServerMutex);
		demoServerActive = m_demoServerActive;
		demoServerArguments = m_demoServerArguments;
		demoServerControlInterfaces = m_demoServerControlInterfaces;
	}

	if (demoServerActive)
	{
		const auto demoServerPort = demoServerArguments.value(argToString(Argument::DemoServerPort),
																VeyonCore::config().demoServerPort() + VeyonCore::sessionId())
										.toInt();
		const auto vncServerPortOffset = demoServerArguments.value(argToString(Argument::VncServerPortOffset),
																	 VeyonCore::sessionId())
											 .toInt();
		const auto demoAccessToken = demoServerArguments.value(argToString(Argument::DemoAccessToken),
																 m_demoAccessToken.toByteArray())
										 .toByteArray();

		sendFeatureMessage(FeatureMessage{m_demoServerFeature.uid(), FeatureCommand::StartDemoServer}
							   .addArgument(Argument::DemoAccessToken, demoAccessToken)
							   .addArgument(Argument::VncServerPortOffset, vncServerPortOffset)
							   .addArgument(Argument::DemoServerPort, demoServerPort),
						   demoServerControlInterfaces);
	}
	else
	{
		sendFeatureMessage(FeatureMessage{m_demoServerFeature.uid(), FeatureCommand::StopDemoServer},
						   demoServerControlInterfaces);
	}
}



bool DemoFeaturePlugin::controlDemoClient(Feature::Uid featureUid, Operation operation, const QVariantMap& arguments,
										  const ComputerControlInterfaceList& computerControlInterfaces)
{
	if (operation == Operation::Start)
	{
		const auto demoAccessToken = arguments.value(argToString(Argument::DemoAccessToken),
													 m_demoAccessToken.toByteArray())
										 .toByteArray();
		const auto demoServerHost = arguments.value(argToString(Argument::DemoServerHost)).toString();
		const auto demoServerPort = arguments.value(argToString(Argument::DemoServerPort),
													VeyonCore::config().demoServerPort() + VeyonCore::sessionId())
										.toInt();
		const auto h264Port = arguments.value(argToString(Argument::H264StreamPort), 0).toInt();
		const auto h264Token = arguments.value(argToString(Argument::H264StreamToken)).toByteArray();

		QRect viewport{
			arguments.value(argToString(Argument::ViewportX)).toInt(),
			arguments.value(argToString(Argument::ViewportY)).toInt(),
			arguments.value(argToString(Argument::ViewportWidth)).toInt(),
			arguments.value(argToString(Argument::ViewportHeight)).toInt()};

		if (viewport.isNull() || viewport.isEmpty())
		{
#ifdef Q_OS_MACOS
			if (!m_macDemoRunning)
			{
				viewport = viewportFromScreenSelection();
			}
#else
			viewport = viewportFromScreenSelection();
#endif
		}

		const auto disableUpdates = m_configuration.slowDownThumbnailUpdates();

		for (const auto& computerControlInterface : computerControlInterfaces)
		{
			m_demoServerClients += computerControlInterface;

			if (disableUpdates &&
				computerControlInterface->updateMode() != ComputerControlInterface::UpdateMode::Live)
			{
				computerControlInterface->setUpdateMode(ComputerControlInterface::UpdateMode::Disabled);
			}
		}

		FeatureMessage startMsg{featureUid, FeatureCommand::StartDemoClient};
		startMsg.addArgument(Argument::DemoAccessToken, demoAccessToken)
				.addArgument(Argument::DemoServerHost, demoServerHost)
				.addArgument(Argument::DemoServerPort, demoServerPort)
				.addArgument(Argument::Viewport, viewport);
		if (h264Port > 0 && !h264Token.isEmpty())
		{
			startMsg.addArgument(Argument::H264StreamPort, h264Port)
					.addArgument(Argument::H264StreamToken, h264Token);
		}
		sendFeatureMessage(startMsg, computerControlInterfaces);

		return true;
	}

	if (operation == Operation::Stop)
	{
		const auto enableUpdates = m_configuration.slowDownThumbnailUpdates();

		for (const auto& computerControlInterface : computerControlInterfaces)
		{
			m_demoServerClients.removeAll(computerControlInterface);

			if (enableUpdates &&
				computerControlInterface->updateMode() == ComputerControlInterface::UpdateMode::Disabled)
			{
				computerControlInterface->setUpdateMode(ComputerControlInterface::UpdateMode::Monitoring);
			}
		}

		sendFeatureMessage(FeatureMessage{featureUid, FeatureCommand::StopDemoClient}, computerControlInterfaces);

		return true;
	}

	return false;
}


#ifdef Q_OS_MACOS
void DemoFeaturePlugin::stopMacPreviewClient()
{
	if (m_macPreviewClient)
	{
		delete m_macPreviewClient;
		m_macPreviewClient = nullptr;
	}
}



void DemoFeaturePlugin::stopMacDemoServer()
{
	m_macDemoRunning = false;
	m_macDemoPort = 0;
	m_macDemoH264Port = 0;
	m_macDemoH264Token.clear();

	if (m_macDemoServer)
	{
		// Immediately close the listening socket so restarting a demo within 1s
		// does not hit "address already in use" while existing connections drain.
		m_macDemoServer->close();
		m_macDemoServer->terminate();
		m_macDemoServer = nullptr;
	}

	if (m_macCaptureServer)
	{
		m_macCaptureServer->stop();
		delete m_macCaptureServer;
		m_macCaptureServer = nullptr;
	}
}



void DemoFeaturePlugin::showMacScreenRecordingPermissionDialog(QWidget* parent, const QString& detailError)
{
	const bool isRu = (QLocale::system().language() == QLocale::Russian);

	QMessageBox box(parent);
	box.setIcon(QMessageBox::Information);
	box.setWindowTitle(isRu ? QStringLiteral("Требуется разрешение «Запись экрана»")
							: tr("Screen Recording Permission Required"));

	QString text = isRu
		? QStringLiteral(
			  "Чтобы транслировать экран, окно или презентацию с MacBook на компьютеры учеников, "
			  "разрешите <b>Veyon Master</b> доступ к <b>Записи экрана и системного аудио</b> в Системных настройках macOS.<br><br>"
			  "1. Нажмите <b>«Открыть Системные настройки»</b> ниже.<br>"
			  "2. Включите переключатель напротив <b>Veyon Master</b> (если после обновления он уже включён — выделите строку, удалите её кнопкой <b>«−»</b> и добавьте <b>/Applications/Veyon Master.app</b> кнопкой <b>«+»</b>).<br>"
			  "3. Перезапустите <b>Veyon Master</b> и повторите запуск демонстрации.")
		: tr(
			  "To broadcast your Mac screen, window, or presentation to students, "
			  "grant <b>Veyon Master</b> permission under <b>Screen &amp; System Audio Recording</b> in macOS System Settings.<br><br>"
			  "1. Click <b>Open System Settings</b> below.<br>"
			  "2. Enable the toggle next to <b>Veyon Master</b> (if already enabled after an update, select it, click <b>−</b> to remove the old entry, and re-add <b>/Applications/Veyon Master.app</b> with <b>+</b>).<br>"
			  "3. Restart <b>Veyon Master</b> and start the demo again.");

	if (!detailError.isEmpty())
	{
		text += QStringLiteral("<br><br><small style=\"color: gray;\">%1</small>").arg(detailError.toHtmlEscaped());
	}

	box.setTextFormat(Qt::RichText);
	box.setText(text);

	auto* openBtn = box.addButton(
		isRu ? QStringLiteral("Открыть Системные настройки") : tr("Open System Settings"),
		QMessageBox::AcceptRole);
	box.addButton(QMessageBox::Cancel);
	box.exec();

	if (box.clickedButton() == openBtn)
	{
		MacOsScreenCaptureVncServer::openScreenRecordingSettings();
	}
}
#endif


IMPLEMENT_CONFIG_PROXY(DemoConfiguration)
