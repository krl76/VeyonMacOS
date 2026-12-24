// SPDX-FileCopyrightText: 2017-2026 Tobias Junghans <tobydox@veyon.io>
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QDateTime>
#include <QInputDialog>
#include <QScreen>
#include <QUuid>

#include "AuthenticationCredentials.h"
#include "FeatureWorkerManager.h"
#include "H264Codec.h"
#include "H264StreamTransport.h"
#include "RemoteAccessFeaturePlugin.h"
#include "RemoteAccessWidget.h"
#include "VeyonConfiguration.h"
#include "VeyonMasterInterface.h"
#include "VeyonServerInterface.h"
#include "VncConnectionConfiguration.h"
#include "VncView.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif


RemoteAccessFeaturePlugin::RemoteAccessFeaturePlugin(QObject* parent) :
	QObject(parent),
	m_remoteViewFeature(QStringLiteral("RemoteView"),
						Feature::Flag::Session | Feature::Flag::Master,
						Feature::Uid("a18e545b-1321-4d4e-ac34-adc421c6e9c8"),
						Feature::Uid(),
						tr("Remote view"), {},
						tr("Open a remote view for a computer without interaction."),
						QStringLiteral(":/remoteaccess/kmag.png")),
	m_remoteControlFeature(QStringLiteral("RemoteControl"),
						   Feature::Flag::Session | Feature::Flag::Master,
						   Feature::Uid("ca00ad68-1709-4abe-85e2-48dff6ccf8a2"),
						   Feature::Uid(),
						   tr("Remote control"), {},
						   tr("Open a remote control window for a computer."),
						   QStringLiteral(":/remoteaccess/krdc.png")),
	m_clipboardExchangeFeature(QStringLiteral("ClipboardExchange"),
							   Feature::Flag::Meta,
							   Feature::Uid("8fa73e19-3d66-4d59-9783-c2a1bb07e20e"),
							   Feature::Uid(),
							   tr("Exchange clipboard contents"), {}, {}),
	m_h264StreamFeature(QStringLiteral("H264RemoteStream"),
						Feature::Flag::Meta,
						Feature::Uid("f24d7c1b-7d9a-4e20-9a3f-09c44b2f6a11"),
						Feature::Uid(),
						tr("Adaptive H.264 remote stream"), {}, {}),
	m_features({m_remoteViewFeature, m_remoteControlFeature, m_clipboardExchangeFeature, m_h264StreamFeature}),
	m_commands({
		{QStringLiteral("view"), m_remoteViewFeature.displayName()},
		{QStringLiteral("control"), m_remoteControlFeature.displayName()},
		{QStringLiteral("help"), tr("Show help about command")},
	}),
	m_clipboardSynchronizationDisabled(VeyonCore::config().clipboardSynchronizationDisabled())
{
	if (VeyonCore::component() == VeyonCore::Component::Server && m_clipboardSynchronizationDisabled == false)
	{
		connect(QGuiApplication::clipboard(), &QClipboard::dataChanged,
				this, &RemoteAccessFeaturePlugin::updateClipboardData);
	}
}



RemoteAccessFeaturePlugin::~RemoteAccessFeaturePlugin()
{
	stopH264CaptureServer();
}



const FeatureList& RemoteAccessFeaturePlugin::featureList() const
{
	return m_features;
}



QStringList RemoteAccessFeaturePlugin::sensitiveArguments(Feature::Uid featureUid) const
{
	// clipboard contents often include passwords
	if (featureUid == m_clipboardExchangeFeature.uid())
	{
		return sensitiveArgumentKeys({Argument::ClipboardText, Argument::ClipboardImage});
	}

	return {};
}



