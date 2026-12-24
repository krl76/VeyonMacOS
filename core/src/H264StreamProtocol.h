// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QByteArray>
#include <QtEndian>
#include <cstdint>
#include <cstring>

namespace H264StreamProtocol
{
static constexpr char Magic[4] = {'V', 'H', '2', '6'};
static constexpr uint8_t Version = 1;
static constexpr size_t HeaderSize = 24;
static constexpr uint32_t MaxPayloadSize = 8 * 1024 * 1024;

enum class MessageType : uint8_t
{
	AuthHello = 1,
	AuthOk = 2,
	Config = 3,
	Frame = 4,
	Feedback = 5,
	Ping = 6,
	Pong = 7
};

enum FrameFlag : uint16_t
{
	FrameFlagNone = 0,
	FrameFlagKeyframe = 1 << 0
};

struct Header
{
	uint8_t version{Version};
	MessageType type{MessageType::Ping};
	uint16_t flags{0};
	uint32_t payloadSize{0};
	uint64_t timestampMs{0};
	uint32_t width{0};
	uint16_t height{0};
	uint16_t fps{0};
};

inline QByteArray encodePacket(const Header& header, const QByteArray& payload = {})
{
	QByteArray packet(static_cast<int>(HeaderSize) + payload.size(), Qt::Uninitialized);
	auto* out = reinterpret_cast<uint8_t*>(packet.data());
	std::memcpy(out, Magic, 4);
	out[4] = header.version;
	out[5] = static_cast<uint8_t>(header.type);
	qToLittleEndian<uint16_t>(header.flags, out + 6);
	qToLittleEndian<uint32_t>(static_cast<uint32_t>(payload.size()), out + 8);
	qToLittleEndian<uint64_t>(header.timestampMs, out + 12);
	// pack width (16-bit) + height (16-bit) into bytes 20..23? Wait: preserve full width/height cleanly:
	// width 16-bit at 20, height 16-bit at 22 (supports up to 65535x65535); fps goes in Config payload when needed.
	qToLittleEndian<uint16_t>(static_cast<uint16_t>(qMin<uint32_t>(header.width, 65535)), out + 20);
	qToLittleEndian<uint16_t>(header.height, out + 22);
	if (!payload.isEmpty())
	{
		std::memcpy(out + HeaderSize, payload.constData(), static_cast<size_t>(payload.size()));
	}
	return packet;
}

inline bool decodeHeader(const uint8_t* data, Header& outHeader)
{
	if (std::memcmp(data, Magic, 4) != 0)
	{
		return false;
	}
	const uint8_t ver = data[4];
	if (ver != Version)
	{
		return false;
	}
	const uint32_t payloadSize = qFromLittleEndian<uint32_t>(data + 8);
	if (payloadSize > MaxPayloadSize)
	{
		return false;
	}
	outHeader.version = ver;
	outHeader.type = static_cast<MessageType>(data[5]);
	outHeader.flags = qFromLittleEndian<uint16_t>(data + 6);
	outHeader.payloadSize = payloadSize;
	outHeader.timestampMs = qFromLittleEndian<uint64_t>(data + 12);
	outHeader.width = qFromLittleEndian<uint16_t>(data + 20);
	outHeader.height = qFromLittleEndian<uint16_t>(data + 22);
	outHeader.fps = 0;
	return true;
}

struct FeedbackPayload
{
	uint32_t rttMs{0};
	uint32_t throughputKbps{0};
	uint16_t decodedFps{0};
	uint16_t requestKeyframe{0};
	uint32_t backlogBytes{0};
};

inline QByteArray encodeFeedback(const FeedbackPayload& fb)
{
	QByteArray buf(16, Qt::Uninitialized);
	auto* out = reinterpret_cast<uint8_t*>(buf.data());
	qToLittleEndian<uint32_t>(fb.rttMs, out);
	qToLittleEndian<uint32_t>(fb.throughputKbps, out + 4);
	qToLittleEndian<uint16_t>(fb.decodedFps, out + 8);
	qToLittleEndian<uint16_t>(fb.requestKeyframe, out + 10);
	qToLittleEndian<uint32_t>(fb.backlogBytes, out + 12);
	return buf;
}

inline bool decodeFeedback(const QByteArray& payload, FeedbackPayload& outFb)
{
	if (payload.size() < 16)
	{
		return false;
	}
	const auto* in = reinterpret_cast<const uint8_t*>(payload.constData());
	outFb.rttMs = qFromLittleEndian<uint32_t>(in);
	outFb.throughputKbps = qFromLittleEndian<uint32_t>(in + 4);
	outFb.decodedFps = qFromLittleEndian<uint16_t>(in + 8);
	outFb.requestKeyframe = qFromLittleEndian<uint16_t>(in + 10);
	outFb.backlogBytes = qFromLittleEndian<uint32_t>(in + 12);
	return true;
}

inline QByteArray encodeConfig(uint16_t fps, uint32_t bitrateBps)
{
	QByteArray buf(8, Qt::Uninitialized);
	auto* out = reinterpret_cast<uint8_t*>(buf.data());
	qToLittleEndian<uint16_t>(fps, out);
	qToLittleEndian<uint16_t>(0, out + 2);
	qToLittleEndian<uint32_t>(bitrateBps, out + 4);
	return buf;
}

inline bool decodeConfig(const QByteArray& payload, uint16_t& outFps, uint32_t& outBitrateBps)
{
	if (payload.size() < 8)
	{
		return false;
	}
	const auto* in = reinterpret_cast<const uint8_t*>(payload.constData());
	outFps = qFromLittleEndian<uint16_t>(in);
	outBitrateBps = qFromLittleEndian<uint32_t>(in + 4);
	return true;
}
}
