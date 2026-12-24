// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "H264StreamTransport.h"

#include <QDateTime>
#include <QHostAddress>

#include "Logger.h"

namespace {
constexpr qint64 AuthTimeoutMs = 3000;
constexpr qint64 ConnectTimeoutMs = 2000;
constexpr qint64 MaintenanceIntervalMs = 1500;
constexpr qint64 FeedbackIntervalMs = 1000;
constexpr qint64 SlowClientBacklogLimitBytes = 2 * 1024 * 1024;
}

// ============================================================================
// H264StreamServer
// ============================================================================

H264StreamServer::H264StreamServer(QObject* parent) :
	QObject(parent),
	m_server(this),
	m_maintenanceTimer(this)
{
	connect(&m_server, &QTcpServer::newConnection, this, &H264StreamServer::onNewConnection);
	m_maintenanceTimer.setInterval(MaintenanceIntervalMs);
	connect(&m_maintenanceTimer, &QTimer::timeout, this, &H264StreamServer::onMaintenanceTick);
}

H264StreamServer::~H264StreamServer()
{
	stop();
}

bool H264StreamServer::start(const QByteArray& sessionToken,
							 int port,
							 VncConnectionConfiguration::NetworkProfile profile)
{
	stop();
	m_sessionToken = sessionToken;
	m_abr.setNetworkProfile(profile);
	m_keyframeRequested = true;
	m_cachedKeyframe.clear();

	if (!m_server.listen(QHostAddress::AnyIPv4, static_cast<quint16>(qMax(0, port))))
	{
		vWarning() << "H264StreamServer: failed to listen on port" << port << m_server.errorString();
		return false;
	}

	m_maintenanceTimer.start();
	vInfo() << "H264StreamServer: listening on port" << m_server.serverPort()
			<< "hw:" << H264Encoder::isHardwareAccelerated()
			<< "initBitrate:" << (m_abr.bitrateBps() / 1000) << "kbps"
			<< "fps:" << m_abr.targetFps();
	return true;
}

void H264StreamServer::stop()
{
	m_maintenanceTimer.stop();

	const auto sockets = m_clients.keys();
	m_clients.clear();
	m_hasAuthenticatedClients.store(false, std::memory_order_relaxed);
	for (auto* socket : sockets)
	{
		socket->disconnect(this);
		socket->abort();
		socket->deleteLater();
	}

	if (m_server.isListening())
	{
		m_server.close();
	}

	m_cachedKeyframe.clear();
	m_lastWidth = 0;
	m_lastHeight = 0;
}

bool H264StreamServer::isListening() const
{
	return m_server.isListening();
}

int H264StreamServer::serverPort() const
{
	return m_server.serverPort();
}

int H264StreamServer::clientCount() const
{
	return m_clients.size();
}

void H264StreamServer::updateAuthenticatedFlag()
{
	bool any = false;
	for (auto it = m_clients.constBegin(); it != m_clients.constEnd(); ++it)
	{
		if (it.value().authenticated)
		{
			any = true;
			break;
		}
	}
	m_hasAuthenticatedClients.store(any, std::memory_order_relaxed);
}

void H264StreamServer::setNetworkProfile(VncConnectionConfiguration::NetworkProfile profile)
{
	m_abr.setNetworkProfile(profile);
	const auto params = m_abr.parameters();
	Q_EMIT parametersUpdated(params.bitrateBps, params.targetFps);
}

void H264StreamServer::setFpsBounds(int minFps, int maxFps)
{
	m_abr.setFpsBounds(minFps, maxFps);
}

AdaptiveBitrateController::Parameters H264StreamServer::currentParameters() const
{
	return m_abr.parameters();
}

bool H264StreamServer::consumeKeyframeRequest()
{
	const bool requested = m_keyframeRequested;
	m_keyframeRequested = false;
	return requested;
}

