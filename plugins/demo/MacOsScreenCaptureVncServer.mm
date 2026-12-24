// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "MacOsScreenCaptureVncServer.h"
#include "H264Codec.h"
#include "H264StreamTransport.h"
#include "VeyonConfiguration.h"

#include <QDateTime>
#include <QUuid>
#include "CryptoCore.h"
#include "VeyonCore.h"

#include <QImage>
#include <QMetaObject>
#include <QPixmap>
#include <QTcpServer>

#include <algorithm>
#include <arpa/inet.h>
#include <cstdarg>
#include <cstring>
#include <unistd.h>

extern "C" {
#include <rfb/rfb.h>
}

#import <AppKit/AppKit.h>
#import <CoreGraphics/CoreGraphics.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>
#import <Foundation/Foundation.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>

@interface VeyonMacOsStreamDelegate : NSObject <SCStreamOutput, SCStreamDelegate>
@property (nonatomic, assign) MacOsScreenCaptureVncServer* owner;
@end

@implementation VeyonMacOsStreamDelegate

- (void)stream:(SCStream*)stream
	didOutputSampleBuffer:(CMSampleBufferRef)sampleBuffer
				   ofType:(SCStreamOutputType)type
{
	Q_UNUSED(stream)

	if (type != SCStreamOutputTypeScreen || !self.owner)
	{
		return;
	}

	if (!CMSampleBufferIsValid(sampleBuffer))
	{
		return;
	}

	CFArrayRef attachments = CMSampleBufferGetSampleAttachmentsArray(sampleBuffer, false);
	if (attachments && CFArrayGetCount(attachments) > 0)
	{
		NSDictionary* dict = (__bridge NSDictionary*)CFArrayGetValueAtIndex(attachments, 0);
		NSNumber* status = dict[SCStreamFrameInfoStatus];
		if (status && status.integerValue != SCFrameStatusComplete)
		{
			return;
		}
	}

	CVImageBufferRef pixelBuffer = CMSampleBufferGetImageBuffer(sampleBuffer);
	if (!pixelBuffer)
	{
		return;
	}

	if (CVPixelBufferLockBaseAddress(pixelBuffer, kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess)
	{
		return;
	}

	const auto* baseAddr = static_cast<const uint8_t*>(CVPixelBufferGetBaseAddress(pixelBuffer));
	const int width = static_cast<int>(CVPixelBufferGetWidth(pixelBuffer));
	const int height = static_cast<int>(CVPixelBufferGetHeight(pixelBuffer));
	const int bytesPerRow = static_cast<int>(CVPixelBufferGetBytesPerRow(pixelBuffer));

	if (baseAddr && width > 0 && height > 0 && bytesPerRow >= width * 4)
	{
		self.owner->handleCapturedFrame(baseAddr, width, height, bytesPerRow);
	}

	CVPixelBufferUnlockBaseAddress(pixelBuffer, kCVPixelBufferLock_ReadOnly);
}

- (void)stream:(SCStream*)stream didStopWithError:(NSError*)error
{
	Q_UNUSED(stream)

	if (!self.owner)
	{
		return;
	}

	QString reason;
	if (error)
	{
		reason = QString::fromNSString(error.localizedDescription);
	}
	self.owner->handleStreamStopped(reason);
}

@end

struct MacOsScreenCaptureVncServer::Impl
{
	SCStream* stream{nil};
	VeyonMacOsStreamDelegate* delegate{nil};
	dispatch_queue_t captureQueue{nullptr};
};

namespace {

void rfbLogDebugCallback(const char* format, ...)
{
	va_list args;
	va_start(args, format);
	char msg[512];
	vsnprintf(msg, sizeof(msg), format, args);
	msg[sizeof(msg) - 1] = 0;
	va_end(args);
	vDebug() << "[MacOsVncServer]" << msg;
}

void rfbLogSilentCallback(const char* /*format*/, ...)
{
}

QIcon nsImageToQIcon(NSImage* image)
{
	if (!image)
	{
		return {};
	}

	@autoreleasepool {
		const CGFloat size = 32.0;
		NSRect rect = NSMakeRect(0, 0, size, size);
		CGImageRef cgImage = [image CGImageForProposedRect:&rect context:nil hints:nil];
		if (!cgImage)
		{
			return {};
		}

		const size_t w = CGImageGetWidth(cgImage);
		const size_t h = CGImageGetHeight(cgImage);
		if (w == 0 || h == 0)
		{
			return {};
		}

		QImage qimg(static_cast<int>(w), static_cast<int>(h), QImage::Format_RGBA8888_Premultiplied);
		qimg.fill(Qt::transparent);

		CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
		const uint32_t bitmapInfo = static_cast<uint32_t>(kCGImageAlphaPremultipliedLast)
			| static_cast<uint32_t>(kCGBitmapByteOrder32Big);
		CGContextRef ctx = CGBitmapContextCreate(qimg.bits(), w, h, 8,
												 static_cast<size_t>(qimg.bytesPerLine()),
												 cs,
												 bitmapInfo);
		CGColorSpaceRelease(cs);
		if (!ctx)
		{
			return {};
		}

		CGContextDrawImage(ctx, CGRectMake(0, 0, w, h), cgImage);
		CGContextRelease(ctx);

		return QIcon(QPixmap::fromImage(qimg));
	}
}

QString displayDisplayName(CGDirectDisplayID displayId, int index)
{
	@autoreleasepool {
		for (NSScreen* screen in [NSScreen screens])
		{
			NSNumber* num = screen.deviceDescription[@"NSScreenNumber"];
			if (num && num.unsignedIntValue == displayId)
			{
				if (screen.localizedName && screen.localizedName.length > 0)
				{
					return QString::fromNSString(screen.localizedName);
				}
			}
		}
	}
	return QObject::tr("Display %1").arg(index + 1);
}

double displayBackingScaleFactor(CGDirectDisplayID displayId)
{
	@autoreleasepool {
		for (NSScreen* screen in [NSScreen screens])
		{
			NSNumber* num = screen.deviceDescription[@"NSScreenNumber"];
			if (num && num.unsignedIntValue == displayId)
			{
				const double scale = static_cast<double>(screen.backingScaleFactor);
				if (scale >= 1.0 && scale <= 4.0)
				{
					return scale;
				}
			}
		}
		if ([NSScreen mainScreen])
		{
			const double scale = static_cast<double>([NSScreen mainScreen].backingScaleFactor);
			if (scale >= 1.0 && scale <= 4.0)
			{
				return scale;
			}
		}
	}
	return 1.0;
}

QSize computeTargetSize(int rawWidth,
						int rawHeight,
						MacOsCaptureTarget::ResolutionPreset preset,
						MacOsCaptureTarget::AspectMode aspectMode)
{
	if (aspectMode == MacOsCaptureTarget::AspectMode::Fit16x9Stretch ||
		aspectMode == MacOsCaptureTarget::AspectMode::Fit16x9Centered)
	{
		switch (preset)
		{
		case MacOsCaptureTarget::ResolutionPreset::Cap720p:
			return {1280, 720};
		case MacOsCaptureTarget::ResolutionPreset::Cap1080p:
			return {1920, 1080};
		case MacOsCaptureTarget::ResolutionPreset::Cap1440p:
			return {2560, 1440};
		case MacOsCaptureTarget::ResolutionPreset::NativeLogical:
		{
			const int w = std::clamp((std::max(1920, rawWidth) + 1) & ~1, 1920, 3840);
			const int h = (static_cast<int>(w * 9.0 / 16.0) + 1) & ~1;
			return {w, h};
		}
		}
	}

	int w = std::max(64, rawWidth);
	int h = std::max(64, rawHeight);

	int maxW = 0;
	int maxH = 0;
	switch (preset)
	{
	case MacOsCaptureTarget::ResolutionPreset::Cap1080p:
		maxW = 1920;
		maxH = 1080;
		break;
	case MacOsCaptureTarget::ResolutionPreset::Cap1440p:
		maxW = 2560;
		maxH = 1440;
		break;
	case MacOsCaptureTarget::ResolutionPreset::Cap720p:
		maxW = 1280;
		maxH = 720;
		break;
	case MacOsCaptureTarget::ResolutionPreset::NativeLogical:
		maxW = 3840;
		maxH = 2160;
		break;
	}

	if (maxW > 0 && (w > maxW || h > maxH))
	{
		const double scaleW = static_cast<double>(maxW) / static_cast<double>(w);
		const double scaleH = static_cast<double>(maxH) / static_cast<double>(h);
		const double scale = std::min(scaleW, scaleH);
		w = std::max(64, static_cast<int>(w * scale));
		h = std::max(64, static_cast<int>(h * scale));
	}

	// Ensure even dimensions for Tight/JPEG encoders
	w = (w + 1) & ~1;
	h = (h + 1) & ~1;
	return {w, h};
}

int findFreeLocalhostPort()
{
	QTcpServer probe;
	if (probe.listen(QHostAddress::LocalHost, 0))
	{
		const int port = static_cast<int>(probe.serverPort());
		probe.close();
		return port;
	}
	return 0;
}

SCShareableContent* fetchShareableContentSync(QString& outError)
{
	__block SCShareableContent* capturedContent = nil;
	__block NSError* capturedError = nil;
	dispatch_semaphore_t sem = dispatch_semaphore_create(0);

	[SCShareableContent getShareableContentExcludingDesktopWindows:YES
											   onScreenWindowsOnly:YES
												 completionHandler:^(SCShareableContent* content, NSError* error) {
		capturedContent = content;
		capturedError = error;
		dispatch_semaphore_signal(sem);
	}];

	const dispatch_time_t timeout = dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(5 * NSEC_PER_SEC));
	if (dispatch_semaphore_wait(sem, timeout) != 0)
	{
		outError = QObject::tr("Timed out waiting for macOS ScreenCaptureKit permission response.");
		return nil;
	}

	if (capturedError || !capturedContent)
	{
		outError = capturedError
			? QString::fromNSString(capturedError.localizedDescription)
			: QObject::tr("Unable to query shareable macOS screens and windows.");
		return nil;
	}

	return capturedContent;
}

bool isSystemBackgroundBundle(NSString* bundleId)
{
	if (!bundleId || bundleId.length == 0)
	{
		return true;
	}
	static NSSet<NSString*>* ignored = [NSSet setWithArray:@[
		@"com.apple.dock",
		@"com.apple.WindowManager",
		@"com.apple.controlcenter",
		@"com.apple.notificationcenterui",
		@"com.apple.Spotlight",
		@"com.apple.SystemUIServer",
		@"com.apple.loginwindow",
		@"com.apple.screencaptureui",
		@"com.apple.TextInputMenuAgent",
	]];
	return [ignored containsObject:bundleId];
}

} // namespace