bool RemoteAccessFeaturePlugin::controlFeature(Feature::Uid featureUid, Operation operation, const QVariantMap& arguments,
											   const ComputerControlInterfaceList& computerControlInterfaces)
{
	if (hasFeature(featureUid) &&
		operation == Operation::Start)
	{
		sendFeatureMessage(FeatureMessage{featureUid}
							   .addArgument(Argument::HostName, arguments.value(argToString(Argument::HostName))),
						   computerControlInterfaces);
		return true;
	}

	return false;
}



bool RemoteAccessFeaturePlugin::startFeature(VeyonMasterInterface& master, const Feature& feature,
											 const ComputerControlInterfaceList& computerControlInterfaces)
{
	Q_UNUSED(computerControlInterfaces)

	if (hasFeature(feature.uid()) == false)
	{
		return false;
	}

	const auto viewOnly = feature.uid() == m_remoteViewFeature.uid() ||
		remoteControlEnabled() == false;

	const auto selectedComputerControlInterfaces = master.selectedComputerControlInterfaces();

	if (selectedComputerControlInterfaces.count() > 0)
	{
		for (const auto& computerControlInterface : selectedComputerControlInterfaces)
		{
			createRemoteAccessWindow(computerControlInterface, viewOnly);
		}
	}
	else
	{
		const auto hostAddress = QInputDialog::getText(master.mainWindow(),
													   tr("Remote access"),
													   tr("No computer has been selected so you can enter a hostname "
														  "or IP address of a computer for manual access:"));
		if (hostAddress.isEmpty())
		{
			return false;
		}

		Computer customComputer;
		customComputer.setHostAddress(hostAddress);
		customComputer.setDisplayName(hostAddress);

		createRemoteAccessWindow(ComputerControlInterface::Pointer::create(customComputer), viewOnly);
	}

	return false;
}



bool RemoteAccessFeaturePlugin::handleFeatureMessage(ComputerControlInterface::Pointer computerControlInterface,
													 const FeatureMessage& message)
{
	Q_UNUSED(computerControlInterface)

	if (message.featureUid() == m_clipboardExchangeFeature.uid() && m_clipboardSynchronizationDisabled == false)
	{
		for (auto it = m_vncViews.constBegin(), end = m_vncViews.constEnd(); it != end; ++it)
		{
			if (it->first && it->second->computerControlInterface() == computerControlInterface)
			{
				loadClipboardData(message);
			}
		}

		return true;
	}

	if (message.featureUid() == m_h264StreamFeature.uid() &&
		message.command<H264Command>() == H264Command::Ready)
	{
		const int port = message.argument(Argument::H264Port).toInt();
		const QByteArray token = message.argument(Argument::H264Token).toByteArray();
		if (port > 0 && !token.isEmpty())
		{
			for (auto it = m_vncViews.constBegin(), end = m_vncViews.constEnd(); it != end; ++it)
			{
				if (auto* widget = qobject_cast<RemoteAccessWidget*>(it->first.data());
					widget && widget->computerControlInterface() == computerControlInterface)
				{
					widget->startH264Stream(port, token);
				}
			}
		}
		return true;
	}

	return false;
}



bool RemoteAccessFeaturePlugin::handleFeatureMessage(VeyonServerInterface& server,
													 const MessageContext& messageContext,
													 const FeatureMessage& message)
{
	Q_UNUSED(messageContext)

	if (message.featureUid() == m_remoteViewFeature.uid() ||
		message.featureUid() == m_remoteControlFeature.uid())
	{
		// forward message to worker
		server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(message);
		return true;
	}
	else if (message.featureUid() == m_clipboardExchangeFeature.uid() && m_clipboardSynchronizationDisabled == false)
	{
		loadClipboardData(message);
		return true;
	}
	else if (message.featureUid() == m_h264StreamFeature.uid())
	{
		const auto cmd = message.command<H264Command>();
		if (cmd == H264Command::Start)
		{
			int port = 0;
			QByteArray token;
			const int profileVal = message.argument(Argument::H264NetworkProfile).toInt();
			if (startH264CaptureServer(profileVal, port, token))
			{
				FeatureMessage reply{m_h264StreamFeature.uid(), H264Command::Ready};
				reply.addArgument(Argument::H264Port, port);
				reply.addArgument(Argument::H264Token, token);
				server.sendFeatureMessageReply(messageContext, reply);
			}
			return true;
		}
		else if (cmd == H264Command::SetProfile && m_h264Server)
		{
			const auto profile = static_cast<VncConnectionConfiguration::NetworkProfile>(
				message.argument(Argument::H264NetworkProfile).toInt());
			m_h264Server->setNetworkProfile(profile);
			return true;
		}
		else if (cmd == H264Command::Stop)
		{
			if (m_h264Server && !m_h264Server->hasAuthenticatedClients())
			{
				stopH264CaptureServer();
			}
			return true;
		}
	}

	return false;
}