void H264StreamServer::broadcastFrame(const H264EncodedPacket& packet, int width, int height)
{
	if (packet.annexBData.isEmpty())
	{
		return;
	}

	if (packet.isKeyframe)
	{
		m_cachedKeyframe = packet.annexBData;
		m_cachedKeyframePtsMs = packet.ptsMs;
		m_lastWidth = width;
		m_lastHeight = height;
	}

	if (m_clients.isEmpty())
	{
		return;
	}

	H264StreamProtocol::Header header;
	header.type = H264StreamProtocol::MessageType::Frame;
	header.flags = packet.isKeyframe ? H264StreamProtocol::FrameFlagKeyframe : H264StreamProtocol::FrameFlagNone;
	header.timestampMs = packet.ptsMs;
	header.width = static_cast<uint32_t>(qMax(0, width));
	header.height = static_cast<uint16_t>(qBound(0, height, 65535));

	const QByteArray wirePacket = H264StreamProtocol::encodePacket(header, packet.annexBData);

	for (auto it = m_clients.begin(); it != m_clients.end(); ++it)
	{
		auto* socket = it.key();
		auto& state = it.value();
		if (!state.authenticated)
		{
			continue;
		}

		const qint64 queued = socket->bytesToWrite();
		state.backlogBytes = static_cast<int>(qMin<qint64>(queued, INT32_MAX));

		// Drop non-keyframes when a slow client falls behind, and ask for a fresh IDR
		if (queued > SlowClientBacklogLimitBytes && !packet.isKeyframe)
		{
			state.needsKeyframe = true;
			m_keyframeRequested = true;
			continue;
		}

		if (state.needsKeyframe && !packet.isKeyframe)
		{
			continue;
		}

		if (packet.isKeyframe)
		{
			state.needsKeyframe = false;
		}

		socket->write(wirePacket);
	}
}

void H264StreamServer::onNewConnection()
{
	while (QTcpSocket* socket = m_server.nextPendingConnection())
	{
		socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);

		ClientState state;
		state.connectedTimer.start();
		state.lastPingTimer.start();
		m_clients.insert(socket, state);

		connect(socket, &QTcpSocket::readyRead, this, [this, socket]() {
			onClientReadyRead(socket);
		});
		connect(socket, &QTcpSocket::disconnected, this, [this, socket]() {
			onClientDisconnected(socket);
		});
	}
}

void H264StreamServer::onClientReadyRead(QTcpSocket* socket)
{
	auto it = m_clients.find(socket);
	if (it == m_clients.end())
	{
		return;
	}

	it.value().rxBuffer.append(socket->readAll());
	if (it.value().rxBuffer.size() > static_cast<int>(H264StreamProtocol::MaxPayloadSize))
	{
		socket->abort();
		return;
	}

	processClientBuffer(socket, it.value());
}

void H264StreamServer::processClientBuffer(QTcpSocket* socket, ClientState& state)
{
	while (state.rxBuffer.size() >= static_cast<int>(H264StreamProtocol::HeaderSize))
	{
		H264StreamProtocol::Header header;
		if (!H264StreamProtocol::decodeHeader(reinterpret_cast<const uint8_t*>(state.rxBuffer.constData()), header))
		{
			socket->abort();
			return;
		}

		const int totalSize = static_cast<int>(H264StreamProtocol::HeaderSize + header.payloadSize);
		if (state.rxBuffer.size() < totalSize)
		{
			return;
		}

		const QByteArray payload = state.rxBuffer.mid(static_cast<int>(H264StreamProtocol::HeaderSize),
													  static_cast<int>(header.payloadSize));
		state.rxBuffer.remove(0, totalSize);

		if (!state.authenticated)
		{
			if (header.type != H264StreamProtocol::MessageType::AuthHello || payload != m_sessionToken)
			{
				vWarning() << "H264StreamServer: unauthorized client from" << socket->peerAddress();
				socket->abort();
				return;
			}

			state.authenticated = true;
			state.needsKeyframe = true;
			m_keyframeRequested = true;
			updateAuthenticatedFlag();

			H264StreamProtocol::Header okHeader;
			okHeader.type = H264StreamProtocol::MessageType::AuthOk;
			socket->write(H264StreamProtocol::encodePacket(okHeader));

			H264StreamProtocol::Header cfgHeader;
			cfgHeader.type = H264StreamProtocol::MessageType::Config;
			cfgHeader.width = static_cast<uint32_t>(m_lastWidth);
			cfgHeader.height = static_cast<uint16_t>(qBound(0, m_lastHeight, 65535));
			socket->write(H264StreamProtocol::encodePacket(
				cfgHeader,
				H264StreamProtocol::encodeConfig(static_cast<uint16_t>(m_abr.targetFps()),
												 static_cast<uint32_t>(m_abr.bitrateBps()))));

			// Send cached IDR immediately if available so first frame renders with minimal delay
			if (!m_cachedKeyframe.isEmpty())
			{
				H264StreamProtocol::Header idrHeader;
				idrHeader.type = H264StreamProtocol::MessageType::Frame;
				idrHeader.flags = H264StreamProtocol::FrameFlagKeyframe;
				idrHeader.timestampMs = m_cachedKeyframePtsMs;
				idrHeader.width = static_cast<uint32_t>(m_lastWidth);
				idrHeader.height = static_cast<uint16_t>(qBound(0, m_lastHeight, 65535));
				socket->write(H264StreamProtocol::encodePacket(idrHeader, m_cachedKeyframe));
				state.needsKeyframe = false;
			}

			Q_EMIT clientCountChanged(m_clients.size());
			Q_EMIT keyframeRequested();
			continue;
		}

		switch (header.type)
		{
		case H264StreamProtocol::MessageType::Feedback:
		{
			H264StreamProtocol::FeedbackPayload fb;
			if (H264StreamProtocol::decodeFeedback(payload, fb))
			{
				if (fb.rttMs > 0)
				{
					state.rttMs = static_cast<int>(fb.rttMs);
				}
				state.decodedFps = static_cast<int>(fb.decodedFps);
				if (fb.requestKeyframe)
				{
					state.needsKeyframe = true;
					m_keyframeRequested = true;
					Q_EMIT keyframeRequested();
				}
			}
			break;
		}
		case H264StreamProtocol::MessageType::Pong:
		{
			const uint64_t nowMs = static_cast<uint64_t>(QDateTime::currentMSecsSinceEpoch());
			if (header.timestampMs > 0 && nowMs >= header.timestampMs)
			{
				state.rttMs = static_cast<int>(qMin<uint64_t>(nowMs - header.timestampMs, 5000));
			}
			break;
		}
		case H264StreamProtocol::MessageType::Ping:
		{
			H264StreamProtocol::Header pong;
			pong.type = H264StreamProtocol::MessageType::Pong;
			pong.timestampMs = header.timestampMs;
			socket->write(H264StreamProtocol::encodePacket(pong));
			break;
		}
		default:
			break;
		}
	}
}

