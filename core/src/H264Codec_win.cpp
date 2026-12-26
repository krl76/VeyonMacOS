// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "H264Codec.h"

#ifdef Q_OS_WIN

#include <windows.h>
#include <codecapi.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mftransform.h>
#include <wmcodecdsp.h>

#include <algorithm>
#include <cstring>
#include <vector>

#include "Logger.h"

namespace {
bool ensureMediaFoundationStarted()
{
	static bool started = []() {
		CoInitializeEx(nullptr, COINIT_MULTITHREADED);
		return SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET));
	}();
	return started;
}

void bgraToNv12(const uint8_t* bgra, int width, int height, int srcStride, uint8_t* nv12)
{
	uint8_t* yPlane = nv12;
	uint8_t* uvPlane = nv12 + static_cast<size_t>(width) * static_cast<size_t>(height);
	// Match Apple VideoToolbox HD BT.709 decoding for >= 720p streams (BT.601 below 720p)
	const bool bt709 = (height >= 720);

	for (int y = 0; y < height; ++y)
	{
		const uint8_t* row = bgra + static_cast<size_t>(y) * static_cast<size_t>(srcStride);
		uint8_t* yRow = yPlane + static_cast<size_t>(y) * static_cast<size_t>(width);
		for (int x = 0; x < width; ++x)
		{
			const int b = row[x * 4 + 0];
			const int g = row[x * 4 + 1];
			const int r = row[x * 4 + 2];
			const int luma = bt709
				? (((47 * r + 157 * g + 16 * b + 128) >> 8) + 16)
				: (((66 * r + 129 * g + 25 * b + 128) >> 8) + 16);
			yRow[x] = static_cast<uint8_t>(std::clamp(luma, 16, 235));
		}
		if ((y & 1) == 0 && (y + 1) < height)
		{
			const uint8_t* nextRow = bgra + static_cast<size_t>(y + 1) * static_cast<size_t>(srcStride);
			uint8_t* uvRow = uvPlane + static_cast<size_t>(y / 2) * static_cast<size_t>(width);
			for (int x = 0; x + 1 < width; x += 2)
			{
				// Average 2x2 chroma block to avoid color fringing and chroma shift on sharp UI/text
				const int b = (row[x * 4 + 0] + row[(x + 1) * 4 + 0] + nextRow[x * 4 + 0] + nextRow[(x + 1) * 4 + 0] + 2) >> 2;
				const int g = (row[x * 4 + 1] + row[(x + 1) * 4 + 1] + nextRow[x * 4 + 1] + nextRow[(x + 1) * 4 + 1] + 2) >> 2;
				const int r = (row[x * 4 + 2] + row[(x + 1) * 4 + 2] + nextRow[x * 4 + 2] + nextRow[(x + 1) * 4 + 2] + 2) >> 2;
				const int u = bt709
					? (((-26 * r - 87 * g + 112 * b + 128) >> 8) + 128)
					: (((-38 * r - 74 * g + 112 * b + 128) >> 8) + 128);
				const int v = bt709
					? (((112 * r - 102 * g - 10 * b + 128) >> 8) + 128)
					: (((112 * r - 94 * g - 18 * b + 128) >> 8) + 128);
				uvRow[x] = static_cast<uint8_t>(std::clamp(u, 16, 240));
				uvRow[x + 1] = static_cast<uint8_t>(std::clamp(v, 16, 240));
			}
		}
	}
}

