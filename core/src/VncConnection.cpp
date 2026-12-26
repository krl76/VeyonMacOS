// SPDX-FileCopyrightText: 2008-2026 Tobias Junghans <tobydox@veyon.io>
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QBitmap>
#include <QHostAddress>
#include <QMutexLocker>
#include <QPixmap>
#include <QRegularExpression>
#include <QTime>

#include "PlatformNetworkFunctions.h"
#include "SocketDevice.h"
#include "VeyonConfiguration.h"
#include "VncConnection.h"
#include "VncEvents.h"

#include <cstdio>
#include <rfb/rfbclient.h>


rfbBool VncConnection::hookInitFrameBuffer(rfbClient* client)
{
	auto connection = static_cast<VncConnection*>(clientData(client, VncConnectionTag));
	if (connection && connection->m_client == client)
	{
		return connection->initFrameBuffer();
	}

	return false;
}



void VncConnection::hookUpdateFB(rfbClient* client, int x, int y, int w, int h)
{
	auto connection = static_cast<VncConnection*>(clientData(client, VncConnectionTag));
	if (connection)
	{
		if (connection->m_framebufferState != FramebufferState::Valid)
		{
			connection->m_initialFramebufferUpdateRegion += QRect(x, y, w, h);
		}

		if (connection->m_presentingCompleteUpdates)
		{
			// shown with the rest of this framebuffer update, see presentFramebufferUpdate()
			connection->m_updatedRects.append(QRect(x, y, w, h));
		}
		else
		{
			Q_EMIT connection->imageUpdated(x, y, w, h);
		}
	}
}



void VncConnection::hookFinishFrameBufferUpdate(rfbClient* client)
{
	auto connection = static_cast<VncConnection*>(clientData(client, VncConnectionTag));
	if (connection)
	{
		connection->finishFrameBufferUpdate();
	}
}



rfbBool VncConnection::hookHandleCursorPos(rfbClient* client, int x, int y)
{
	auto connection = static_cast<VncConnection*>(clientData(client, VncConnectionTag));
	if (connection)
	{
		Q_EMIT connection->cursorPosChanged(x, y);
	}

	return true;
}



void VncConnection::hookCursorShape(rfbClient* client, int xh, int yh, int w, int h, int bpp)
{
	if (bpp != 4)
	{
		vWarning() << QThread::currentThreadId() << "bytes per pixel != 4";
		return;
	}

	auto cursorShape = QImage(client->rcSource, w, h, w * 4, QImage::Format_RGB32).convertToFormat(QImage::Format_ARGB32);

	const auto* mask = client->rcMask;
	for (int y = 0; y < h; ++y)
	{
		auto* line = reinterpret_cast<QRgb*>(cursorShape.scanLine(y));
		for (int x = 0; x < w; ++x)
		{
			if (mask[y * w + x] == 0)
			{
				line[x] = qRgba(0, 0, 0, 0);
			}
		}
	}

	auto connection = static_cast<VncConnection*>(clientData(client, VncConnectionTag));
	if (connection)
	{
		Q_EMIT connection->cursorShapeUpdated(cursorShape, xh, yh);
	}
}



void VncConnection::hookCutText(rfbClient* client, const char* text, int textlen)
{
	auto connection = static_cast<VncConnection*>(clientData(client, VncConnectionTag));
	const auto cutText = QString::fromUtf8(text, textlen);

	if (connection && cutText.isEmpty() == false)
	{
		Q_EMIT connection->gotCut(cutText);
	}
}



void VncConnection::rfbClientLogDebug(const char* format, ...)
{
	va_list args;
	va_start(args, format);

	static constexpr int MaxMessageLength = 256;
	std::array<char, MaxMessageLength> message{};

	std::vsnprintf(message.data(), message.size(), format, args); // Flawfinder: ignore
	message[MaxMessageLength - 1] = 0;

	va_end(args);

	vDebug() << QThread::currentThreadId() << message.data();
}



void VncConnection::rfbClientLogNone(const char* format, ...)
{
	Q_UNUSED(format);
}



void VncConnection::framebufferCleanup(void* framebuffer)
{
	delete[] static_cast<RfbPixel*>(framebuffer);
}



VncConnection::VncConnection(QObject* parent) :
	QThread(parent),
	m_state(State::Disconnected),
	m_framebufferState(FramebufferState::Invalid),
	m_controlFlags(),
	m_client(nullptr),
	m_host(),
	m_port(-1),
	m_defaultPort(VeyonCore::config().veyonServerPort()),
	m_globalMutex(),
	m_eventQueueMutex(),
	m_updateIntervalSleeper(),
	m_framebufferUpdateInterval(0)
{
	m_networkProfile.store(VeyonCore::config().vncNetworkProfile());
	m_effectiveProfile.store(m_networkProfile.load() == VncConnectionConfiguration::NetworkProfile::Auto
								 ? VncConnectionConfiguration::NetworkProfile::LanFast
								 : m_networkProfile.load());

	if (VeyonCore::config().useCustomVncConnectionSettings())
	{
		m_threadTerminationTimeout = VeyonCore::config().vncConnectionThreadTerminationTimeout();
		m_connectTimeout = VeyonCore::config().vncConnectionConnectTimeout();
		m_readTimeout = VeyonCore::config().vncConnectionReadTimeout();
		m_connectionRetryInterval = VeyonCore::config().vncConnectionRetryInterval();
		m_messageWaitTimeout = VeyonCore::config().vncConnectionMessageWaitTimeout();
		m_fastFramebufferUpdateInterval = VeyonCore::config().vncConnectionFastFramebufferUpdateInterval();
		m_initialFramebufferUpdateTimeout = VeyonCore::config().vncConnectionInitialFramebufferUpdateTimeout();
		m_framebufferUpdateTimeout = VeyonCore::config().vncConnectionFramebufferUpdateTimeout();
		m_socketKeepaliveIdleTime = VeyonCore::config().vncConnectionSocketKeepaliveIdleTime();
		m_socketKeepaliveInterval = VeyonCore::config().vncConnectionSocketKeepaliveInterval();
		m_socketKeepaliveCount = VeyonCore::config().vncConnectionSocketKeepaliveCount();
	}
}