bool RemoteAccessFeaturePlugin::handleFeatureMessage(VeyonWorkerInterface& worker, const FeatureMessage& message)
{
	Q_UNUSED(worker)

	if (message.featureUid() == m_remoteViewFeature.uid() ||
		message.featureUid() == m_remoteControlFeature.uid())
	{
		const auto viewOnly = message.featureUid() == m_remoteViewFeature.uid() ||
			remoteControlEnabled() == false;

		remoteAccess(message.argument(Argument::HostName).toString(), viewOnly);

		return true;
	}

	return false;
}



void RemoteAccessFeaturePlugin::sendAsyncFeatureMessages(VeyonServerInterface& server,
														 const MessageContext& messageContext)
{
	if (messageContext.ioDevice() == nullptr)
	{
		return;
	}

	const auto clipboardDataVersion = messageContext.ioDevice()->property(clipboardDataVersionProperty()).toInt();

	if (m_clipboardSynchronizationDisabled == false && clipboardDataVersion != m_clipboardDataVersion)
	{
		FeatureMessage message{m_clipboardExchangeFeature.uid()};

		m_clipboardDataMutex.lock();
		storeClipboardData(&message, m_clipboardText, m_clipboardImage);
		m_clipboardDataMutex.unlock();

		server.sendFeatureMessageReply(messageContext, message);
		messageContext.ioDevice()->setProperty(clipboardDataVersionProperty(), m_clipboardDataVersion);
	}
}



QStringList RemoteAccessFeaturePlugin::commands() const
{
	return m_commands.keys();
}



QString RemoteAccessFeaturePlugin::commandHelp(const QString& command) const
{
	return m_commands.value(command);
}



CommandLinePluginInterface::RunResult RemoteAccessFeaturePlugin::handle_view(const QStringList& arguments)
{
	if (arguments.count() < 1)
	{
		return NotEnoughArguments;
	}

	if (remoteViewEnabled() == false)
	{
		return InvalidCommand;
	}

	if (remoteAccess(arguments.first(), true))
	{
		qApp->exec();
		return Successful;
	}

	return Failed;
}



CommandLinePluginInterface::RunResult RemoteAccessFeaturePlugin::handle_control(const QStringList& arguments)
{
	if (arguments.count() < 1)
	{
		return NotEnoughArguments;
	}

	if (remoteControlEnabled() == false)
	{
		return InvalidCommand;
	}

	if (remoteAccess(arguments.first(), false))
	{
		qApp->exec();
		return Successful;
	}

	return Failed;
}



CommandLinePluginInterface::RunResult RemoteAccessFeaturePlugin::handle_help(const QStringList& arguments)
{
	if (arguments.value(0) == QLatin1String("view"))
	{
		printf("\nremoteaccess view <host>\n\n");
		return NoResult;
	}
	else if (arguments.value(0) == QLatin1String("control"))
	{
		printf("\nremoteaccess control <host>\n}n");
		return NoResult;
	}

	return InvalidCommand;
}