void nv12ToBgra(const uint8_t* nv12, int width, int height, int stride, QImage& outImage)
{
	if (outImage.size() != QSize(width, height) || outImage.format() != QImage::Format_RGB32)
	{
		outImage = QImage(width, height, QImage::Format_RGB32);
	}
	const uint8_t* yPlane = nv12;
	const uint8_t* uvPlane = nv12 + static_cast<size_t>(stride) * static_cast<size_t>(height);

	for (int y = 0; y < height; ++y)
	{
		const uint8_t* yRow = yPlane + static_cast<size_t>(y) * static_cast<size_t>(stride);
		const uint8_t* uvRow = uvPlane + static_cast<size_t>(y / 2) * static_cast<size_t>(stride);
		uint8_t* dst = outImage.scanLine(y);
		for (int x = 0; x < width; ++x)
		{
			const int c = static_cast<int>(yRow[x]) - 16;
			const int d = static_cast<int>(uvRow[x & ~1]) - 128;
			const int e = static_cast<int>(uvRow[(x & ~1) + 1]) - 128;
			const int r = std::clamp((298 * c + 409 * e + 128) >> 8, 0, 255);
			const int g = std::clamp((298 * c - 100 * d - 208 * e + 128) >> 8, 0, 255);
			const int b = std::clamp((298 * c + 516 * d + 128) >> 8, 0, 255);
			dst[x * 4 + 0] = static_cast<uint8_t>(b);
			dst[x * 4 + 1] = static_cast<uint8_t>(g);
			dst[x * 4 + 2] = static_cast<uint8_t>(r);
			dst[x * 4 + 3] = 255;
		}
	}
}

void releaseCom(IUnknown* p)
{
	if (p)
	{
		p->Release();
	}
}

bool containsNaluType(const uint8_t* data, size_t size, uint8_t targetType)
{
	for (size_t i = 0; i + 4 < size; ++i)
	{
		if (data[i] == 0x00 && data[i + 1] == 0x00)
		{
			size_t headerIdx = 0;
			if (data[i + 2] == 0x01)
			{
				headerIdx = i + 3;
			}
			else if (data[i + 2] == 0x00 && data[i + 3] == 0x01)
			{
				headerIdx = i + 4;
			}
			if (headerIdx > 0 && headerIdx < size && (data[headerIdx] & 0x1F) == targetType)
			{
				return true;
			}
		}
	}
	return false;
}

bool containsIdrNalu(const uint8_t* data, size_t size)
{
	return containsNaluType(data, size, 5);
}

QByteArray extractParameterSetsAnnexB(const uint8_t* data, size_t size)
{
	QByteArray out;
	auto findStart = [&](size_t from, size_t& scLen) -> size_t {
		for (size_t i = from; i + 3 <= size; ++i)
		{
			if (data[i] == 0x00 && data[i + 1] == 0x00)
			{
				if (data[i + 2] == 0x01)
				{
					scLen = 3;
					return i;
				}
				if (i + 4 <= size && data[i + 2] == 0x00 && data[i + 3] == 0x01)
				{
					scLen = 4;
					return i;
				}
			}
		}
		scLen = 0;
		return size;
	};

	size_t scLen = 0;
	size_t pos = findStart(0, scLen);
	while (pos < size)
	{
		const size_t naluStart = pos + scLen;
		size_t nextScLen = 0;
		const size_t nextPos = findStart(naluStart, nextScLen);
		if (nextPos > naluStart)
		{
			const uint8_t nalType = data[naluStart] & 0x1F;
			if (nalType == 7 || nalType == 8)
			{
				static constexpr uint8_t startCode[4] = {0x00, 0x00, 0x00, 0x01};
				out.append(reinterpret_cast<const char*>(startCode), 4);
				out.append(reinterpret_cast<const char*>(data + naluStart), static_cast<int>(nextPos - naluStart));
			}
		}
		pos = nextPos;
		scLen = nextScLen;
	}
	return out;
}
}

// ============================================================================
// H264Encoder (Windows MediaFoundation MFT)
// ============================================================================

struct H264Encoder::Impl
{
	IMFTransform* encoder{nullptr};
	ICodecAPI* codecApi{nullptr};
	DWORD inputStreamId{0};
	DWORD outputStreamId{0};
	int fps{24};
	int bitrateBps{4'000'000};
	std::vector<uint8_t> nv12Buffer;
	std::vector<uint8_t> outputBuffer;
	QByteArray cachedParamSets;
	bool streamingStarted{false};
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
	return ensureMediaFoundationStarted();
}