MacOsScreenCaptureVncServer::MacOsScreenCaptureVncServer(QObject* parent) :
	QObject(parent),
	m_impl(new Impl)
{
}

MacOsScreenCaptureVncServer::~MacOsScreenCaptureVncServer()
{
	stop();
	delete m_impl;
	m_impl = nullptr;
}

bool MacOsScreenCaptureVncServer::hasScreenCapturePermission()
{
	return CGPreflightScreenCaptureAccess();
}

bool MacOsScreenCaptureVncServer::requestScreenCapturePermission()
{
	return CGRequestScreenCaptureAccess();
}

void MacOsScreenCaptureVncServer::openScreenRecordingSettings()
{
	@autoreleasepool {
		NSURL* url = [NSURL URLWithString:@"x-apple.systempreferences:com.apple.preference.security?Privacy_ScreenCapture"];
		[[NSWorkspace sharedWorkspace] openURL:url];
	}
}

bool MacOsScreenCaptureVncServer::enumerateShareableContent(MacOsShareableContent& outContent, QString& outError)
{
	outContent = {};

	@autoreleasepool {
		SCShareableContent* content = fetchShareableContentSync(outError);
		if (!content)
		{
			return false;
		}

		const pid_t selfPid = getpid();
		const CGDirectDisplayID mainDisplayId = CGMainDisplayID();

		// Displays
		int idx = 0;
		for (SCDisplay* display in content.displays)
		{
			MacOsDisplayInfo info;
			info.displayId = display.displayID;
			info.width = static_cast<int>(display.width);
			info.height = static_cast<int>(display.height);
			info.isPrimary = (display.displayID == mainDisplayId);
			info.name = displayDisplayName(display.displayID, idx);
			outContent.displays.append(info);
			++idx;
		}

		// Cache icons by PID
		QHash<int, QIcon> appIcons;
		QHash<int, int> appWindowCounts;

		// Windows (include normal layer 0 and floating presentation windows up to layer 20)
		for (SCWindow* window in content.windows)
		{
			if (!window.isOnScreen || window.windowLayer < 0 || window.windowLayer > 20)
			{
				continue;
			}

			SCRunningApplication* app = window.owningApplication;
			if (!app || app.processID == selfPid || isSystemBackgroundBundle(app.bundleIdentifier))
			{
				continue;
			}

			const int w = static_cast<int>(window.frame.size.width);
			const int h = static_cast<int>(window.frame.size.height);
			if (w < 120 || h < 80)
			{
				continue;
			}

			const int pid = static_cast<int>(app.processID);
			if (!appIcons.contains(pid))
			{
				NSRunningApplication* running = [NSRunningApplication runningApplicationWithProcessIdentifier:app.processID];
				appIcons.insert(pid, nsImageToQIcon(running.icon));
			}

			appWindowCounts[pid] = appWindowCounts.value(pid, 0) + 1;

			QString title = window.title ? QString::fromNSString(window.title).trimmed() : QString();
			const QString appName = app.applicationName ? QString::fromNSString(app.applicationName) : QString();
			if (title.isEmpty())
			{
				title = appName;
			}
			if (title.isEmpty())
			{
				continue;
			}

			MacOsWindowInfo wInfo;
			wInfo.windowId = window.windowID;
			wInfo.title = title;
			wInfo.appName = appName;
			wInfo.pid = pid;
			wInfo.width = w;
			wInfo.height = h;
			wInfo.appIcon = appIcons.value(pid);
			outContent.windows.append(wInfo);
		}

		// Applications with at least one visible window
		for (SCRunningApplication* app in content.applications)
		{
			const int pid = static_cast<int>(app.processID);
			if (pid == selfPid || isSystemBackgroundBundle(app.bundleIdentifier))
			{
				continue;
			}

			const int count = appWindowCounts.value(pid, 0);
			if (count <= 0)
			{
				continue;
			}

			MacOsAppInfo aInfo;
			aInfo.pid = pid;
			aInfo.bundleId = app.bundleIdentifier ? QString::fromNSString(app.bundleIdentifier) : QString();
			aInfo.name = app.applicationName ? QString::fromNSString(app.applicationName) : aInfo.bundleId;
			aInfo.windowCount = count;
			aInfo.appIcon = appIcons.value(pid);
			outContent.applications.append(aInfo);
		}
	}

	return true;
}

