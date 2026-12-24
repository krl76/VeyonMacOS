// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QByteArray>
#include <QImage>
#include <cstdint>

#include "VeyonCore.h"

struct H264EncodedPacket
{
	QByteArray annexBData;
	bool isKeyframe{false};
	uint64_t ptsMs{0};
};

class VEYON_CORE_EXPORT H264Encoder
{
public:
	H264Encoder();
	~H264Encoder();

	H264Encoder(const H264Encoder&) = delete;
	H264Encoder& operator=(const H264Encoder&) = delete;

	static bool isAvailable();
	static bool isHardwareAccelerated();

	bool configure(int width, int height, int fps, int bitrateBps);
	void updateBitrateAndFps(int bitrateBps, int fps);
	bool encodeBgra(const uint8_t* bgraData,
					int width,
					int height,
					int bytesPerRow,
					uint64_t ptsMs,
					bool forceKeyframe,
					H264EncodedPacket& outPacket);
	void close();

	int width() const { return m_width; }
	int height() const { return m_height; }

private:
	struct Impl;
	Impl* m_impl{nullptr};
	int m_width{0};
	int m_height{0};
};

class VEYON_CORE_EXPORT H264Decoder
{
public:
	H264Decoder();
	~H264Decoder();

	H264Decoder(const H264Decoder&) = delete;
	H264Decoder& operator=(const H264Decoder&) = delete;

	static bool isAvailable();
	static bool isHardwareAccelerated();

	bool decodeAnnexB(const uint8_t* data, size_t size, bool isKeyframe, QImage& outImage);
	void reset();

private:
	struct Impl;
	Impl* m_impl{nullptr};
};
