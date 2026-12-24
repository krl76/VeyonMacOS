// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QByteArray>
#include <QIcon>
#include <QList>
#include <QMutex>
#include <QObject>
#include <QString>
#include <QThread>

#include <atomic>
#include <cstdint>

struct _rfbScreenInfo;
class H264Encoder;
class H264StreamServer;

struct MacOsDisplayInfo
{
	uint32_t displayId{0};
	QString name;
	int width{0};
	int height{0};
	bool isPrimary{false};
};

struct MacOsWindowInfo
{
	uint32_t windowId{0};
	QString title;
	QString appName;
	int pid{0};
	int width{0};
	int height{0};
	QIcon appIcon;
};

struct MacOsAppInfo
{
	int pid{0};
	QString bundleId;
	QString name;
	QIcon appIcon;
	int windowCount{0};
};

struct MacOsShareableContent
{
	QList<MacOsDisplayInfo> displays;
	QList<MacOsWindowInfo> windows;
	QList<MacOsAppInfo> applications;
};

struct MacOsCaptureTarget
{
	enum class Mode {
		Display,
		Window,
		Application
	};

	enum class ResolutionPreset {
		Cap1080p,
		NativeLogical,
		Cap720p,
		Cap1440p
	};

	enum class AspectMode {
		Fit16x9Stretch,
		Fit16x9Centered,
		Original
	};

	Mode mode{Mode::Display};
	uint32_t displayId{0};
	uint32_t windowId{0};
	int appPid{0};
	bool excludeVeyonMaster{true};
	ResolutionPreset resolutionPreset{ResolutionPreset::Cap1080p};
	AspectMode aspectMode{AspectMode::Fit16x9Stretch};
	int maxFps{20};
};

class MacOsScreenCaptureVncServer : public QObject
{
	Q_OBJECT
public:
	explicit MacOsScreenCaptureVncServer(QObject* parent = nullptr);
	~MacOsScreenCaptureVncServer() override;

	static bool hasScreenCapturePermission();
	static bool requestScreenCapturePermission();
	static void openScreenRecordingSettings();
	static bool enumerateShareableContent(MacOsShareableContent& outContent, QString& outError);

	bool start(const MacOsCaptureTarget& target, int& outPort, QByteArray& outPassword, QString& outError);
	void stop();
	bool isRunning() const;

	int h264Port() const { return m_h264Port; }
	QByteArray h264Token() const { return m_h264Token; }

	// Called from Objective-C++ SCStreamOutput callback on capture GCD queue
	void handleCapturedFrame(const uint8_t* bgraData, int width, int height, int bytesPerRow);
	void handleStreamStopped(const QString& reason);

Q_SIGNALS:
	void streamStoppedUnexpectedly(const QString& reason);

private:
	struct Impl;

	bool initVncServer(int width, int height, int port, const QByteArray& password);
	void cleanupVncServer();
	void runVncEventLoop();

	Impl* m_impl{nullptr};
	_rfbScreenInfo* m_rfbScreen{nullptr};
	char* m_vncPassword{nullptr};
	char* m_vncPasswords[2]{nullptr, nullptr};

	QMutex m_screenMutex;
	QThread* m_vncThread{nullptr};
	std::atomic<bool> m_running{false};
	std::atomic<bool> m_stopping{false};
	std::atomic<bool> m_receivedFirstFrame{false};

	int m_fbWidth{0};
	int m_fbHeight{0};

	H264StreamServer* m_h264Server{nullptr};
	H264Encoder* m_h264Encoder{nullptr};
	QMutex m_h264EncoderMutex;
	std::atomic<bool> m_h264HasClients{false};
	std::atomic<bool> m_h264ForceKeyframe{true};
	int m_h264Port{0};
	QByteArray m_h264Token{};
	qint64 m_h264StartMs{0};
	int m_h264TargetFps{24};
	qint64 m_h264LastEncodeMs{0};
};