VncConnection::~VncConnection()
{
	if (isRunning())
	{
		vWarning() << "Waiting for VNC connection thread to finish.";
		wait(m_threadTerminationTimeout);
	}

	if (isRunning())
	{
		vWarning() << "Terminating hanging VNC connection thread!";

		terminate();
		wait();
	}
}



void VncConnection::initLogging(bool debug)
{
	if (debug)
	{
		rfbClientLog = rfbClientLogDebug;
		rfbClientErr = rfbClientLogDebug;
	}
	else
	{
		rfbClientLog = rfbClientLogNone;
		rfbClientErr = rfbClientLogNone;
	}
}



QImage VncConnection::image()
{
	QReadLocker locker(&m_imgLock);
	return m_image;
}



void VncConnection::restart()
{
	if (isRunning())
	{
		setControlFlag(ControlFlag::RestartConnection, true);
	}
	else
	{
		setControlFlag(ControlFlag::TerminateThread, false);
		start();
	}
}



void VncConnection::stop()
{
	setClientData(VncConnectionTag, nullptr);

	m_scaledFramebuffer = {};

	setControlFlag(ControlFlag::TerminateThread, true);

	m_updateIntervalSleeper.wakeAll();
}



void VncConnection::stopAndDeleteLater()
{
	if (isRunning())
	{
		setControlFlag(ControlFlag::DeleteAfterFinished, true);
		stop();
	}
	else
	{
		deleteLaterInOwnerThread();
	}
}



void VncConnection::setHost(const QString& host)
{
	QMutexLocker locker(&m_globalMutex);
	m_host = host;

	static const QRegularExpression ipv6MappedRX1{QStringLiteral("^::[fF]{4}:(\\d+.\\d+.\\d+.\\d+)$")};
	static const QRegularExpression ipv6MappedRX2{QStringLiteral("^::[fF]{4}:(\\d+.\\d+.\\d+.\\d+):(\\d+)$")};
	static const QRegularExpression ipv6MappedRX3{QStringLiteral("^\\[::[fF]{4}:(\\d+.\\d+.\\d+.\\d+)\\]:(\\d+)$")};
	static const QRegularExpression ipv6WithPortRX{QStringLiteral("^\\[([0-9a-fA-F:]+)\\]:(\\d+)$")};
	static const QRegularExpression ipv6IrregularWithPortRX{QStringLiteral("^([0-9a-fA-F:]+):(\\d{5})$"), QRegularExpression::InvertedGreedinessOption};
	static const QRegularExpression anyWithPortRX{QStringLiteral("^([^:]+):(\\d+)$")};

	QRegularExpressionMatch match;
	if (
		// if IPv6-mapped IPv4 address use plain IPv4 address as libvncclient cannot handle IPv6-mapped IPv4 addresses on Windows properly
		(match = ipv6MappedRX1.match(m_host)).hasMatch() ||
		(match = ipv6MappedRX2.match(m_host)).hasMatch() ||
		(match = ipv6MappedRX3.match(m_host)).hasMatch() ||
		// any other IPv6 address with port number
		(match = ipv6WithPortRX.match(m_host)).hasMatch() ||
		// irregular IPv6 address + port number specification where port number can be identified if > 9999
		(match = ipv6IrregularWithPortRX.match(m_host)).hasMatch() ||
		// any other notation with trailing port number
		(match = anyWithPortRX.match(m_host)).hasMatch())
	{
		const auto matchedHost = match.captured(1);
		if (matchedHost.isEmpty() == false)
		{
			m_host = matchedHost;
		}

		const auto port = match.captured(2).toInt();
		if (port > 0)
		{
			m_port = port;
		}
	}
}



void VncConnection::setPort(int port)
{
	if (port >= 0)
	{
		QMutexLocker locker(&m_globalMutex);
		m_port = port;
	}
}



