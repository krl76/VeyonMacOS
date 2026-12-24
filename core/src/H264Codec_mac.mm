// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "H264Codec.h"

#ifdef Q_OS_MACOS

#include <CoreFoundation/CoreFoundation.h>
#include <CoreMedia/CoreMedia.h>
#include <CoreVideo/CoreVideo.h>
#include <VideoToolbox/VideoToolbox.h>

#include <QMutex>
#include <QMutexLocker>

#include <cstring>
#include <vector>

#include "Logger.h"

namespace {
constexpr uint8_t AnnexBStartCode[4] = {0x00, 0x00, 0x00, 0x01};

void appendAnnexB(QByteArray& dst, const uint8_t* nalu, size_t naluSize)
{
	if (!nalu || naluSize == 0)
	{
		return;
	}
	dst.append(reinterpret_cast<const char*>(AnnexBStartCode), 4);
	dst.append(reinterpret_cast<const char*>(nalu), static_cast<int>(naluSize));
}

void setIntProperty(VTSessionRef session, CFStringRef key, int value)
{
	CFNumberRef num = CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &value);
	if (num)
	{
		VTSessionSetProperty(session, key, num);
		CFRelease(num);
	}
}

void setBoolProperty(VTSessionRef session, CFStringRef key, bool value)
{
	VTSessionSetProperty(session, key, value ? kCFBooleanTrue : kCFBooleanFalse);
}

void setDataRateLimits(VTCompressionSessionRef session, int bitrateBps)
{
	const int bytesPerSec = qMax(62'500, bitrateBps / 6); // small burst allowance
	const double windowSec = 1.0;
	CFNumberRef bytesNum = CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &bytesPerSec);
	CFNumberRef secNum = CFNumberCreate(kCFAllocatorDefault, kCFNumberDoubleType, &windowSec);
	if (bytesNum && secNum)
	{
		const void* values[2] = {bytesNum, secNum};
		CFArrayRef arr = CFArrayCreate(kCFAllocatorDefault, values, 2, &kCFTypeArrayCallBacks);
		if (arr)
		{
			VTSessionSetProperty(session, kVTCompressionPropertyKey_DataRateLimits, arr);
			CFRelease(arr);
		}
	}
	if (bytesNum)
	{
		CFRelease(bytesNum);
	}
	if (secNum)
	{
		CFRelease(secNum);
	}
}

struct NaluSlice
{
	const uint8_t* data{nullptr};
	size_t size{0};
};

std::vector<NaluSlice> splitAnnexB(const uint8_t* data, size_t size)
{
	std::vector<NaluSlice> result;
	if (!data || size < 4)
	{
		return result;
	}

	auto findStartCode = [&](size_t from, size_t& outLen) -> size_t {
		for (size_t i = from; i + 3 <= size; ++i)
		{
			if (data[i] == 0x00 && data[i + 1] == 0x00)
			{
				if (data[i + 2] == 0x01)
				{
					outLen = 3;
					return i;
				}
				if (i + 4 <= size && data[i + 2] == 0x00 && data[i + 3] == 0x01)
				{
					outLen = 4;
					return i;
				}
			}
		}
		outLen = 0;
		return size;
	};

	size_t scLen = 0;
	size_t pos = findStartCode(0, scLen);
	while (pos < size)
	{
		const size_t naluStart = pos + scLen;
		size_t nextScLen = 0;
		const size_t nextPos = findStartCode(naluStart, nextScLen);
		if (nextPos > naluStart)
		{
			result.push_back({data + naluStart, nextPos - naluStart});
		}
		pos = nextPos;
		scLen = nextScLen;
	}

	return result;
}
}

// ============================================================================
// H264Encoder (Apple VideoToolbox)
// ============================================================================

struct H264Encoder::Impl
{
	VTCompressionSessionRef session{nullptr};
	QMutex callbackMutex;
	H264EncodedPacket lastPacket;
	bool gotPacket{false};
	int width{0};
	int height{0};
	int fps{24};
	int bitrateBps{4'000'000};
	uint64_t frameIndex{0};

	static void outputCallback(void* outputCallbackRefCon,
							   void* /*sourceFrameRefCon*/,
							   OSStatus status,
							   VTEncodeInfoFlags /*infoFlags*/,
							   CMSampleBufferRef sampleBuffer)
	{
		if (status != noErr || !sampleBuffer || !CMSampleBufferDataIsReady(sampleBuffer))
		{
			return;
		}

		auto* self = static_cast<Impl*>(outputCallbackRefCon);
		if (!self)
		{
			return;
		}

		bool isKeyframe = false;
		CFArrayRef attachments = CMSampleBufferGetSampleAttachmentsArray(sampleBuffer, false);
		if (attachments && CFArrayGetCount(attachments) > 0)
		{
			auto dict = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(attachments, 0));
			isKeyframe = !CFDictionaryContainsKey(dict, kCMSampleAttachmentKey_NotSync);
		}
		else
		{
			isKeyframe = true;
		}