void H264StreamServer::onClientDisconnected(QTcpSocket* socket)
{
	if (m_clients.remove(socket) > 0)
	{
		updateAuthenticatedFlag();
		socket->deleteLater();
		Q_EMIT clientCountChanged(m_clients.size());
	}
}

void H264StreamServer::onMaintenanceTick()
{
	const uint64_t nowMs = static_cast<uint64_t>(QDateTime::currentMSecsSinceEpoch());
	int worstRtt = 0;
	int maxBacklog = 0;
	int minFps = 0;
	int authCount = 0;

	const auto sockets = m_clients.keys();
	for (auto* socket : sockets)
	{
		auto it = m_clients.find(socket);
		if (it == m_clients.end())
		{
			continue;
		}
		auto& state = it.value();

		if (!state.authenticated)
		{
			if (state.connectedTimer.elapsed() > AuthTimeoutMs)
			{
				socket->abort();
			}
			continue;
		}

		++authCount;
		worstRtt = qMax(worstRtt, state.rttMs);
		maxBacklog = qMax(maxBacklog, state.backlogBytes);
		if (state.decodedFps > 0)
		{
			minFps = (minFps == 0) ? state.decodedFps : qMin(minFps, state.decodedFps);
		}

		H264StreamProtocol::Header ping;
		ping.type = H264StreamProtocol::MessageType::Ping;
		ping.timestampMs = nowMs;
		socket->write(H264StreamProtocol::encodePacket(ping));
	}

	if (authCount > 0 && m_abr.updateFromFeedback(worstRtt, maxBacklog, minFps))
	{
		const auto params = m_abr.parameters();
		vInfo() << "H264StreamServer ABR:" << (params.bitrateBps / 1000) << "kbps"
				<< params.targetFps << "fps"
				<< "(worstRTT:" << worstRtt << "ms, maxBacklog:" << (maxBacklog / 1024) << "KB, clients:" << authCount << ")";

		H264StreamProtocol::Header cfgHeader;
		cfgHeader.type = H264StreamProtocol::MessageType::Config;
		cfgHeader.width = static_cast<uint32_t>(m_lastWidth);
		cfgHeader.height = static_cast<uint16_t>(qBound(0, m_lastHeight, 65535));
		const QByteArray cfgPacket = H264StreamProtocol::encodePacket(
			cfgHeader,
			H264StreamProtocol::encodeConfig(static_cast<uint16_t>(params.targetFps),
											 static_cast<uint32_t>(params.bitrateBps)));
		for (auto it = m_clients.constBegin(); it != m_clients.constEnd(); ++it)
		{
			if (it.value().authenticated)
			{
				it.key()->write(cfgPacket);
			}
		}

		Q_EMIT parametersUpdated(params.bitrateBps, params.targetFps);
	}
}