void VncConnection::setQuality(VncConnectionConfiguration::Quality quality)
{
	// Quality lists its values best first
	const auto improves = quality < m_quality;

	m_quality = quality;

	if (quality == VncConnectionConfiguration::Quality::Highest &&
		m_networkProfile.load() == VncConnectionConfiguration::NetworkProfile::Auto)
	{
		m_effectiveProfile.store(VncConnectionConfiguration::NetworkProfile::LanFast);
		m_extraUpdateIntervalMs.store(0);
		setControlFlag(ControlFlag::ResetAdaptiveState, true);
	}

	// m_client belongs to the connection thread, which may free it at any time (disconnect,
	// failed reconnect): testing it here and then writing to it crashed the master/broker
	// (SIGSEGV in updateEncodingSettingsFromQuality() via setServerVersion()). The new encoding
	// settings are therefore applied by the connection thread, see applyQualityChange().
	setControlFlag(ControlFlag::UpdateQuality, true);

	// an incremental update only resends what changes, so whatever the server sent at the
	// lower quality (JPEG while monitoring) would otherwise stay on screen, in the remote
	// view, until that region changes
	if (improves && isControlFlagSet(ControlFlag::SkipFramebufferUpdates) == false)
	{
		enqueueEvent(new VncFullFramebufferUpdateRequestEvent);
	}
}



void VncConnection::setNetworkProfile(VncConnectionConfiguration::NetworkProfile profile)
{
	const auto previous = m_networkProfile.exchange(profile);
	if (previous == profile)
	{
		return;
	}

	if (profile != VncConnectionConfiguration::NetworkProfile::Auto)
	{
		m_effectiveProfile.store(profile);
		m_extraUpdateIntervalMs.store((profile == VncConnectionConfiguration::NetworkProfile::LowBandwidth) ? 30 : 0);
		setControlFlag(ControlFlag::ResetAdaptiveState, true);
	}

	vInfo() << "VncConnection" << m_host << "network profile set to" << static_cast<int>(profile);
	setControlFlag(ControlFlag::UpdateQuality, true);

	requestFullFramebufferUpdate();
}



void VncConnection::requestFullFramebufferUpdate()
{
	if (isControlFlagSet(ControlFlag::SkipFramebufferUpdates) == false)
	{
		enqueueEvent(new VncFullFramebufferUpdateRequestEvent);
	}
}



VncConnectionConfiguration::StreamStats VncConnection::streamStats() const
{
	QMutexLocker locker(&m_statsMutex);
	VncConnectionConfiguration::StreamStats stats;
	stats.effectiveProfile = m_effectiveProfile.load();
	stats.rttMs = m_lastSmoothedRttMs;
	stats.throughputKbps = m_lastThroughputKbps;
	stats.fps = m_lastFps;
	stats.compressLevel = m_activeCompressLevel;
	stats.qualityLevel = m_activeQualityLevel;
	stats.extraUpdateIntervalMs = m_extraUpdateIntervalMs.load();
	return stats;
}



void VncConnection::applyQualityChange()
{
	// connection thread only
	if (isControlFlagSet(ControlFlag::ResetAdaptiveState))
	{
		setControlFlag(ControlFlag::ResetAdaptiveState, false);
		m_consecutiveSlowSamples = 0;
		m_consecutiveFastSamples = 0;
	}
	if (m_client && isControlFlagSet(ControlFlag::UpdateQuality))
	{
		setControlFlag(ControlFlag::UpdateQuality, false);
		updateEncodingSettingsFromQuality();
		SetFormatAndEncodings(m_client);
	}
}



void VncConnection::setUseRemoteCursor(bool enabled)
{
	m_useRemoteCursor = enabled;

	if (m_client)
	{
		m_client->appData.useRemoteCursor = enabled ? TRUE : FALSE;

		enqueueEvent(new VncUpdateFormatAndEncodingsEvent);
	}
}



void VncConnection::setServerReachable()
{
	setControlFlag(ControlFlag::ServerReachable, true);
}



void VncConnection::setScaledSize(QSize s)
{
	QMutexLocker globalLock(&m_globalMutex);

	if (m_scaledSize != s)
	{
		m_scaledSize = s;
		setControlFlag(ControlFlag::ScaledFramebufferNeedsUpdate, true);
	}
}



QImage VncConnection::scaledFramebuffer()
{
	rescaleFramebuffer();
	return m_scaledFramebuffer;
}



void VncConnection::setFramebufferUpdateInterval(int interval)
{
	m_framebufferUpdateInterval = interval;

	if (state() == State::Connected)
	{
		m_updateIntervalSleeper.wakeAll();
	}
}



void VncConnection::rescaleFramebuffer()
{
	if (hasValidFramebuffer() == false || m_scaledSize.isNull())
	{
		m_scaledFramebuffer = {};
		return;
	}

	if (isControlFlagSet(ControlFlag::ScaledFramebufferNeedsUpdate) == false)
	{
		return;
	}

	QReadLocker locker(&m_imgLock);

	if (m_image.isNull() || m_image.size().isValid() == false)
	{
		return;
	}

	m_scaledFramebuffer = m_image.scaled(m_scaledSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);

	setControlFlag(ControlFlag::ScaledFramebufferNeedsUpdate, false);
}



void* VncConnection::clientData(rfbClient* client, int tag)
{
	if (client)
	{
		return rfbClientGetClientData(client, reinterpret_cast<void*>(tag));
	}

	return nullptr;
}



void VncConnection::setClientData(int tag, void* data)
{
	QMutexLocker globalLock(&m_globalMutex);

	if (m_client)
	{
		rfbClientSetClientData(m_client, reinterpret_cast<void*>(tag), data);
	}
}