bool MacOsScreenCaptureVncServer::start(const MacOsCaptureTarget& target,
										int& outPort,
										QByteArray& outPassword,
										QString& outError)
{
	stop();

	m_stopping = false;
	m_receivedFirstFrame = false;

	@autoreleasepool {
		SCShareableContent* content = fetchShareableContentSync(outError);
		if (!content)
		{
			return false;
		}

		if (content.displays.count == 0)
		{
			outError = tr("No displays found for macOS screen capture.");
			return false;
		}

		// Find target display (fallback to main or first display)
		SCDisplay* targetDisplay = nil;
		const uint32_t desiredDisplayId = target.displayId ? target.displayId : CGMainDisplayID();
		for (SCDisplay* d in content.displays)
		{
			if (d.displayID == desiredDisplayId)
			{
				targetDisplay = d;
				break;
			}
		}
		if (!targetDisplay)
		{
			targetDisplay = content.displays.firstObject;
		}

		SCContentFilter* filter = nil;
		const double backingScale = displayBackingScaleFactor(targetDisplay.displayID);
		int rawWidth = static_cast<int>(targetDisplay.width * backingScale);
		int rawHeight = static_cast<int>(targetDisplay.height * backingScale);

		if (target.mode == MacOsCaptureTarget::Mode::Window)
		{
			SCWindow* targetWindow = nil;
			for (SCWindow* w in content.windows)
			{
				if (w.windowID == target.windowId)
				{
					targetWindow = w;
					break;
				}
			}

			if (!targetWindow)
			{
				outError = tr("The selected window is no longer available.");
				return false;
			}

			filter = [[SCContentFilter alloc] initWithDesktopIndependentWindow:targetWindow];
			rawWidth = static_cast<int>(targetWindow.frame.size.width * backingScale);
			rawHeight = static_cast<int>(targetWindow.frame.size.height * backingScale);
		}
		else if (target.mode == MacOsCaptureTarget::Mode::Application)
		{
			SCRunningApplication* targetApp = nil;
			for (SCRunningApplication* app in content.applications)
			{
				if (static_cast<int>(app.processID) == target.appPid)
				{
					targetApp = app;
					break;
				}
			}

			if (!targetApp)
			{
				outError = tr("The selected application is no longer running.");
				return false;
			}

			filter = [[SCContentFilter alloc] initWithDisplay:targetDisplay
										includingApplications:@[targetApp]
											 exceptingWindows:@[]];
		}
		else
		{
			NSMutableArray<SCRunningApplication*>* excludedApps = [NSMutableArray array];
			if (target.excludeVeyonMaster)
			{
				const pid_t selfPid = getpid();
				for (SCRunningApplication* app in content.applications)
				{
					if (app.processID == selfPid)
					{
						[excludedApps addObject:app];
						break;
					}
				}
			}

			filter = [[SCContentFilter alloc] initWithDisplay:targetDisplay
										excludingApplications:excludedApps
											 exceptingWindows:@[]];
		}

		const QSize targetSize = computeTargetSize(rawWidth, rawHeight, target.resolutionPreset, target.aspectMode);
		const int port = findFreeLocalhostPort();
		if (port <= 0)
		{
			outError = tr("Could not allocate a local TCP port for the demo VNC server.");
			return false;
		}

		// Standard RFB VNCAuth uses up to 8 ASCII characters
		const QByteArray password = CryptoCore::generateChallenge().toHex().left(8);

		if (!initVncServer(targetSize.width(), targetSize.height(), port, password))
		{
			outError = tr("Failed to initialize internal VNC server.");
			return false;
		}

		m_running = true;
		m_vncThread = QThread::create([this]() { runVncEventLoop(); });
		m_vncThread->setObjectName(QStringLiteral("MacOsDemoVncThread"));
		m_vncThread->start();

		SCStreamConfiguration* config = [[SCStreamConfiguration alloc] init];
		config.width = static_cast<size_t>(targetSize.width());
		config.height = static_cast<size_t>(targetSize.height());
		config.pixelFormat = kCVPixelFormatType_32BGRA;
		config.showsCursor = YES;
		config.scalesToFit = YES;
		config.queueDepth = 3;
		const int fps = std::clamp(target.maxFps, 10, 30);
		config.minimumFrameInterval = CMTimeMake(1, fps);
		if (@available(macOS 14.0, *))
		{
			config.preservesAspectRatio = (target.aspectMode != MacOsCaptureTarget::AspectMode::Fit16x9Stretch);
			config.ignoreShadowsSingleWindow = YES;
		}

		m_impl->delegate = [[VeyonMacOsStreamDelegate alloc] init];
		m_impl->delegate.owner = this;
		m_impl->captureQueue = dispatch_queue_create("io.veyon.macos.screencapture", DISPATCH_QUEUE_SERIAL);
		m_impl->stream = [[SCStream alloc] initWithFilter:filter
											configuration:config
												 delegate:m_impl->delegate];

		NSError* addOutputError = nil;
		if (![m_impl->stream addStreamOutput:m_impl->delegate
										type:SCStreamOutputTypeScreen
						  sampleHandlerQueue:m_impl->captureQueue
									   error:&addOutputError])
		{
			outError = addOutputError
				? QString::fromNSString(addOutputError.localizedDescription)
				: tr("Failed to attach ScreenCaptureKit output.");
			stop();
			return false;
		}

		__block NSError* startError = nil;
		dispatch_semaphore_t startSem = dispatch_semaphore_create(0);
		[m_impl->stream startCaptureWithCompletionHandler:^(NSError* error) {
			startError = error;
			dispatch_semaphore_signal(startSem);
		}];

		const dispatch_time_t timeout = dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(5 * NSEC_PER_SEC));
		if (dispatch_semaphore_wait(startSem, timeout) != 0)
		{
			outError = tr("Timed out while starting macOS screen capture.");
			stop();
			return false;
		}

		if (startError)
		{
			outError = QString::fromNSString(startError.localizedDescription);
			stop();
			return false;
		}

		outPort = port;
		outPassword = password;

		// Optional parallel H.264 ABR broadcast server (older clients fall back to VNC automatically)
		m_h264Port = 0;
		m_h264Token.clear();
		m_h264HasClients.store(false);
		m_h264ForceKeyframe.store(true);
		m_h264StartMs = QDateTime::currentMSecsSinceEpoch();
		m_h264LastEncodeMs = 0;
		m_h264TargetFps = fps;

		if (VeyonCore::config().h264StreamingEnabled() && H264Encoder::isAvailable())
		{
			m_h264Token = QUuid::createUuid().toByteArray(QUuid::WithoutBraces);
			m_h264Encoder = new H264Encoder();
			m_h264Server = new H264StreamServer(this);
			m_h264Server->setFpsBounds(10, qMax(10, fps));

			connect(m_h264Server, &H264StreamServer::clientCountChanged, this, [this](int) {
				m_h264HasClients.store(m_h264Server && m_h264Server->hasAuthenticatedClients());
			});
			connect(m_h264Server, &H264StreamServer::keyframeRequested, this, [this]() {
				m_h264ForceKeyframe.store(true);
			});
			connect(m_h264Server, &H264StreamServer::parametersUpdated, this, [this](int bitrateBps, int targetFps) {
				m_h264TargetFps = targetFps;
				QMutexLocker encLock(&m_h264EncoderMutex);
				if (m_h264Encoder)
				{
					m_h264Encoder->updateBitrateAndFps(bitrateBps, targetFps);
				}
				QMutexLocker scrLock(&m_screenMutex);
				if (m_rfbScreen)
				{
					m_rfbScreen->deferUpdateTime = (targetFps <= 15) ? 25 : (targetFps <= 22 ? 12 : 5);
				}
			});

			const int desiredH264Port = VeyonCore::config().demoServerPort() + VeyonCore::sessionId() + 50;
			if (m_h264Server->start(m_h264Token, desiredH264Port, VeyonCore::config().vncNetworkProfile()) ||
				m_h264Server->start(m_h264Token, 0, VeyonCore::config().vncNetworkProfile()))
			{
				m_h264Port = m_h264Server->serverPort();
				const auto params = m_h264Server->currentParameters();
				m_h264TargetFps = params.targetFps;
				m_h264Encoder->configure(targetSize.width(), targetSize.height(), params.targetFps, params.bitrateBps);
			}
			else
			{
				delete m_h264Server;
				m_h264Server = nullptr;
				delete m_h264Encoder;
				m_h264Encoder = nullptr;
				m_h264Token.clear();
			}
		}

		vInfo() << "MacOsScreenCaptureVncServer started:" << targetSize << "on 127.0.0.1:" << port
				<< "fps:" << fps << "h264Port:" << m_h264Port;
		return true;
	}
}

