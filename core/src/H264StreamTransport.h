// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QByteArray>
#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QMutex>
#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <atomic>

#include "AdaptiveBitrateController.h"
#include "H264Codec.h"
#include "H264StreamProtocol.h"
#include "VeyonCore.h"
#include "VncConnectionConfiguration.h"

class VEYON_CORE_EXPORT H264StreamServer : public QObject
{
	Q_OBJECT
public:
	explicit H264StreamServer(QObject* parent = nullptr);
	~H264StreamServer() override;

	bool start(const QByteArray& sessionToken,
			   int port = 0,
			   VncConnectionConfiguration::NetworkProfile profile = VncConnectionConfiguration::NetworkProfile::Auto);
	void stop();

	bool isListening() const;
	int serverPort() const;
	int clientCount() const;
	bool hasAuthenticatedClients() const
	{
		return m_hasAuthenticatedClients.load(std::memory_order_relaxed);
	}

	void setNetworkProfile(VncConnectionConfiguration::NetworkProfile profile);
	void setFpsBounds(int minFps, int maxFps);
	AdaptiveBitrateController::Parameters currentParameters() const;

	bool consumeKeyframeRequest();
	void broadcastFrame(const H264EncodedPacket& packet, int width, int height);

Q_SIGNALS:
	void clientCountChanged(int count);
	void parametersUpdated(int bitrateBps, int targetFps);
	void keyframeRequested();

private:
	struct ClientState
	{
		QByteArray rxBuffer;
		bool authenticated{false};
		bool needsKeyframe{true};
		int rttMs{0};
		int decodedFps{0};
		int backlogBytes{0};
		QElapsedTimer connectedTimer;
		QElapsedTimer lastPingTimer;
		uint64_t lastPingSentMs{0};
	};

	void onNewConnection();
	void onClientReadyRead(QTcpSocket* socket);
	void onClientDisconnected(QTcpSocket* socket);
	void processClientBuffer(QTcpSocket* socket, ClientState& state);
	void onMaintenanceTick();
	void updateAuthenticatedFlag();

	QTcpServer m_server;
	QByteArray m_sessionToken;
	QHash<QTcpSocket*, ClientState> m_clients;
	std::atomic<bool> m_hasAuthenticatedClients{false};
	QTimer m_maintenanceTimer;

	AdaptiveBitrateController m_abr;
	bool m_keyframeRequested{true};
	int m_lastWidth{0};
	int m_lastHeight{0};
	QByteArray m_cachedKeyframe;
	uint64_t m_cachedKeyframePtsMs{0};
};

class VEYON_CORE_EXPORT H264StreamClient : public QObject
{
	Q_OBJECT
public:
	explicit H264StreamClient(QObject* parent = nullptr);
	~H264StreamClient() override;

	void connectToHost(const QString& host, int port, const QByteArray& sessionToken);
	void disconnectFromHost();
	bool isConnected() const;
	bool hasDecodedFrame() const;

	int rttMs() const { return m_rttMs; }
	int throughputKbps() const { return m_throughputKbps; }
	double decodedFps() const { return m_decodedFps; }
	int remoteBitrateBps() const { return m_remoteBitrateBps; }
	int remoteFps() const { return m_remoteFps; }

Q_SIGNALS:
	void connected();
	void frameDecoded(const QImage& frame);
	void statsUpdated(int rttMs, int throughputKbps, double decodedFps, int remoteBitrateBps);
	void disconnected();
	void errorOccurred(const QString& reason);

private:
	void onSocketConnected();
	void onReadyRead();
	void onDisconnected();
	void onError();
	void sendFeedbackTick();
	void processRxBuffer();

	QTcpSocket m_socket;
	QByteArray m_sessionToken;
	QByteArray m_rxBuffer;
	H264Decoder m_decoder;
	QTimer m_connectTimeoutTimer;
	QTimer m_feedbackTimer;
	QElapsedTimer m_sampleTimer;

	bool m_authenticated{false};
	bool m_hasFrame{false};
	bool m_needsKeyframe{true};
	int m_rttMs{0};
	qint64 m_sampleBytes{0};
	int m_sampleFrames{0};
	int m_throughputKbps{0};
	double m_decodedFps{0.0};
	int m_remoteBitrateBps{0};
	int m_remoteFps{0};
};