void VncConnection::run()
{
	while (isControlFlagSet(ControlFlag::TerminateThread) == false)
	{
		QElapsedTimer connectionTimer;
		connectionTimer.start();

		establishConnection();
		handleConnection();
		closeConnection();

		const auto minimumConnectionTime = m_framebufferUpdateInterval > 0 ?
			int(m_framebufferUpdateInterval) :
			m_connectionRetryInterval;
		QThread::msleep(std::max<int>(0, minimumConnectionTime - connectionTimer.elapsed()));
	}

	if (isControlFlagSet(ControlFlag::DeleteAfterFinished))
	{
		deleteLaterInOwnerThread();
	}
}



void VncConnection::establishConnection()
{
	QMutex sleeperMutex;

	setState(State::Connecting);
	setControlFlag(ControlFlag::RestartConnection, false);

	m_framebufferState = FramebufferState::Invalid;

	while (isControlFlagSet(ControlFlag::TerminateThread) == false &&
		   state() != State::Connected) // try to connect as long as the server allows
	{
		m_globalMutex.lock();
		m_client = rfbGetClient(RfbBitsPerSample, RfbSamplesPerPixel, RfbBytesPerPixel);
		m_client->MallocFrameBuffer = hookInitFrameBuffer;
		m_client->canHandleNewFBSize = true;
		m_client->GotFrameBufferUpdate = hookUpdateFB;
		m_client->FinishedFrameBufferUpdate = hookFinishFrameBufferUpdate;
		m_client->HandleCursorPos = hookHandleCursorPos;
		m_client->GotCursorShape = hookCursorShape;
		m_client->GotXCutText = hookCutText;
		m_client->connectTimeout = m_connectTimeout / 1000;
		m_client->readTimeout = m_readTimeout / 1000;
		m_globalMutex.unlock();

		setClientData(VncConnectionTag, this);

		Q_EMIT connectionPrepared();

		m_globalMutex.lock();

		if (m_port < 0) // use default port?
		{
			m_client->serverPort = m_defaultPort;
		}
		else
		{
			m_client->serverPort = m_port;
		}

		free(m_client->serverHost);
		m_client->serverHost = strdup(m_host.toUtf8().constData());

		m_globalMutex.unlock();

		setControlFlag(ControlFlag::ServerReachable, false);

		const auto clientInitialized = rfbInitClient(m_client, nullptr, nullptr);
		if (clientInitialized == FALSE)
		{
			// rfbInitClient() calls rfbClientCleanup() when failed
			m_client = nullptr;
		}

		// do not continue/sleep when already requested to stop
		if (isControlFlagSet(ControlFlag::TerminateThread))
		{
			return;
		}

		if (clientInitialized)
		{
			m_fullFramebufferUpdateTimer.restart();
			m_incrementalFramebufferUpdateTimer.restart();
			m_adaptiveSampleTimer.restart();
			m_adaptiveCooldownTimer.restart();
			m_rttTimerActive = false;
			m_sampleBytesReceived.store(0);
			m_sampleFramesReceived = 0;
			m_sampleRttSumMs = 0;
			m_sampleRttCount = 0;
			m_consecutiveSlowSamples = 0;
			m_consecutiveFastSamples = 0;

			VeyonCore::platform().networkFunctions().configureSocketKeepalive(static_cast<PlatformNetworkFunctions::Socket>(m_client->sock), true,
																			  m_socketKeepaliveIdleTime, m_socketKeepaliveInterval, m_socketKeepaliveCount);

			setState(State::Connected);
		}
		else
		{
			// guess reason why connection failed
			if (isControlFlagSet(ControlFlag::ServerReachable) == false)
			{
				if (isControlFlagSet(ControlFlag::SkipHostPing))
				{
					setState(State::HostOffline);
				}
				else
				{
					const auto pingResult = VeyonCore::platform().networkFunctions().ping(m_host);
					switch (pingResult)
					{
					case PlatformNetworkFunctions::PingResult::ReplyReceived:
						setState(State::ServerNotRunning);
						break;
					case PlatformNetworkFunctions::PingResult::NameResolutionFailed:
						setState(State::HostNameResolutionFailed);
						break;
					default:
						setState(State::HostOffline);
					}
				}
			}
			else if (m_framebufferState == FramebufferState::Invalid)
			{
				setState(State::AuthenticationFailed);
			}
			else
			{
				// failed for an unknown reason
				setState(State::ConnectionFailed);
			}

			// wait a bit until next connect
			sleeperMutex.lock();
			if (m_framebufferUpdateInterval > 0)
			{
				m_updateIntervalSleeper.wait(&sleeperMutex, m_framebufferUpdateInterval);
			}
			else
			{
				// default: retry every second
				m_updateIntervalSleeper.wait(&sleeperMutex, m_connectionRetryInterval);
			}
			sleeperMutex.unlock();
		}
	}
}