void MacOsScreenCaptureVncServer::stop()
{
	m_stopping = true;

	@autoreleasepool {
		if (m_impl && m_impl->stream)
		{
			if (m_impl->delegate)
			{
				m_impl->delegate.owner = nullptr;
			}

			dispatch_semaphore_t stopSem = dispatch_semaphore_create(0);
			[m_impl->stream stopCaptureWithCompletionHandler:^(NSError* /*error*/) {
				dispatch_semaphore_signal(stopSem);
			}];
			dispatch_semaphore_wait(stopSem, dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(2 * NSEC_PER_SEC)));

			m_impl->stream = nil;
		}

		if (m_impl)
		{
			m_impl->delegate = nil;
			m_impl->captureQueue = nullptr;
		}
	}

	m_running = false;
	if (m_vncThread)
	{
		m_vncThread->wait(3000);
		delete m_vncThread;
		m_vncThread = nullptr;
	}

	m_h264HasClients.store(false);
	if (m_h264Server)
	{
		m_h264Server->stop();
		delete m_h264Server;
		m_h264Server = nullptr;
	}
	{
		QMutexLocker encLock(&m_h264EncoderMutex);
		if (m_h264Encoder)
		{
			m_h264Encoder->close();
			delete m_h264Encoder;
			m_h264Encoder = nullptr;
		}
	}
	m_h264Port = 0;
	m_h264Token.clear();

	cleanupVncServer();
}

