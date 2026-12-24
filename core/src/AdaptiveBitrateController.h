// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "VeyonCore.h"
#include "VncConnectionConfiguration.h"

class VEYON_CORE_EXPORT AdaptiveBitrateController
{
public:
	struct Parameters
	{
		int bitrateBps{4'000'000};
		int targetFps{24};
	};

	static constexpr int MinBitrateBps = 500'000;
	static constexpr int MaxBitrateBps = 16'000'000;
	static constexpr int MinFps = 10;
	static constexpr int DefaultMaxFps = 30;

	AdaptiveBitrateController() = default;

	void setNetworkProfile(VncConnectionConfiguration::NetworkProfile profile);
	void setFpsBounds(int minFps, int maxFps);
	void reset();

	// Returns true when bitrate or FPS changed significantly enough to reconfigure the encoder.
	bool updateFromFeedback(int worstRttMs, int maxBacklogBytes, int minDecodedFps);

	Parameters parameters() const
	{
		return {m_bitrateBps, m_targetFps};
	}

	int bitrateBps() const
	{
		return m_bitrateBps;
	}

	int targetFps() const
	{
		return m_targetFps;
	}

private:
	int minBitrateForProfile() const;
	int maxBitrateForProfile() const;
	int initialBitrateForProfile() const;
	int maxFpsForProfile() const;

	VncConnectionConfiguration::NetworkProfile m_profile{VncConnectionConfiguration::NetworkProfile::Auto};
	int m_minFps{MinFps};
	int m_maxFps{DefaultMaxFps};
	int m_bitrateBps{4'000'000};
	int m_targetFps{24};
	int m_goodStreak{0};
	int m_badStreak{0};
};