void VncConnection::handleConnection()
{
	QMutex sleeperMutex;
	QElapsedTimer loopTimer;

	while (state() == State::Connected &&
		   isControlFlagSet(ControlFlag::TerminateThread) == false &&
		   isControlFlagSet(ControlFlag::RestartConnection) == false)
	{
		loopTimer.start();

		const auto waitTimeout = isControlFlagSet(ControlFlag::SkipFramebufferUpdates) ?
			m_messageWaitTimeout / 10 :
			(m_framebufferUpdateInterval > 0 ? m_messageWaitTimeout * 100 : m_messageWaitTimeout);

		const int i = WaitForMessage(m_client, waitTimeout);

		if (isControlFlagSet(ControlFlag::TerminateThread) || i < 0)
		{
			break;
		}
		else if (i)
		{
			// Measure active frame transfer+decode latency only when data actually arrives
			// (never measure screen-idle wait time after incremental requests as network RTT).
			m_rttTimer.restart();
			m_rttTimerActive = true;

			// handle all available messages
			bool handledOkay = true;
			do
			{
				handledOkay &= HandleRFBServerMessage(m_client);
			} while (handledOkay && WaitForMessage(m_client, 0));

			m_rttTimerActive = false;

			if (handledOkay == false)
			{
				break;
			}
		}
		else if (m_fullFramebufferUpdateTimer.elapsed() >= fullFramebufferUpdateTimeout())
		{
			requestFrameufferUpdate(FramebufferUpdateType::Full);
			m_fullFramebufferUpdateTimer.restart();
		}
		else if (m_incrementalFramebufferUpdateTimer.elapsed() > incrementalFramebufferUpdateTimeout())
		{
			requestFrameufferUpdate(FramebufferUpdateType::Incremental);
			m_incrementalFramebufferUpdateTimer.restart();
		}

		const auto throttlingDuration = MinimumFramebufferUpdateInterval - loopTimer.elapsed();
		if (throttlingDuration > 0)
		{
			sleeperMutex.lock();
			m_throttleSleeper.wait(&sleeperMutex, throttlingDuration);
			sleeperMutex.unlock();
		}

		const auto remainingUpdateInterval = m_framebufferUpdateInterval - loopTimer.elapsed();

		// compat with Veyon Server < 4.7
		if (remainingUpdateInterval > 0 &&
			isControlFlagSet(ControlFlag::RequiresManualUpdateRateControl) &&
			isControlFlagSet(ControlFlag::TerminateThread) == false)
		{
			sleeperMutex.lock();
			m_updateIntervalSleeper.wait(&sleeperMutex, remainingUpdateInterval);
			sleeperMutex.unlock();
		}

		applyQualityChange();

		evaluateAdaptiveProfile();

		sendEvents();

		updatePresentationMode();
	}
}



void VncConnection::closeConnection()
{
	if (m_client)
	{
		rfbClientCleanup(m_client);
		m_client = nullptr;
	}

	setState(State::Disconnected);
}



void VncConnection::setState(State state)
{
	if (m_state.exchange(state) != state)
	{
		Q_EMIT stateChanged();
	}
}



void VncConnection::setControlFlag(VncConnection::ControlFlag flag, bool on)
{
	if (on)
	{
		m_controlFlags |= static_cast<int>(flag);
	}
	else
	{
		m_controlFlags &= ~static_cast<int>(flag);
	}
}



bool VncConnection::isControlFlagSet(VncConnection::ControlFlag flag)
{
	return m_controlFlags & static_cast<int>(flag);
}



bool VncConnection::initFrameBuffer()
{
	if (m_client->format.bitsPerPixel != RfbBitsPerSample * RfbBytesPerPixel)
	{
		vCritical() << "Bits per pixel does not match" << m_client->format.bitsPerPixel;
		return false;
	}

	const auto pixelCount = static_cast<uint32_t>(m_client->width) * m_client->height;

	m_client->frameBuffer = reinterpret_cast<uint8_t*>(new RfbPixel[pixelCount]);

	memset(m_client->frameBuffer, '\0', pixelCount * RfbBytesPerPixel);

	// initialize framebuffer image which just wraps the allocated memory and ensures cleanup after last
	// image copy using the framebuffer gets destroyed
	m_framebuffer = QImage(m_client->frameBuffer, m_client->width, m_client->height, QImage::Format_RGB32,
						   framebufferCleanup, m_client->frameBuffer);
	m_updatedRects.clear();
	m_presentingCompleteUpdates = isControlFlagSet(ControlFlag::PresentCompleteUpdates);

	m_imgLock.lockForWrite();
	m_image = m_presentingCompleteUpdates ? m_framebuffer.copy() : m_framebuffer;
	m_imgLock.unlock();

	// set up pixel format according to QImage
	m_client->format.redShift = 16;
	m_client->format.greenShift = 8;
	m_client->format.blueShift = 0;
	m_client->format.redMax = 0xff;
	m_client->format.greenMax = 0xff;
	m_client->format.blueMax = 0xff;

	m_client->appData.useRemoteCursor = m_useRemoteCursor ? TRUE : FALSE;
	m_client->appData.useBGR233 = false;

	// the current quality is applied right here
	setControlFlag(ControlFlag::UpdateQuality, false);
	updateEncodingSettingsFromQuality();

	m_framebufferState = FramebufferState::Initialized;
	m_initialFramebufferUpdateRegion = {};
	m_initialFramebufferUpdateTimer.restart();

	Q_EMIT framebufferSizeChanged(m_client->width, m_client->height);

	return true;
}



