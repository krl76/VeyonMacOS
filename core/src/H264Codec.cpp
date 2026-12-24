// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "H264Codec.h"

#if !defined(Q_OS_MACOS) && !defined(Q_OS_WIN)

H264Encoder::H264Encoder() = default;
H264Encoder::~H264Encoder() = default;

bool H264Encoder::isAvailable() { return false; }
bool H264Encoder::isHardwareAccelerated() { return false; }

bool H264Encoder::configure(int, int, int, int) { return false; }
void H264Encoder::updateBitrateAndFps(int, int) {}
bool H264Encoder::encodeBgra(const uint8_t*, int, int, int, uint64_t, bool, H264EncodedPacket&) { return false; }
void H264Encoder::close() {}

H264Decoder::H264Decoder() = default;
H264Decoder::~H264Decoder() = default;

bool H264Decoder::isAvailable() { return false; }
bool H264Decoder::isHardwareAccelerated() { return false; }

bool H264Decoder::decodeAnnexB(const uint8_t*, size_t, bool, QImage&) { return false; }
void H264Decoder::reset() {}

#endif