bool MacOsScreenCaptureVncServer::isRunning() const
{
	return m_running.load();
}

bool MacOsScreenCaptureVncServer::initVncServer(int width, int height, int port, const QByteArray& password)
{
	if (VeyonCore::isDebugging())
	{
		rfbLog = rfbLogDebugCallback;
		rfbErr = rfbLogDebugCallback;
	}
	else
	{
		rfbLog = rfbLogSilentCallback;
		rfbErr = rfbLogSilentCallback;
	}

	const size_t fbBytes = static_cast<size_t>(width) * static_cast<size_t>(height) * 4;
	auto* fb = new char[fbBytes];
	std::memset(fb, 0, fbBytes);

	m_rfbScreen = rfbGetScreen(nullptr, nullptr, width, height, 8, 3, 4);
	if (!m_rfbScreen)
	{
		delete[] fb;
		return false;
	}

	m_fbWidth = width;
	m_fbHeight = height;

	m_vncPassword = qstrdup(password.constData());
	m_vncPasswords[0] = m_vncPassword;
	m_vncPasswords[1] = nullptr;

	m_rfbScreen->desktopName = "VeyonMacOSDemo";
	m_rfbScreen->frameBuffer = fb;
	m_rfbScreen->port = port;
	m_rfbScreen->ipv6port = 0;
	m_rfbScreen->listenInterface = htonl(INADDR_LOOPBACK);
	m_rfbScreen->listen6Interface = nullptr;

	m_rfbScreen->authPasswdData = m_vncPasswords;
	m_rfbScreen->passwordCheck = rfbCheckPasswordByList;

	// Match kCVPixelFormatType_32BGRA ([B, G, R, A] in little-endian memory) directly
	m_rfbScreen->serverFormat.redShift = 16;
	m_rfbScreen->serverFormat.greenShift = 8;
	m_rfbScreen->serverFormat.blueShift = 0;
	m_rfbScreen->serverFormat.redMax = 255;
	m_rfbScreen->serverFormat.greenMax = 255;
	m_rfbScreen->serverFormat.blueMax = 255;
	m_rfbScreen->serverFormat.trueColour = true;
	m_rfbScreen->serverFormat.bitsPerPixel = 32;
	m_rfbScreen->serverFormat.depth = 24;

	m_rfbScreen->alwaysShared = true;
	m_rfbScreen->handleEventsEagerly = true;
	m_rfbScreen->deferUpdateTime = 5;
	m_rfbScreen->cursor = nullptr;

	rfbInitServer(m_rfbScreen);

	if (m_rfbScreen->listenSock == RFB_INVALID_SOCKET)
	{
		vCritical() << "MacOsScreenCaptureVncServer: failed to listen on 127.0.0.1:" << port;
		m_h264HasClients.store(false);
	if (m_h264Server)
	{
		m_h264Server->stop();
		delete m_h264Server;
		m_h264Server = nullptr;
	}
	{
		QMutexLocker encLock(&m_h264EncoderMutex);
		if (m_h264Encoder)
		{
			m_h264Encoder->close();
			delete m_h264Encoder;
			m_h264Encoder = nullptr;
		}
	}
	m_h264Port = 0;
	m_h264Token.clear();

	cleanupVncServer();
		return false;
	}

	rfbMarkRectAsModified(m_rfbScreen, 0, 0, width, height);
	return true;
}