bool H264Encoder::isHardwareAccelerated()
{
	return false; // CMSH264EncoderMFT works on all Windows PCs (software baseline, zero extra deps)
}

bool H264Encoder::configure(int width, int height, int fps, int bitrateBps)
{
	close();
	if (!ensureMediaFoundationStarted())
	{
		return false;
	}

	const int alignedW = width & ~1;
	const int alignedH = height & ~1;
	if (alignedW < 64 || alignedH < 64)
	{
		return false;
	}

	HRESULT hr = CoCreateInstance(
		CLSID_CMSH264EncoderMFT, nullptr, CLSCTX_INPROC_SERVER,
		IID_IMFTransform, reinterpret_cast<void**>(&m_impl->encoder));
	if (FAILED(hr) || !m_impl->encoder)
	{
		vWarning() << "H264Encoder (Win): failed to create CMSH264EncoderMFT" << Qt::hex << hr;
		return false;
	}

	m_impl->encoder->QueryInterface(IID_ICodecAPI, reinterpret_cast<void**>(&m_impl->codecApi));
	if (m_impl->codecApi)
	{
		VARIANT var{};
		VariantInit(&var);
		var.vt = VT_BOOL;
		var.boolVal = VARIANT_TRUE;
		m_impl->codecApi->SetValue(&CODECAPI_AVLowLatencyMode, &var);

		VARIANT varBr{};
		VariantInit(&varBr);
		varBr.vt = VT_UI4;
		varBr.ulVal = static_cast<ULONG>(qBound(500'000, bitrateBps, 20'000'000));
		m_impl->codecApi->SetValue(&CODECAPI_AVEncCommonMeanBitRate, &varBr);

		VARIANT varQ{};
		VariantInit(&varQ);
		varQ.vt = VT_UI4;
		varQ.ulVal = 85;
		m_impl->codecApi->SetValue(&CODECAPI_AVEncCommonQuality, &varQ);
	}

	const int clampedFps = qBound(5, fps, 60);
	const int clampedBitrate = qBound(500'000, bitrateBps, 20'000'000);

	IMFMediaType* outType = nullptr;
	hr = MFCreateMediaType(&outType);
	if (SUCCEEDED(hr))
	{
		outType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
		outType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
		outType->SetUINT32(MF_MT_AVG_BITRATE, static_cast<UINT32>(clampedBitrate));
		MFSetAttributeSize(outType, MF_MT_FRAME_SIZE, static_cast<UINT32>(alignedW), static_cast<UINT32>(alignedH));
		MFSetAttributeRatio(outType, MF_MT_FRAME_RATE, static_cast<UINT32>(clampedFps), 1);
		MFSetAttributeRatio(outType, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
		outType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
		outType->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_Main);
		hr = m_impl->encoder->SetOutputType(0, outType, 0);
		releaseCom(outType);
	}
	if (FAILED(hr))
	{
		close();
		return false;
	}

	IMFMediaType* inType = nullptr;
	hr = MFCreateMediaType(&inType);
	if (SUCCEEDED(hr))
	{
		inType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
		inType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
		MFSetAttributeSize(inType, MF_MT_FRAME_SIZE, static_cast<UINT32>(alignedW), static_cast<UINT32>(alignedH));
		MFSetAttributeRatio(inType, MF_MT_FRAME_RATE, static_cast<UINT32>(clampedFps), 1);
		MFSetAttributeRatio(inType, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
		inType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
		hr = m_impl->encoder->SetInputType(0, inType, 0);
		releaseCom(inType);
	}
	if (FAILED(hr))
	{
		close();
		return false;
	}

	m_impl->encoder->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
	m_impl->encoder->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);
	m_impl->streamingStarted = true;

	m_width = alignedW;
	m_height = alignedH;
	m_impl->fps = clampedFps;
	m_impl->bitrateBps = clampedBitrate;
	m_impl->nv12Buffer.resize(static_cast<size_t>(alignedW) * static_cast<size_t>(alignedH) * 3 / 2);
	m_impl->outputBuffer.resize(static_cast<size_t>(alignedW) * static_cast<size_t>(alignedH) * 2);

	vInfo() << "H264Encoder (MediaFoundation) configured:" << alignedW << "x" << alignedH
			<< clampedFps << "fps" << (clampedBitrate / 1000) << "kbps";
	return true;
}

void H264Encoder::updateBitrateAndFps(int bitrateBps, int fps)
{
	m_impl->bitrateBps = qBound(500'000, bitrateBps, 20'000'000);
	m_impl->fps = qBound(5, fps, 60);
	if (m_impl->codecApi)
	{
		VARIANT var{};
		VariantInit(&var);
		var.vt = VT_UI4;
		var.ulVal = static_cast<ULONG>(m_impl->bitrateBps);
		m_impl->codecApi->SetValue(&CODECAPI_AVEncCommonMeanBitRate, &var);
	}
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
	if (!m_impl->encoder || m_width != alignedW || m_height != alignedH)
	{
		if (!configure(alignedW, alignedH, m_impl->fps, m_impl->bitrateBps))
		{
			return false;
		}
	}

	if (forceKeyframe && m_impl->codecApi)
	{
		VARIANT var{};
		VariantInit(&var);
		var.vt = VT_UI4;
		var.ulVal = 1;
		m_impl->codecApi->SetValue(&CODECAPI_AVEncVideoForceKeyFrame, &var);
	}

	bgraToNv12(bgraData, alignedW, alignedH, bytesPerRow, m_impl->nv12Buffer.data());

	IMFMediaBuffer* inBuf = nullptr;
	const DWORD nv12Size = static_cast<DWORD>(m_impl->nv12Buffer.size());
	if (FAILED(MFCreateMemoryBuffer(nv12Size, &inBuf)))
	{
		return false;
	}

	BYTE* dst = nullptr;
	if (SUCCEEDED(inBuf->Lock(&dst, nullptr, nullptr)))
	{
		std::memcpy(dst, m_impl->nv12Buffer.data(), nv12Size);
		inBuf->Unlock();
		inBuf->SetCurrentLength(nv12Size);
	}

	IMFSample* inSample = nullptr;
	if (FAILED(MFCreateSample(&inSample)))
	{
		releaseCom(inBuf);
		return false;
	}
	inSample->AddBuffer(inBuf);
	inSample->SetSampleTime(static_cast<LONGLONG>(ptsMs) * 10'000LL);
	inSample->SetSampleDuration(10'000'000LL / qMax(1, m_impl->fps));
	releaseCom(inBuf);

	const HRESULT inHr = m_impl->encoder->ProcessInput(0, inSample, 0);
	releaseCom(inSample);
	if (FAILED(inHr))
	{
		return false;
	}

	MFT_OUTPUT_STREAM_INFO streamInfo{};
	m_impl->encoder->GetOutputStreamInfo(0, &streamInfo);

	IMFMediaBuffer* outBuf = nullptr;
	if (FAILED(MFCreateMemoryBuffer(qMax<DWORD>(streamInfo.cbSize, static_cast<DWORD>(m_impl->outputBuffer.size())), &outBuf)))
	{
		return false;
	}
	IMFSample* outSample = nullptr;
	if (FAILED(MFCreateSample(&outSample)))
	{
		releaseCom(outBuf);
		return false;
	}
	outSample->AddBuffer(outBuf);

	MFT_OUTPUT_DATA_BUFFER outputData{};
	outputData.dwStreamID = 0;
	outputData.pSample = outSample;
	DWORD status = 0;

	const HRESULT outHr = m_impl->encoder->ProcessOutput(0, 1, &outputData, &status);
	bool ok = false;
	if (SUCCEEDED(outHr))
	{
		BYTE* encPtr = nullptr;
		DWORD encLen = 0;
		if (SUCCEEDED(outBuf->Lock(&encPtr, nullptr, &encLen)) && encPtr && encLen > 0)
		{
			const QByteArray paramSets = extractParameterSetsAnnexB(encPtr, encLen);
			if (!paramSets.isEmpty())
			{
				m_impl->cachedParamSets = paramSets;
			}
			const bool isKey = forceKeyframe || containsIdrNalu(encPtr, encLen);
			QByteArray frameData;
			if (isKey && !containsNaluType(encPtr, encLen, 7) && !m_impl->cachedParamSets.isEmpty())
			{
				frameData = m_impl->cachedParamSets;
			}
			frameData.append(reinterpret_cast<const char*>(encPtr), static_cast<int>(encLen));
			outPacket.annexBData = std::move(frameData);
			outPacket.isKeyframe = isKey;
			outPacket.ptsMs = ptsMs;
			outBuf->Unlock();
			ok = true;
		}
	}

	releaseCom(outputData.pEvents);
	releaseCom(outSample);
	releaseCom(outBuf);
	return ok;
}

void H264Encoder::close()
{
	if (m_impl)
	{
		if (m_impl->encoder && m_impl->streamingStarted)
		{
			m_impl->encoder->ProcessMessage(MFT_MESSAGE_NOTIFY_END_OF_STREAM, 0);
			m_impl->streamingStarted = false;
		}
		releaseCom(m_impl->codecApi);
		m_impl->codecApi = nullptr;
		releaseCom(m_impl->encoder);
		m_impl->encoder = nullptr;
		m_impl->cachedParamSets.clear();
	}
	m_width = 0;
	m_height = 0;
}

// ============================================================================
// H264Decoder (Windows MediaFoundation MFT)
// ============================================================================

struct H264Decoder::Impl
{
	IMFTransform* decoder{nullptr};
	int width{0};
	int height{0};
	int stride{0};

	bool ensureDecoder()
	{
		if (decoder)
		{
			return true;
		}
		if (!ensureMediaFoundationStarted())
		{
			return false;
		}

		HRESULT hr = CoCreateInstance(
			CLSID_CMSH264DecoderMFT, nullptr, CLSCTX_INPROC_SERVER,
			IID_IMFTransform, reinterpret_cast<void**>(&decoder));
		if (FAILED(hr) || !decoder)
		{
			return false;
		}

		IMFMediaType* inType = nullptr;
		MFCreateMediaType(&inType);
		inType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
		inType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
		hr = decoder->SetInputType(0, inType, 0);
		releaseCom(inType);
		if (FAILED(hr))
		{
			releaseCom(decoder);
			decoder = nullptr;
			return false;
		}

		IMFMediaType* outType = nullptr;
		for (DWORD i = 0; SUCCEEDED(decoder->GetOutputAvailableType(0, i, &outType)); ++i)
		{
			GUID subtype{};
			if (SUCCEEDED(outType->GetGUID(MF_MT_SUBTYPE, &subtype)) && subtype == MFVideoFormat_NV12)
			{
				decoder->SetOutputType(0, outType, 0);
				releaseCom(outType);
				break;
			}
			releaseCom(outType);
			outType = nullptr;
		}

		decoder->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
		decoder->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);
		return true;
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
	return ensureMediaFoundationStarted();
}

bool H264Decoder::isHardwareAccelerated()
{
	return false;
}

bool H264Decoder::decodeAnnexB(const uint8_t* data, size_t size, bool /*isKeyframe*/, QImage& outImage)
{
	if (!data || size == 0 || !m_impl->ensureDecoder())
	{
		return false;
	}

	IMFMediaBuffer* inBuf = nullptr;
	if (FAILED(MFCreateMemoryBuffer(static_cast<DWORD>(size), &inBuf)))
	{
		return false;
	}
	BYTE* dst = nullptr;
	if (SUCCEEDED(inBuf->Lock(&dst, nullptr, nullptr)))
	{
		std::memcpy(dst, data, size);
		inBuf->Unlock();
		inBuf->SetCurrentLength(static_cast<DWORD>(size));
	}
	IMFSample* inSample = nullptr;
	if (FAILED(MFCreateSample(&inSample)))
	{
		releaseCom(inBuf);
		return false;
	}
	inSample->AddBuffer(inBuf);
	releaseCom(inBuf);

	const HRESULT inHr = m_impl->decoder->ProcessInput(0, inSample, 0);
	releaseCom(inSample);
	if (FAILED(inHr) && inHr != MF_E_NOTACCEPTING)
	{
		return false;
	}

	MFT_OUTPUT_STREAM_INFO streamInfo{};
	m_impl->decoder->GetOutputStreamInfo(0, &streamInfo);
	const bool providesSamples = (streamInfo.dwFlags & MFT_OUTPUT_STREAM_PROVIDES_SAMPLES) != 0;

	bool ok = false;
	for (int attempt = 0; attempt < 2; ++attempt)
	{
		MFT_OUTPUT_DATA_BUFFER outData{};
		IMFSample* outSample = nullptr;
		IMFMediaBuffer* outBuf = nullptr;
		if (!providesSamples)
		{
			MFCreateSample(&outSample);
			MFCreateMemoryBuffer(qMax<DWORD>(streamInfo.cbSize, 1920 * 1080 * 2), &outBuf);
			outSample->AddBuffer(outBuf);
			outData.pSample = outSample;
		}
		DWORD status = 0;
		const HRESULT outHr = m_impl->decoder->ProcessOutput(0, 1, &outData, &status);
		if (outHr == MF_E_TRANSFORM_STREAM_CHANGE)
		{
			IMFMediaType* outType = nullptr;
			for (DWORD i = 0; SUCCEEDED(m_impl->decoder->GetOutputAvailableType(0, i, &outType)); ++i)
			{
				GUID subtype{};
				if (SUCCEEDED(outType->GetGUID(MF_MT_SUBTYPE, &subtype)) && subtype == MFVideoFormat_NV12)
				{
					m_impl->decoder->SetOutputType(0, outType, 0);
					UINT32 w = 0, h = 0;
					MFGetAttributeSize(outType, MF_MT_FRAME_SIZE, &w, &h);
					m_impl->width = static_cast<int>(w);
					m_impl->height = static_cast<int>(h);
					UINT32 st = 0;
					if (SUCCEEDED(outType->GetUINT32(MF_MT_DEFAULT_STRIDE, &st)) && st > 0)
					{
						m_impl->stride = static_cast<int>(st);
					}
					else
					{
						m_impl->stride = m_impl->width;
					}
					releaseCom(outType);
					break;
				}
				releaseCom(outType);
				outType = nullptr;
			}
			releaseCom(outData.pEvents);
			releaseCom(outSample);
			releaseCom(outBuf);
			continue;
		}

		if (SUCCEEDED(outHr) && outData.pSample)
		{
			IMFMediaBuffer* decodedBuf = nullptr;
			if (SUCCEEDED(outData.pSample->ConvertToContiguousBuffer(&decodedBuf)) && decodedBuf)
			{
				BYTE* ptr = nullptr;
				DWORD len = 0;
				if (SUCCEEDED(decodedBuf->Lock(&ptr, nullptr, &len)) && ptr && m_impl->width > 0 && m_impl->height > 0)
				{
					const int stride = m_impl->stride > 0 ? m_impl->stride : m_impl->width;
					const size_t minSize = static_cast<size_t>(stride) * static_cast<size_t>(m_impl->height) * 3 / 2;
					if (len >= minSize)
					{
						nv12ToBgra(ptr, m_impl->width, m_impl->height, stride, outImage);
						ok = true;
					}
					decodedBuf->Unlock();
				}
				releaseCom(decodedBuf);
			}
		}

		if (providesSamples)
		{
			releaseCom(outData.pSample);
		}
		releaseCom(outData.pEvents);
		releaseCom(outSample);
		releaseCom(outBuf);
		break;
	}

	return ok;
}

void H264Decoder::reset()
{
	if (m_impl)
	{
		releaseCom(m_impl->decoder);
		m_impl->decoder = nullptr;
		m_impl->width = 0;
		m_impl->height = 0;
		m_impl->stride = 0;
	}
}

#endif // Q_OS_WIN