// ============================================================================
// H264StreamClient
// ============================================================================

H264StreamClient::H264StreamClient(QObject* parent) :
	QObject(parent),
	m_socket(this),
	m_connectTimeoutTimer(this),
	m_feedbackTimer(this)
{
	m_connectTimeoutTimer.setSingleShot(true);
	m_connectTimeoutTimer.setInterval(ConnectTimeoutMs);
	connect(&m_connectTimeoutTimer, &QTimer::timeout, this, [this]() {
		if (!m_authenticated)
		{
			Q_EMIT errorOccurred(QStringLiteral("H.264 stream connection timeout"));
			disconnectFromHost();
		}
	});

	m_feedbackTimer.setInterval(FeedbackIntervalMs);
	connect(&m_feedbackTimer, &QTimer::timeout, this, &H264StreamClient::sendFeedbackTick);

	connect(&m_socket, &QTcpSocket::connected, this, &H264StreamClient::onSocketConnected);
	connect(&m_socket, &QTcpSocket::readyRead, this, &H264StreamClient::onReadyRead);
	connect(&m_socket, &QTcpSocket::disconnected, this, &H264StreamClient::onDisconnected);
	connect(&m_socket, &QAbstractSocket::errorOccurred, this, &H264StreamClient::onError);
}

H264StreamClient::~H264StreamClient()
{
	disconnectFromHost();
}

void H264StreamClient::connectToHost(const QString& host, int port, const QByteArray& sessionToken)
{
	disconnectFromHost();
	if (!H264Decoder::isAvailable() || host.isEmpty() || port <= 0)
	{
		Q_EMIT errorOccurred(QStringLiteral("H.264 decoder unavailable or invalid endpoint"));
		return;
	}

	m_sessionToken = sessionToken;
	m_rxBuffer.clear();
	m_authenticated = false;
	m_hasFrame = false;
	m_needsKeyframe = true;
	m_sampleBytes = 0;
	m_sampleFrames = 0;
	m_sampleTimer.restart();
	m_decoder.reset();

	m_connectTimeoutTimer.start();
	m_socket.connectToHost(host, static_cast<quint16>(port));
}

void H264StreamClient::disconnectFromHost()
{
	m_connectTimeoutTimer.stop();
	m_feedbackTimer.stop();
	if (m_socket.state() != QAbstractSocket::UnconnectedState)
	{
		m_socket.abort();
	}
	m_authenticated = false;
	m_hasFrame = false;
	m_rxBuffer.clear();
}

bool H264StreamClient::isConnected() const
{
	return m_authenticated && m_socket.state() == QAbstractSocket::ConnectedState;
}

bool H264StreamClient::hasDecodedFrame() const
{
	return m_hasFrame;
}

void H264StreamClient::onSocketConnected()
{
	m_socket.setSocketOption(QAbstractSocket::LowDelayOption, 1);

	H264StreamProtocol::Header hello;
	hello.type = H264StreamProtocol::MessageType::AuthHello;
	m_socket.write(H264StreamProtocol::encodePacket(hello, m_sessionToken));
}

void H264StreamClient::onReadyRead()
{
	const QByteArray incoming = m_socket.readAll();
	m_sampleBytes += incoming.size();
	m_rxBuffer.append(incoming);
	if (m_rxBuffer.size() > static_cast<int>(H264StreamProtocol::MaxPayloadSize) * 2)
	{
		Q_EMIT errorOccurred(QStringLiteral("H.264 buffer overflow"));
		disconnectFromHost();
		return;
	}

	processRxBuffer();
}