		QByteArray annexB;

		// Prepend SPS/PPS before every IDR so late joiners and recovering clients can decode immediately
		if (isKeyframe)
		{
			CMFormatDescriptionRef format = CMSampleBufferGetFormatDescription(sampleBuffer);
			if (format)
			{
				size_t paramCount = 0;
				if (CMVideoFormatDescriptionGetH264ParameterSetAtIndex(format, 0, nullptr, nullptr, &paramCount, nullptr) == noErr)
				{
					for (size_t i = 0; i < paramCount; ++i)
					{
						const uint8_t* paramData = nullptr;
						size_t paramSize = 0;
						if (CMVideoFormatDescriptionGetH264ParameterSetAtIndex(format, i, &paramData, &paramSize, nullptr, nullptr) == noErr)
						{
							appendAnnexB(annexB, paramData, paramSize);
						}
					}
				}
			}
		}

		CMBlockBufferRef blockBuffer = CMSampleBufferGetDataBuffer(sampleBuffer);
		if (!blockBuffer)
		{
			return;
		}

		size_t totalLength = 0;
		char* dataPtr = nullptr;
		if (CMBlockBufferGetDataPointer(blockBuffer, 0, nullptr, &totalLength, &dataPtr) != noErr || !dataPtr)
		{
			return;
		}

		size_t offset = 0;
		constexpr size_t avccLenSize = 4;
		while (offset + avccLenSize <= totalLength)
		{
			uint32_t naluLenBE = 0;
			std::memcpy(&naluLenBE, dataPtr + offset, avccLenSize);
			const uint32_t naluLen = CFSwapInt32BigToHost(naluLenBE);
			offset += avccLenSize;
			if (naluLen == 0 || offset + naluLen > totalLength)
			{
				break;
			}
			appendAnnexB(annexB, reinterpret_cast<const uint8_t*>(dataPtr + offset), naluLen);
			offset += naluLen;
		}

		if (annexB.isEmpty())
		{
			return;
		}

		const CMTime pts = CMSampleBufferGetPresentationTimeStamp(sampleBuffer);
		const uint64_t ptsMs = CMTIME_IS_VALID(pts)
			? static_cast<uint64_t>(qMax(0.0, CMTimeGetSeconds(pts) * 1000.0))
			: 0;

		QMutexLocker locker(&self->callbackMutex);
		self->lastPacket.annexBData = std::move(annexB);
		self->lastPacket.isKeyframe = isKeyframe;
		self->lastPacket.ptsMs = ptsMs;
		self->gotPacket = true;
	}
};

H264Encoder::H264Encoder() :
	m_impl(new Impl)
{
}

H264Encoder::~H264Encoder()
{
	close();
	delete m_impl;
	m_impl = nullptr;
}

bool H264Encoder::isAvailable()
{
	return true;
}

bool H264Encoder::isHardwareAccelerated()
{
	return true;
}