bool RemoteAccessFeaturePlugin::remoteViewEnabled() const
{
	return VeyonCore::config().disabledFeatures().contains(m_remoteViewFeature.uid().toString()) == false;
}



bool RemoteAccessFeaturePlugin::remoteControlEnabled() const
{
	return VeyonCore::config().disabledFeatures().contains(m_remoteControlFeature.uid().toString()) == false;
}



bool RemoteAccessFeaturePlugin::initAuthentication()
{
	if (VeyonCore::instance()->initAuthentication() == false)
	{
		vWarning() << "Could not initialize authentication";
		return false;
	}

	return true;
}



bool RemoteAccessFeaturePlugin::remoteAccess(const QString& hostAddress, bool viewOnly)
{
	if (initAuthentication() == false)
	{
		return false;
	}

	Computer remoteComputer;
	remoteComputer.setDisplayName(hostAddress);
	remoteComputer.setHostAddress(hostAddress);

	if (remoteControlEnabled() == false)
	{
		viewOnly = true;
	}

	createRemoteAccessWindow(ComputerControlInterface::Pointer::create(remoteComputer), viewOnly);

	return true;
}



void RemoteAccessFeaturePlugin::createRemoteAccessWindow(const ComputerControlInterface::Pointer& computerControlInterface,
														 bool viewOnly)
{
	auto widget = new RemoteAccessWidget(computerControlInterface, viewOnly,
										 remoteViewEnabled() && remoteControlEnabled());

	// forward clipboard changes as long as the widget exists
	connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, widget, [=, this]() {
		sendClipboardData(widget->computerControlInterface());
	});

	connect(widget, &QObject::destroyed, this, [this](QObject* view) {
		for (auto it = m_vncViews.begin(); it != m_vncViews.end();) // clazy:exclude=detaching-member
		{
			if (it->first == nullptr || it->first == view)
			{
				it = m_vncViews.erase(it);
			}
			else
			{
				it++;
			}
		}
	});

	m_vncViews.append(qMakePair(widget, widget->vncView()));
}



void RemoteAccessFeaturePlugin::storeClipboardData(FeatureMessage* message, const QString& text, const QImage& image)
{
	QBuffer buffer;
	buffer.open(QIODevice::WriteOnly);
	image.save(&buffer, clipboardImageFormat());
	buffer.close();

	message->addArgument(Argument::ClipboardText, text);
	message->addArgument(Argument::ClipboardImage, buffer.data());
}



void RemoteAccessFeaturePlugin::loadClipboardData(const FeatureMessage& message)
{
	if (m_clipboardSynchronizationDisabled)
	{
		return;
	}

	const auto clipboard = QGuiApplication::clipboard();

	const auto text = message.argument(Argument::ClipboardText).toString();
	if (text.isEmpty() == false && clipboard->text() != text)
	{
		clipboard->setText(text);
	}

	// TODO: better support for image I/O on Windows via QWindowsMime

	const auto image = QImage::fromData(message.argument(Argument::ClipboardImage).toByteArray(),
										clipboardImageFormat());
	if (image.isNull() == false && clipboard->image() != image)
	{
		clipboard->setImage(image);
	}
}



void RemoteAccessFeaturePlugin::sendClipboardData(ComputerControlInterface::Pointer computerControlInterface)
{
	if (m_clipboardSynchronizationDisabled)
	{
		return;
	}

	FeatureMessage message{m_clipboardExchangeFeature.uid()};

	const auto clipboard = QGuiApplication::clipboard();

	// TODO: better support for image I/O on Windows via QWindowsMime
	storeClipboardData(&message, clipboard->text(), clipboard->image());

	computerControlInterface->sendFeatureMessage(message);
}