void VncConnection::requestFrameufferUpdate(FramebufferUpdateType updateType)
{
	if (isControlFlagSet(ControlFlag::SkipFramebufferUpdates) == false)
	{
		switch (updateType)
		{
		case FramebufferUpdateType::Incremental:
			SendIncrementalFramebufferUpdateRequest(m_client);
			break;
		case FramebufferUpdateType::Full:
			SendFramebufferUpdateRequest(m_client, 0, 0, m_client->width, m_client->height, false);
			break;
		}
	}
}



void VncConnection::finishFrameBufferUpdate()
{
	presentFramebufferUpdate();
	updatePresentationMode();

	if (m_rttTimerActive)
	{
		const int sampleRtt = static_cast<int>(qBound(qint64{0}, m_rttTimer.elapsed(), qint64{5000}));
		m_sampleRttSumMs += sampleRtt;
		++m_sampleRttCount;
		m_rttTimerActive = false;
	}
	++m_sampleFramesReceived;

	m_incrementalFramebufferUpdateTimer.restart();
	m_fullFramebufferUpdateTimer.restart();

	if (m_framebufferState != FramebufferState::Valid)
	{
		// the first framebuffer updates may contain pseudo-encodings only (e.g. cursor shape or
		// position) or parts of the framebuffer, so it would still be black (zero-initialized) in
		// parts - only treat it as valid once it has been received completely (or after the initial
		// update timeout, for servers not sending a complete one)
		const QRegion framebufferRegion(0, 0, m_client->width, m_client->height);
		if (framebufferRegion.subtracted(m_initialFramebufferUpdateRegion).isEmpty() ||
			(m_initialFramebufferUpdateRegion.isEmpty() == false &&
			 m_initialFramebufferUpdateTimer.elapsed() > m_initialFramebufferUpdateTimeout))
		{
			m_framebufferState = FramebufferState::Valid;
			m_initialFramebufferUpdateRegion = {};
		}
	}
	setControlFlag(ControlFlag::ScaledFramebufferNeedsUpdate, true);

	Q_EMIT framebufferUpdateComplete();
}



void VncConnection::presentFramebufferUpdate()
{
	if (m_updatedRects.isEmpty())
	{
		return;
	}

	const auto bounds = m_framebuffer.rect();
	const auto* source = m_framebuffer.constBits();
	const auto sourceStride = m_framebuffer.bytesPerLine();

	m_imgLock.lockForWrite();

	// a reader still holding the previous image keeps it intact: bits() detaches from it
	auto* target = m_image.bits();
	const auto targetStride = m_image.bytesPerLine();

	for (const auto& updatedRect : std::as_const(m_updatedRects))
	{
		const auto rect = updatedRect.intersected(bounds);
		const auto rowBytes = static_cast<size_t>(rect.width()) * RfbBytesPerPixel;
		for (int y = rect.top(); y <= rect.bottom(); ++y)
		{
			memcpy(target + y * targetStride + rect.left() * RfbBytesPerPixel,
				   source + y * sourceStride + rect.left() * RfbBytesPerPixel, rowBytes);
		}
	}

	m_imgLock.unlock();

	for (const auto& rect : std::as_const(m_updatedRects))
	{
		Q_EMIT imageUpdated(rect.x(), rect.y(), rect.width(), rect.height());
	}

	m_updatedRects.clear();
}



void VncConnection::updatePresentationMode()
{
	const auto requested = isControlFlagSet(ControlFlag::PresentCompleteUpdates);
	if (requested == m_presentingCompleteUpdates || m_framebuffer.isNull())
	{
		return;
	}

	m_presentingCompleteUpdates = requested;

	// called between framebuffer updates only, so the buffer holds a complete one
	m_imgLock.lockForWrite();
	m_image = requested ? m_framebuffer.copy() : m_framebuffer;
	m_imgLock.unlock();
}



int VncConnection::fullFramebufferUpdateTimeout() const
{
	return m_framebufferState == FramebufferState::Valid ?
		m_framebufferUpdateTimeout :
		std::max(int(m_framebufferUpdateInterval), m_initialFramebufferUpdateTimeout);
}



int VncConnection::incrementalFramebufferUpdateTimeout() const
{
	const int baseInterval = m_framebufferState == FramebufferState::Valid ?
		int(m_framebufferUpdateInterval) :
		std::min(int(m_framebufferUpdateInterval), m_initialFramebufferUpdateTimeout);
	return std::max(MinimumFramebufferUpdateInterval, baseInterval + m_extraUpdateIntervalMs.load());
}