void H264StreamClient::processRxBuffer()
{
	while (m_rxBuffer.size() >= static_cast<int>(H264StreamProtocol::HeaderSize))
	{
		H264StreamProtocol::Header header;
		if (!H264StreamProtocol::decodeHeader(reinterpret_cast<const uint8_t*>(m_rxBuffer.constData()), header))
		{
			Q_EMIT errorOccurred(QStringLiteral("H.264 protocol error"));
			disconnectFromHost();
			return;
		}

		const int totalSize = static_cast<int>(H264StreamProtocol::HeaderSize + header.payloadSize);
		if (m_rxBuffer.size() < totalSize)
		{
			return;
		}

		const QByteArray payload = m_rxBuffer.mid(static_cast<int>(H264StreamProtocol::HeaderSize),
												  static_cast<int>(header.payloadSize));
		m_rxBuffer.remove(0, totalSize);

		switch (header.type)
		{
		case H264StreamProtocol::MessageType::AuthOk:
			m_authenticated = true;
			m_connectTimeoutTimer.stop();
			m_sampleTimer.restart();
			m_feedbackTimer.start();
			Q_EMIT connected();
			break;

		case H264StreamProtocol::MessageType::Config:
		{
			uint16_t fps = 0;
			uint32_t bitrateBps = 0;
			if (H264StreamProtocol::decodeConfig(payload, fps, bitrateBps))
			{
				m_remoteFps = fps;
				m_remoteBitrateBps = static_cast<int>(bitrateBps);
			}
			break;
		}

		case H264StreamProtocol::MessageType::Frame:
		{
			const bool isKeyframe = (header.flags & H264StreamProtocol::FrameFlagKeyframe) != 0;
			if (m_needsKeyframe && !isKeyframe)
			{
				continue;
			}
			QImage frame;
			if (m_decoder.decodeAnnexB(reinterpret_cast<const uint8_t*>(payload.constData()),
									   static_cast<size_t>(payload.size()),
									   isKeyframe,
									   frame))
			{
				m_needsKeyframe = false;
				m_hasFrame = true;
				++m_sampleFrames;
				Q_EMIT frameDecoded(frame);
			}
			else
			{
				m_needsKeyframe = true;
			}
			break;
		}

		case H264StreamProtocol::MessageType::Ping:
		{
			H264StreamProtocol::Header pong;
			pong.type = H264StreamProtocol::MessageType::Pong;
			pong.timestampMs = header.timestampMs;
			m_socket.write(H264StreamProtocol::encodePacket(pong));
			break;
		}

		case H264StreamProtocol::MessageType::Pong:
		{
			const uint64_t nowMs = static_cast<uint64_t>(QDateTime::currentMSecsSinceEpoch());
			if (header.timestampMs > 0 && nowMs >= header.timestampMs)
			{
				const int rtt = static_cast<int>(qMin<uint64_t>(nowMs - header.timestampMs, 5000));
				m_rttMs = (m_rttMs > 0) ? ((m_rttMs * 2 + rtt) / 3) : rtt;
			}
			break;
		}

		default:
			break;
		}
	}
}

void H264StreamClient::sendFeedbackTick()
{
	if (!isConnected())
	{
		return;
	}

	const qint64 elapsedMs = qMax<qint64>(1, m_sampleTimer.elapsed());
	m_throughputKbps = static_cast<int>((m_sampleBytes * 8) / elapsedMs);
	m_decodedFps = static_cast<double>(m_sampleFrames) * 1000.0 / static_cast<double>(elapsedMs);
	m_sampleBytes = 0;
	m_sampleFrames = 0;
	m_sampleTimer.restart();

	H264StreamProtocol::Header ping;
	ping.type = H264StreamProtocol::MessageType::Ping;
	ping.timestampMs = static_cast<uint64_t>(QDateTime::currentMSecsSinceEpoch());
	m_socket.write(H264StreamProtocol::encodePacket(ping));

	H264StreamProtocol::FeedbackPayload fb;
	fb.rttMs = static_cast<uint32_t>(qMax(0, m_rttMs));
	fb.throughputKbps = static_cast<uint32_t>(qMax(0, m_throughputKbps));
	fb.decodedFps = static_cast<uint16_t>(qBound(0, qRound(m_decodedFps), 240));
	fb.requestKeyframe = m_needsKeyframe ? 1 : 0;
	fb.backlogBytes = static_cast<uint32_t>(qMax<qint64>(0, m_rxBuffer.size()));

	H264StreamProtocol::Header fbHeader;
	fbHeader.type = H264StreamProtocol::MessageType::Feedback;
	m_socket.write(H264StreamProtocol::encodePacket(fbHeader, H264StreamProtocol::encodeFeedback(fb)));

	Q_EMIT statsUpdated(m_rttMs, m_throughputKbps, m_decodedFps, m_remoteBitrateBps);
}

void H264StreamClient::onDisconnected()
{
	m_connectTimeoutTimer.stop();
	m_feedbackTimer.stop();
	const bool wasAuth = m_authenticated;
	m_authenticated = false;
	m_hasFrame = false;
	if (wasAuth)
	{
		Q_EMIT disconnected();
	}
}

void H264StreamClient::onError()
{
	m_connectTimeoutTimer.stop();
	m_feedbackTimer.stop();
	Q_EMIT errorOccurred(m_socket.errorString());
}