bool H264Encoder::configure(int width, int height, int fps, int bitrateBps)
{
	close();

	const int alignedW = width & ~1;
	const int alignedH = height & ~1;
	if (alignedW < 64 || alignedH < 64)
	{
		return false;
	}

	NSDictionary* spec = @{
		(__bridge NSString*)kVTVideoEncoderSpecification_EnableHardwareAcceleratedVideoEncoder: @YES
	};

	OSStatus status = VTCompressionSessionCreate(
		kCFAllocatorDefault,
		alignedW,
		alignedH,
		kCMVideoCodecType_H264,
		(__bridge CFDictionaryRef)spec,
		nullptr,
		kCFAllocatorDefault,
		&Impl::outputCallback,
		m_impl,
		&m_impl->session);

	if (status != noErr || !m_impl->session)
	{
		vWarning() << "H264Encoder: VTCompressionSessionCreate failed:" << static_cast<int>(status);
		m_impl->session = nullptr;
		return false;
	}

	const int clampedFps = qBound(5, fps, 60);
	const int clampedBitrate = qBound(500'000, bitrateBps, 20'000'000);

	setBoolProperty(m_impl->session, kVTCompressionPropertyKey_RealTime, true);
	setBoolProperty(m_impl->session, kVTCompressionPropertyKey_AllowFrameReordering, false);
	VTSessionSetProperty(m_impl->session, kVTCompressionPropertyKey_ProfileLevel, kVTProfileLevel_H264_Main_AutoLevel);
	setIntProperty(m_impl->session, kVTCompressionPropertyKey_ExpectedFrameRate, clampedFps);
	setIntProperty(m_impl->session, kVTCompressionPropertyKey_MaxKeyFrameInterval, clampedFps * 2);
	setIntProperty(m_impl->session, kVTCompressionPropertyKey_MaxKeyFrameIntervalDuration, 2);
	setIntProperty(m_impl->session, kVTCompressionPropertyKey_AverageBitRate, clampedBitrate);
	setDataRateLimits(m_impl->session, clampedBitrate);

	status = VTCompressionSessionPrepareToEncodeFrames(m_impl->session);
	if (status != noErr)
	{
		vWarning() << "H264Encoder: VTCompressionSessionPrepareToEncodeFrames failed:" << static_cast<int>(status);
		close();
		return false;
	}

	m_width = alignedW;
	m_height = alignedH;
	m_impl->width = alignedW;
	m_impl->height = alignedH;
	m_impl->fps = clampedFps;
	m_impl->bitrateBps = clampedBitrate;
	m_impl->frameIndex = 0;

	vInfo() << "H264Encoder (VideoToolbox) configured:" << alignedW << "x" << alignedH
			<< clampedFps << "fps" << (clampedBitrate / 1000) << "kbps";
	return true;
}

void H264Encoder::updateBitrateAndFps(int bitrateBps, int fps)
{
	if (!m_impl->session)
	{
		return;
	}
	const int clampedFps = qBound(5, fps, 60);
	const int clampedBitrate = qBound(500'000, bitrateBps, 20'000'000);
	m_impl->fps = clampedFps;
	m_impl->bitrateBps = clampedBitrate;

	setIntProperty(m_impl->session, kVTCompressionPropertyKey_AverageBitRate, clampedBitrate);
	setDataRateLimits(m_impl->session, clampedBitrate);
	setIntProperty(m_impl->session, kVTCompressionPropertyKey_ExpectedFrameRate, clampedFps);
	setIntProperty(m_impl->session, kVTCompressionPropertyKey_MaxKeyFrameInterval, clampedFps * 2);
}

bool H264Encoder::encodeBgra(const uint8_t* bgraData,
							 int width,
							 int height,
							 int bytesPerRow,
							 uint64_t ptsMs,
							 bool forceKeyframe,
							 H264EncodedPacket& outPacket)
{
	if (!bgraData || width < 64 || height < 64)
	{
		return false;
	}

	const int alignedW = width & ~1;
	const int alignedH = height & ~1;
	if (!m_impl->session || m_width != alignedW || m_height != alignedH)
	{
		if (!configure(alignedW, alignedH, m_impl->fps, m_impl->bitrateBps))
		{
			return false;
		}
	}

	CVPixelBufferRef pixelBuffer = nullptr;
	NSDictionary* attrs = @{
		(__bridge NSString*)kCVPixelBufferCGImageCompatibilityKey: @YES,
		(__bridge NSString*)kCVPixelBufferCGBitmapContextCompatibilityKey: @YES
	};
	const CVReturn cvRet = CVPixelBufferCreate(
		kCFAllocatorDefault,
		static_cast<size_t>(alignedW),
		static_cast<size_t>(alignedH),
		kCVPixelFormatType_32BGRA,
		(__bridge CFDictionaryRef)attrs,
		&pixelBuffer);
	if (cvRet != kCVReturnSuccess || !pixelBuffer)
	{
		return false;
	}

	CVPixelBufferLockBaseAddress(pixelBuffer, 0);
	auto* dst = static_cast<uint8_t*>(CVPixelBufferGetBaseAddress(pixelBuffer));
	const size_t dstStride = CVPixelBufferGetBytesPerRow(pixelBuffer);
	const size_t copyBytes = static_cast<size_t>(alignedW) * 4;
	for (int y = 0; y < alignedH; ++y)
	{
		std::memcpy(dst + static_cast<size_t>(y) * dstStride,
					bgraData + static_cast<size_t>(y) * static_cast<size_t>(bytesPerRow),
					copyBytes);
	}
	CVPixelBufferUnlockBaseAddress(pixelBuffer, 0);

	{
		QMutexLocker locker(&m_impl->callbackMutex);
		m_impl->gotPacket = false;
		m_impl->lastPacket = {};
	}

	NSDictionary* frameProps = forceKeyframe
		? @{(__bridge NSString*)kVTEncodeFrameOptionKey_ForceKeyFrame: @YES}
		: nil;
	const CMTime pts = CMTimeMake(static_cast<int64_t>(ptsMs), 1000);
	const CMTime dur = CMTimeMake(1, qMax(1, m_impl->fps));

	const OSStatus encStatus = VTCompressionSessionEncodeFrame(
		m_impl->session,
		pixelBuffer,
		pts,
		dur,
		(__bridge CFDictionaryRef)frameProps,
		nullptr,
		nullptr);
	CVPixelBufferRelease(pixelBuffer);

	if (encStatus != noErr)
	{
		return false;
	}

	VTCompressionSessionCompleteFrames(m_impl->session, kCMTimeInvalid);
	++m_impl->frameIndex;

	QMutexLocker locker(&m_impl->callbackMutex);
	if (!m_impl->gotPacket)
	{
		return false;
	}
	outPacket = std::move(m_impl->lastPacket);
	m_impl->gotPacket = false;
	return true;
}

void H264Encoder::close()
{
	if (m_impl && m_impl->session)
	{
		VTCompressionSessionInvalidate(m_impl->session);
		CFRelease(m_impl->session);
		m_impl->session = nullptr;
	}
	m_width = 0;
	m_height = 0;
}

// ============================================================================
// H264Decoder (Apple VideoToolbox)
// ============================================================================

struct H264Decoder::Impl
{
	VTDecompressionSessionRef session{nullptr};
	CMVideoFormatDescriptionRef formatDesc{nullptr};
	QByteArray sps;
	QByteArray pps;
	QMutex frameMutex;
	QImage decodedFrame;
	bool gotFrame{false};

	void destroySession()
	{
		if (session)
		{
			VTDecompressionSessionWaitForAsynchronousFrames(session);
			VTDecompressionSessionInvalidate(session);
			CFRelease(session);
			session = nullptr;
		}
		if (formatDesc)
		{
			CFRelease(formatDesc);
			formatDesc = nullptr;
		}
	}

	bool ensureSession()
	{
		if (session)
		{
			return true;
		}
		if (sps.isEmpty() || pps.isEmpty())
		{
			return false;
		}

		const uint8_t* paramPtrs[2] = {
			reinterpret_cast<const uint8_t*>(sps.constData()),
			reinterpret_cast<const uint8_t*>(pps.constData())
		};
		const size_t paramSizes[2] = {
			static_cast<size_t>(sps.size()),
			static_cast<size_t>(pps.size())
		};

		OSStatus status = CMVideoFormatDescriptionCreateFromH264ParameterSets(
			kCFAllocatorDefault, 2, paramPtrs, paramSizes, 4, &formatDesc);
		if (status != noErr || !formatDesc)
		{
			formatDesc = nullptr;
			return false;
		}

		NSDictionary* destAttrs = @{
			(__bridge NSString*)kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA)
		};

		VTDecompressionOutputCallbackRecord cbRecord{};
		cbRecord.decompressionOutputCallback = &Impl::outputCallback;
		cbRecord.decompressionOutputRefCon = this;

		status = VTDecompressionSessionCreate(
			kCFAllocatorDefault,
			formatDesc,
			nullptr,
			(__bridge CFDictionaryRef)destAttrs,
			&cbRecord,
			&session);
		if (status != noErr || !session)
		{
			destroySession();
			return false;
		}

		return true;
	}

	static void outputCallback(void* decompressionOutputRefCon,
							   void* /*sourceFrameRefCon*/,
							   OSStatus status,
							   VTDecodeInfoFlags /*infoFlags*/,
							   CVImageBufferRef imageBuffer,
							   CMTime /*pts*/,
							   CMTime /*duration*/)
	{
		if (status != noErr || !imageBuffer)
		{
			return;
		}
		auto* self = static_cast<Impl*>(decompressionOutputRefCon);
		if (!self)
		{
			return;
		}

		CVPixelBufferLockBaseAddress(imageBuffer, kCVPixelBufferLock_ReadOnly);
		const int w = static_cast<int>(CVPixelBufferGetWidth(imageBuffer));
		const int h = static_cast<int>(CVPixelBufferGetHeight(imageBuffer));
		const size_t stride = CVPixelBufferGetBytesPerRow(imageBuffer);
		const auto* src = static_cast<const uint8_t*>(CVPixelBufferGetBaseAddress(imageBuffer));

		if (src && w > 0 && h > 0)
		{
			QImage img(w, h, QImage::Format_RGB32);
			const size_t copyBytes = static_cast<size_t>(w) * 4;
			for (int y = 0; y < h; ++y)
			{
				std::memcpy(img.scanLine(y), src + static_cast<size_t>(y) * stride, copyBytes);
			}
			QMutexLocker locker(&self->frameMutex);
			self->decodedFrame = std::move(img);
			self->gotFrame = true;
		}

		CVPixelBufferUnlockBaseAddress(imageBuffer, kCVPixelBufferLock_ReadOnly);
	}
};

H264Decoder::H264Decoder() :
	m_impl(new Impl)
{
}

H264Decoder::~H264Decoder()
{
	reset();
	delete m_impl;
	m_impl = nullptr;
}

bool H264Decoder::isAvailable()
{
	return true;
}

bool H264Decoder::isHardwareAccelerated()
{
	return true;
}

bool H264Decoder::decodeAnnexB(const uint8_t* data, size_t size, bool /*isKeyframe*/, QImage& outImage)
{
	const auto nalus = splitAnnexB(data, size);
	if (nalus.empty())
	{
		return false;
	}

	bool paramsChanged = false;
	QByteArray avccPayload;

	for (const auto& nalu : nalus)
	{
		if (nalu.size == 0)
		{
			continue;
		}
		const uint8_t nalType = nalu.data[0] & 0x1F;
		if (nalType == 7) // SPS
		{
			const QByteArray newSps(reinterpret_cast<const char*>(nalu.data), static_cast<int>(nalu.size));
			if (newSps != m_impl->sps)
			{
				m_impl->sps = newSps;
				paramsChanged = true;
			}
		}
		else if (nalType == 8) // PPS
		{
			const QByteArray newPps(reinterpret_cast<const char*>(nalu.data), static_cast<int>(nalu.size));
			if (newPps != m_impl->pps)
			{
				m_impl->pps = newPps;
				paramsChanged = true;
			}
		}
		else if (nalType >= 1 && nalType <= 5)
		{
			const uint32_t lenBE = CFSwapInt32HostToBig(static_cast<uint32_t>(nalu.size));
			avccPayload.append(reinterpret_cast<const char*>(&lenBE), 4);
			avccPayload.append(reinterpret_cast<const char*>(nalu.data), static_cast<int>(nalu.size));
		}
	}

	if (paramsChanged)
	{
		m_impl->destroySession();
	}

	if (avccPayload.isEmpty() || !m_impl->ensureSession())
	{
		return false;
	}

	CMBlockBufferRef blockBuffer = nullptr;
	OSStatus status = CMBlockBufferCreateWithMemoryBlock(
		kCFAllocatorDefault,
		nullptr,
		static_cast<size_t>(avccPayload.size()),
		kCFAllocatorDefault,
		nullptr,
		0,
		static_cast<size_t>(avccPayload.size()),
		0,
		&blockBuffer);
	if (status != kCMBlockBufferNoErr || !blockBuffer)
	{
		return false;
	}

	status = CMBlockBufferReplaceDataBytes(
		avccPayload.constData(),
		blockBuffer,
		0,
		static_cast<size_t>(avccPayload.size()));
	if (status != kCMBlockBufferNoErr)
	{
		CFRelease(blockBuffer);
		return false;
	}

	CMSampleBufferRef sampleBuffer = nullptr;
	const size_t sampleSize = static_cast<size_t>(avccPayload.size());
	status = CMSampleBufferCreateReady(
		kCFAllocatorDefault,
		blockBuffer,
		m_impl->formatDesc,
		1,
		0,
		nullptr,
		1,
		&sampleSize,
		&sampleBuffer);
	CFRelease(blockBuffer);

	if (status != noErr || !sampleBuffer)
	{
		return false;
	}

	{
		QMutexLocker locker(&m_impl->frameMutex);
		m_impl->gotFrame = false;
	}

	VTDecodeInfoFlags infoFlagsOut = 0;
	status = VTDecompressionSessionDecodeFrame(
		m_impl->session,
		sampleBuffer,
		0,
		nullptr,
		&infoFlagsOut);
	CFRelease(sampleBuffer);

	if (status != noErr)
	{
		return false;
	}

	VTDecompressionSessionWaitForAsynchronousFrames(m_impl->session);

	QMutexLocker locker(&m_impl->frameMutex);
	if (!m_impl->gotFrame)
	{
		return false;
	}
	outImage = std::move(m_impl->decodedFrame);
	m_impl->gotFrame = false;
	return true;
}

void H264Decoder::reset()
{
	if (m_impl)
	{
		m_impl->destroySession();
		m_impl->sps.clear();
		m_impl->pps.clear();
		m_impl->gotFrame = false;
		m_impl->decodedFrame = {};
	}
}

#endif // Q_OS_MACOS