void MacOsScreenCaptureVncServer::cleanupVncServer()
{
	QMutexLocker locker(&m_screenMutex);

	if (m_rfbScreen)
	{
		rfbShutdownServer(m_rfbScreen, true);
		delete[] m_rfbScreen->frameBuffer;
		m_rfbScreen->frameBuffer = nullptr;
		rfbScreenCleanup(m_rfbScreen);
		m_rfbScreen = nullptr;
	}

	delete[] m_vncPassword;
	m_vncPassword = nullptr;
	m_vncPasswords[0] = nullptr;
	m_fbWidth = 0;
	m_fbHeight = 0;
}

void MacOsScreenCaptureVncServer::runVncEventLoop()
{
	while (m_running.load())
	{
		{
			QMutexLocker locker(&m_screenMutex);
			if (m_rfbScreen)
			{
				// Non-blocking poll so we never hold m_screenMutex during a select() sleep
				rfbProcessEvents(m_rfbScreen, 0);
			}
		}
		QThread::msleep(4);
	}
}

void MacOsScreenCaptureVncServer::handleCapturedFrame(const uint8_t* bgraData,
													  int width,
													  int height,
													  int bytesPerRow)
{
	if (!m_running.load() || m_stopping.load())
	{
		return;
	}

	QMutexLocker locker(&m_screenMutex);
	if (!m_rfbScreen || !m_rfbScreen->frameBuffer)
	{
		return;
	}

	const int rowBytes = width * 4;
	const bool firstFrame = !m_receivedFirstFrame.exchange(true);
	bool resized = false;

	if (width != m_fbWidth || height != m_fbHeight)
	{
		auto* newFb = new char[static_cast<size_t>(width) * static_cast<size_t>(height) * 4];
		std::memset(newFb, 0, static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
		char* oldFb = m_rfbScreen->frameBuffer;

		rfbNewFramebuffer(m_rfbScreen, newFb, width, height, 8, 3, 4);
		delete[] oldFb;

		// rfbNewFramebuffer resets serverFormat shifts to RGB; restore BGRA shifts!
		m_rfbScreen->serverFormat.redShift = 16;
		m_rfbScreen->serverFormat.greenShift = 8;
		m_rfbScreen->serverFormat.blueShift = 0;
		m_rfbScreen->serverFormat.redMax = 255;
		m_rfbScreen->serverFormat.greenMax = 255;
		m_rfbScreen->serverFormat.blueMax = 255;
		m_rfbScreen->serverFormat.trueColour = true;
		m_rfbScreen->serverFormat.bitsPerPixel = 32;
		m_rfbScreen->serverFormat.depth = 24;

		m_fbWidth = width;
		m_fbHeight = height;
		resized = true;
	}

	auto* dstBase = reinterpret_cast<uint8_t*>(m_rfbScreen->frameBuffer);

	if (firstFrame || resized)
	{
		for (int y = 0; y < height; ++y)
		{
			std::memcpy(dstBase + static_cast<size_t>(y) * rowBytes,
						bgraData + static_cast<size_t>(y) * bytesPerRow,
						static_cast<size_t>(rowBytes));
		}
		rfbMarkRectAsModified(m_rfbScreen, 0, 0, width, height);
	}
	else
	{
		// Fast row-level + horizontal-tile diffing: avoids encoding static frames and
		// computes exact dirty bounds directly in pixel-buffer coordinates.
		constexpr int TileW = 64;
		int dirtyMinX = width;
		int dirtyMinY = height;
		int dirtyMaxX = -1;
		int dirtyMaxY = -1;

		for (int y = 0; y < height; ++y)
		{
			const uint8_t* srcRow = bgraData + static_cast<size_t>(y) * bytesPerRow;
			uint8_t* dstRow = dstBase + static_cast<size_t>(y) * rowBytes;

			if (std::memcmp(dstRow, srcRow, static_cast<size_t>(rowBytes)) == 0)
			{
				continue;
			}

			if (y < dirtyMinY)
			{
				dirtyMinY = y;
			}
			dirtyMaxY = y;

			for (int x = 0; x < width; x += TileW)
			{
				const int spanPx = std::min(TileW, width - x);
				const size_t offset = static_cast<size_t>(x) * 4;
				const size_t spanBytes = static_cast<size_t>(spanPx) * 4;
				if (std::memcmp(dstRow + offset, srcRow + offset, spanBytes) != 0)
				{
					std::memcpy(dstRow + offset, srcRow + offset, spanBytes);
					if (x < dirtyMinX)
					{
						dirtyMinX = x;
					}
					if (x + spanPx > dirtyMaxX)
					{
						dirtyMaxX = x + spanPx;
					}
				}
			}
		}

		if (dirtyMaxY >= dirtyMinY && dirtyMaxX > dirtyMinX)
		{
			rfbMarkRectAsModified(m_rfbScreen, dirtyMinX, dirtyMinY, dirtyMaxX, dirtyMaxY + 1);
		}
	}

	// Release m_screenMutex before acquiring m_h264EncoderMutex to prevent AB-BA deadlock
	// with the parametersUpdated slot (which locks m_h264EncoderMutex then m_screenMutex).
	locker.unlock();

	// Optional single-encode H.264 hardware broadcast (zero cost when no H.264 clients connected)
	if (m_h264HasClients.load(std::memory_order_relaxed) && m_running.load() && !m_stopping.load())
	{
		const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
		const int minIntervalMs = qMax(16, 1000 / qMax(5, m_h264TargetFps));
		const bool forceIdr = m_h264ForceKeyframe.exchange(false);
		if (forceIdr || (nowMs - m_h264LastEncodeMs) >= minIntervalMs)
		{
			m_h264LastEncodeMs = nowMs;
			H264EncodedPacket packet;
			bool encoded = false;
			{
				QMutexLocker encLock(&m_h264EncoderMutex);
				if (m_h264Encoder)
				{
					encoded = m_h264Encoder->encodeBgra(
						bgraData,
						width,
						height,
						bytesPerRow,
						static_cast<uint64_t>(qMax<qint64>(0, nowMs - m_h264StartMs)),
						forceIdr,
						packet);
				}
			}
			if (encoded && m_h264Server)
			{
				QMetaObject::invokeMethod(m_h264Server, [this, packet = std::move(packet), width, height]() {
					if (m_h264Server && m_running.load() && !m_stopping.load())
					{
						m_h264Server->broadcastFrame(packet, width, height);
					}
				}, Qt::QueuedConnection);
			}
		}
	}
}

void MacOsScreenCaptureVncServer::handleStreamStopped(const QString& reason)
{
	if (m_stopping.load())
	{
		return;
	}

	QMetaObject::invokeMethod(this, [this, reason]() {
		if (!m_stopping.load())
		{
			Q_EMIT streamStoppedUnexpectedly(reason);
		}
	}, Qt::QueuedConnection);
}