void VncConnection::updateEncodingSettingsFromQuality()
{
	auto profile = m_networkProfile.load();
	if (profile == VncConnectionConfiguration::NetworkProfile::Auto)
	{
		profile = m_effectiveProfile.load();
	}

	const bool isHighest = (m_quality == VncConnectionConfiguration::Quality::Highest);
	const bool isMonitoringLow = (m_quality == VncConnectionConfiguration::Quality::Low ||
								  m_quality == VncConnectionConfiguration::Quality::Lowest);

	int qualityLevel = 5;
	switch (m_quality)
	{
	case VncConnectionConfiguration::Quality::Highest: qualityLevel = 9; break;
	case VncConnectionConfiguration::Quality::High: qualityLevel = 7; break;
	case VncConnectionConfiguration::Quality::Medium: qualityLevel = 5; break;
	case VncConnectionConfiguration::Quality::Low: qualityLevel = 3; break;
	case VncConnectionConfiguration::Quality::Lowest: qualityLevel = 0; break;
	}

	int compressLevel = 1;
	bool enableJPEG = !isHighest;
	const char* encodings = "tight copyrect hextile zrle ultra";

	switch (profile)
	{
	case VncConnectionConfiguration::NetworkProfile::LanFast:
		if (isHighest)
		{
			// Preserve upstream ZRLE-first lossless order for crisp text & zero chroma artifacts
			encodings = "zrle ultra copyrect hextile zlib corre rre raw";
			compressLevel = 1;
			enableJPEG = false;
			qualityLevel = 9;
		}
		else
		{
			encodings = "tight copyrect zrle ultra";
			compressLevel = 1;
			enableJPEG = true;
			qualityLevel = qMin(9, qualityLevel + 1);
		}
		m_extraUpdateIntervalMs.store(0);
		break;

	case VncConnectionConfiguration::NetworkProfile::Balanced:
		if (isHighest)
		{
			// Keep active Remote Access 100% lossless so static white/yellow areas never show JPEG blocks
			encodings = "zrle ultra copyrect hextile zlib";
			compressLevel = 3;
			enableJPEG = false;
			qualityLevel = 9;
		}
		else
		{
			encodings = "tight zywrle zrle ultra";
			compressLevel = isMonitoringLow ? 5 : 3;
			enableJPEG = true;
			qualityLevel = qBound(1, qualityLevel, 7);
		}
		m_extraUpdateIntervalMs.store(0);
		break;

	case VncConnectionConfiguration::NetworkProfile::LowBandwidth:
		encodings = "tight zrle";
		compressLevel = isHighest ? 4 : 7;
		enableJPEG = true;
		qualityLevel = isHighest ? 8 : qBound(0, qualityLevel, 4);
		m_extraUpdateIntervalMs.store(isMonitoringLow ? 100 : 30);
		break;

	case VncConnectionConfiguration::NetworkProfile::Auto:
		break;
	}

	m_client->appData.encodingsString = encodings;
	m_client->appData.compressLevel = compressLevel;
	m_client->appData.qualityLevel = qualityLevel;
	m_client->appData.enableJPEG = enableJPEG;

	QMutexLocker locker(&m_statsMutex);
	m_activeCompressLevel = compressLevel;
	m_activeQualityLevel = qualityLevel;
}



void VncConnection::recordBytesReceived(qint64 bytes)
{
	if (bytes > 0)
	{
		m_sampleBytesReceived.fetch_add(bytes, std::memory_order_relaxed);
	}
}



void VncConnection::evaluateAdaptiveProfile()
{
	if (m_client == nullptr ||
		m_framebufferState != FramebufferState::Valid ||
		isControlFlagSet(ControlFlag::SkipFramebufferUpdates))
	{
		return;
	}

	const qint64 elapsedMs = m_adaptiveSampleTimer.elapsed();
	if (elapsedMs < AdaptiveSampleWindowMs)
	{
		return;
	}

	const qint64 bytes = m_sampleBytesReceived.exchange(0, std::memory_order_relaxed);
	const int frames = m_sampleFramesReceived;
	const int avgRtt = m_sampleRttCount > 0 ? (m_sampleRttSumMs / m_sampleRttCount) : m_lastSmoothedRttMs;
	m_sampleFramesReceived = 0;
	m_sampleRttSumMs = 0;
	m_sampleRttCount = 0;
	m_adaptiveSampleTimer.restart();

	const int throughputKbps = elapsedMs > 0 ? static_cast<int>((bytes * 8) / elapsedMs) : 0;
	const double fps = elapsedMs > 0 ? (static_cast<double>(frames) * 1000.0 / static_cast<double>(elapsedMs)) : 0.0;
	const int smoothedRtt = m_lastSmoothedRttMs > 0 ? ((m_lastSmoothedRttMs * 2 + avgRtt) / 3) : avgRtt;

	{
		QMutexLocker locker(&m_statsMutex);
		m_lastSmoothedRttMs = smoothedRtt;
		m_lastThroughputKbps = throughputKbps;
		m_lastFps = fps;
	}

	Q_EMIT streamStatsUpdated(streamStats());

	if (m_networkProfile.load() != VncConnectionConfiguration::NetworkProfile::Auto)
	{
		return;
	}

	const auto current = m_effectiveProfile.load();
	m_eventQueueMutex.lock();
	const int queueDepth = m_eventQueue.size();
	m_eventQueueMutex.unlock();

	// Only evaluate downgrades/upgrades when there is actual frame/update activity
	if (frames == 0 && bytes == 0 && queueDepth == 0)
	{
		return;
	}

	using Profile = VncConnectionConfiguration::NetworkProfile;
	Profile target = current;

	const bool isHighest = (m_quality == VncConnectionConfiguration::Quality::Highest);
	const bool isSlowForLan = (smoothedRtt > 50) || (queueDepth >= 12);
	const bool isVerySlow = !isHighest && ((smoothedRtt > 120) || (queueDepth >= 24));
	const bool isFastForUpgrade = (smoothedRtt < 20) && (queueDepth < 4);
	const bool isOkForBalanced = (smoothedRtt < 55) && (queueDepth < 8);

	if (current == Profile::LanFast)
	{
		if (isVerySlow || isSlowForLan)
		{
			++m_consecutiveSlowSamples;
			m_consecutiveFastSamples = 0;
			if (m_consecutiveSlowSamples >= AdaptiveDowngradeThreshold)
			{
				target = isVerySlow ? Profile::LowBandwidth : Profile::Balanced;
			}
		}
		else
		{
			m_consecutiveSlowSamples = 0;
		}
	}
	else if (current == Profile::Balanced)
	{
		if (isVerySlow)
		{
			++m_consecutiveSlowSamples;
			m_consecutiveFastSamples = 0;
			if (m_consecutiveSlowSamples >= AdaptiveDowngradeThreshold)
			{
				target = Profile::LowBandwidth;
			}
		}
		else if (isFastForUpgrade)
		{
			++m_consecutiveFastSamples;
			m_consecutiveSlowSamples = 0;
			if (m_consecutiveFastSamples >= AdaptiveUpgradeThreshold)
			{
				target = Profile::LanFast;
			}
		}
		else
		{
			m_consecutiveSlowSamples = 0;
			m_consecutiveFastSamples = 0;
		}
	}
	else if (current == Profile::LowBandwidth)
	{
		if (isOkForBalanced)
		{
			++m_consecutiveFastSamples;
			m_consecutiveSlowSamples = 0;
			if (m_consecutiveFastSamples >= AdaptiveUpgradeThreshold)
			{
				target = Profile::Balanced;
			}
		}
		else
		{
			m_consecutiveFastSamples = 0;
		}
	}

	if (target != current && m_adaptiveCooldownTimer.elapsed() >= AdaptiveReconfigureCooldownMs)
	{
		const bool improved = static_cast<int>(target) < static_cast<int>(current);
		m_effectiveProfile.store(target);
		m_consecutiveSlowSamples = 0;
		m_consecutiveFastSamples = 0;
		m_adaptiveCooldownTimer.restart();
		updateEncodingSettingsFromQuality();
		SetFormatAndEncodings(m_client);

		if (improved)
		{
			requestFrameufferUpdate(FramebufferUpdateType::Full);
		}

		vInfo() << "VncConnection" << m_host << "adaptive profile:"
				<< static_cast<int>(current) << "->" << static_cast<int>(target)
				<< "rtt:" << smoothedRtt << "ms"
				<< "kbps:" << throughputKbps
				<< "fps:" << fps
				<< "compress:" << m_activeCompressLevel
				<< "jpegQ:" << m_activeQualityLevel;

		Q_EMIT streamStatsUpdated(streamStats());
	}
}