void RemoteAccessFeaturePlugin::updateClipboardData()
{
	if (m_clipboardSynchronizationDisabled)
	{
		return;
	}

	m_clipboardDataMutex.lock();

	const auto clipboard = QGuiApplication::clipboard();

	if (m_clipboardText != clipboard->text())
	{
		m_clipboardText = clipboard->text();
		++m_clipboardDataVersion;
	}

	// TODO: better support for image I/O on Windows via QWindowsMime
	if (m_clipboardImage != clipboard->image())
	{
		m_clipboardImage = clipboard->image();
		++m_clipboardDataVersion;
	}

	m_clipboardDataMutex.unlock();
}



bool RemoteAccessFeaturePlugin::startH264CaptureServer(int profileValue, int& outPort, QByteArray& outToken)
{
#ifndef Q_OS_WIN
	Q_UNUSED(profileValue)
	Q_UNUSED(outPort)
	Q_UNUSED(outToken)
	return false;
#else
	if (!H264Encoder::isAvailable())
	{
		return false;
	}

	const auto profile = static_cast<VncConnectionConfiguration::NetworkProfile>(
		qBound(0, profileValue, static_cast<int>(VncConnectionConfiguration::NetworkProfile::LowBandwidth)));

	if (m_h264Server && m_h264Server->isListening())
	{
		m_h264Server->setNetworkProfile(profile);
		outPort = m_h264Server->serverPort();
		outToken = m_h264SessionToken;
		return true;
	}

	stopH264CaptureServer();

	m_h264SessionToken = QUuid::createUuid().toByteArray(QUuid::WithoutBraces);
	m_h264Encoder = new H264Encoder();
	m_h264Server = new H264StreamServer(this);
	m_h264Server->setFpsBounds(10, 30);

	connect(m_h264Server, &H264StreamServer::keyframeRequested, this, [this]() {
		m_h264ForceKeyframe.store(true);
	});
	connect(m_h264Server, &H264StreamServer::parametersUpdated, this, [this](int bitrateBps, int targetFps) {
		m_h264TargetFps.store(targetFps);
		QMutexLocker locker(&m_h264EncoderMutex);
		if (m_h264Encoder)
		{
			m_h264Encoder->updateBitrateAndFps(bitrateBps, targetFps);
		}
	});
	connect(m_h264Server, &H264StreamServer::clientCountChanged, this, [this](int count) {
		if (count == 0)
		{
			QTimer::singleShot(0, this, [this]() {
				if (m_h264Server && m_h264Server->clientCount() == 0)
				{
					stopH264CaptureServer();
				}
			});
		}
	});

	if (!m_h264Server->start(m_h264SessionToken, 0, profile))
	{
		stopH264CaptureServer();
		return false;
	}

	const auto params = m_h264Server->currentParameters();
	m_h264TargetFps.store(params.targetFps);
	m_h264ForceKeyframe.store(true);
	m_h264CaptureRunning.store(true);

	m_h264CaptureThread = QThread::create([this]() {
		const qint64 startMs = QDateTime::currentMSecsSinceEpoch();
#ifdef Q_OS_WIN
		HDC screenDc = nullptr;
		HDC memDc = nullptr;
		HBITMAP dib = nullptr;
		HGDIOBJ oldObj = nullptr;
		uint8_t* dibBits = nullptr;
		int capW = 0;
		int capH = 0;

		auto cleanupGdi = [&]() {
			if (memDc && oldObj)
			{
				SelectObject(memDc, oldObj);
				oldObj = nullptr;
			}
			if (dib)
			{
				DeleteObject(dib);
				dib = nullptr;
				dibBits = nullptr;
			}
			if (memDc)
			{
				DeleteDC(memDc);
				memDc = nullptr;
			}
			if (screenDc)
			{
				ReleaseDC(nullptr, screenDc);
				screenDc = nullptr;
			}
			capW = 0;
			capH = 0;
		};
#endif

		while (m_h264CaptureRunning.load())
		{
			const qint64 loopStart = QDateTime::currentMSecsSinceEpoch();
			if (m_h264Server && m_h264Server->hasAuthenticatedClients())
			{
#ifdef Q_OS_WIN
				const int w = GetSystemMetrics(SM_CXSCREEN) & ~1;
				const int h = GetSystemMetrics(SM_CYSCREEN) & ~1;
				if (w >= 64 && h >= 64)
				{
					if (!screenDc || w != capW || h != capH)
					{
						cleanupGdi();
						screenDc = GetDC(nullptr);
						memDc = screenDc ? CreateCompatibleDC(screenDc) : nullptr;
						BITMAPINFO bmi{};
						bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
						bmi.bmiHeader.biWidth = w;
						bmi.bmiHeader.biHeight = -h; // top-down BGRA
						bmi.bmiHeader.biPlanes = 1;
						bmi.bmiHeader.biBitCount = 32;
						bmi.bmiHeader.biCompression = BI_RGB;
						void* bits = nullptr;
						dib = memDc ? CreateDIBSection(screenDc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
						if (dib && bits)
						{
							oldObj = SelectObject(memDc, dib);
							dibBits = static_cast<uint8_t*>(bits);
							capW = w;
							capH = h;
						}
						else
						{
							cleanupGdi();
						}
					}

					if (memDc && screenDc && dibBits &&
						BitBlt(memDc, 0, 0, capW, capH, screenDc, 0, 0, SRCCOPY | CAPTUREBLT))
					{
						const bool forceIdr = m_h264ForceKeyframe.exchange(false);
						H264EncodedPacket packet;
						bool ok = false;
						{
							QMutexLocker locker(&m_h264EncoderMutex);
							if (m_h264Encoder)
							{
								if (m_h264Encoder->width() != capW || m_h264Encoder->height() != capH)
								{
									const int bitrate = m_h264Server ? m_h264Server->currentParameters().bitrateBps : 4'000'000;
									m_h264Encoder->configure(capW, capH, m_h264TargetFps.load(), bitrate);
								}
								ok = m_h264Encoder->encodeBgra(
									dibBits, capW, capH, capW * 4,
									static_cast<uint64_t>(qMax<qint64>(0, loopStart - startMs)),
									forceIdr, packet);
							}
						}
						if (ok && m_h264CaptureRunning.load() && m_h264Server)
						{
							QMetaObject::invokeMethod(m_h264Server, [this, packet = std::move(packet), capW, capH]() {
								if (m_h264Server && m_h264CaptureRunning.load())
								{
									m_h264Server->broadcastFrame(packet, capW, capH);
								}
							}, Qt::QueuedConnection);
						}
					}
				}
#else
				Q_UNUSED(startMs)
#endif
			}

			const int targetInterval = qMax(16, 1000 / qMax(5, m_h264TargetFps.load()));
			const int elapsed = static_cast<int>(QDateTime::currentMSecsSinceEpoch() - loopStart);
			if (elapsed < targetInterval)
			{
				QThread::msleep(static_cast<unsigned long>(targetInterval - elapsed));
			}
		}

#ifdef Q_OS_WIN
		cleanupGdi();
#endif
	});
	m_h264CaptureThread->start();

	outPort = m_h264Server->serverPort();
	outToken = m_h264SessionToken;
	return true;
#endif
}



void RemoteAccessFeaturePlugin::stopH264CaptureServer()
{
	m_h264CaptureRunning.store(false);
	if (m_h264CaptureThread)
	{
		m_h264CaptureThread->wait(3000);
		delete m_h264CaptureThread;
		m_h264CaptureThread = nullptr;
	}
	if (m_h264Server)
	{
		m_h264Server->stop();
		delete m_h264Server;
		m_h264Server = nullptr;
	}
	{
		QMutexLocker locker(&m_h264EncoderMutex);
		if (m_h264Encoder)
		{
			m_h264Encoder->close();
			delete m_h264Encoder;
			m_h264Encoder = nullptr;
		}
	}
	m_h264SessionToken.clear();
}