void VncConnection::sendEvents()
{
	m_eventQueueMutex.lock();

	while (m_eventQueue.isEmpty() == false)
	{
		auto event = m_eventQueue.dequeue();

		// unlock the queue mutex during the runtime of ClientEvent::fire()
		m_eventQueueMutex.unlock();

		if (isControlFlagSet(ControlFlag::TerminateThread) == false)
		{
			event->fire(m_client);
		}

		delete event;

		// and lock it again
		m_eventQueueMutex.lock();
	}

	m_eventQueueMutex.unlock();
}



void VncConnection::deleteLaterInOwnerThread()
{
	// delete the connection in the thread it has been created in (e.g. the main thread in Veyon Master or
	// the worker thread of the WebAPI controller) - the main thread is not guaranteed to run an event loop
	// (e.g. it is blocked in StartServiceCtrlDispatcher() in veyon-service on Windows) so posting deletion
	// to it would leak the connection including its framebuffer
	deleteLater();
}



void VncConnection::enqueueEvent(VncEvent* event)
{
	if (state() != State::Connected)
	{
		return;
	}

	m_eventQueueMutex.lock();
	m_eventQueue.enqueue(event);
	m_eventQueueMutex.unlock();

	m_updateIntervalSleeper.wakeAll();
}



bool VncConnection::isEventQueueEmpty()
{
	QMutexLocker lock(&m_eventQueueMutex);
	return m_eventQueue.isEmpty();
}



void VncConnection::mouseEvent(int x, int y, int buttonMask)
{
	enqueueEvent(new VncPointerEvent(x, y, buttonMask));
}



void VncConnection::keyEvent(KeyCode key, bool pressed)
{
	enqueueEvent(new VncKeyEvent(key, pressed));
}



void VncConnection::clientCut(const QString& text)
{
	enqueueEvent(new VncClientCutEvent(text));
}



qint64 VncConnection::libvncClientDispatcher(char* buffer, const qint64 bytes,
											 SocketDevice::SocketOperation operation, void* user)
{
	auto client = static_cast<rfbClient*>(user);
	switch (operation)
	{
	case SocketDevice::SocketOpRead:
		if (ReadFromRFBServer(client, buffer, static_cast<unsigned int>(bytes)))
		{
			if (auto* connection = static_cast<VncConnection*>(clientData(client, VncConnectionTag)))
			{
				connection->recordBytesReceived(bytes);
			}
			return bytes;
		}
		return 0;

	case SocketDevice::SocketOpWrite:
		return WriteToRFBServer(client, buffer, static_cast<unsigned int>(bytes)) ? bytes : 0;
	}

	return 0;
}
