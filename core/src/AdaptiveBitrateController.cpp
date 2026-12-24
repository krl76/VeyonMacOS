// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "AdaptiveBitrateController.h"

#include <QtGlobal>

void AdaptiveBitrateController::setNetworkProfile(VncConnectionConfiguration::NetworkProfile profile)
{
	m_profile = profile;
	m_bitrateBps = qBound(minBitrateForProfile(), initialBitrateForProfile(), maxBitrateForProfile());
	m_targetFps = qBound(m_minFps, maxFpsForProfile(), m_maxFps);
	m_goodStreak = 0;
	m_badStreak = 0;
}

void AdaptiveBitrateController::setFpsBounds(int minFps, int maxFps)
{
	m_minFps = qMax(5, minFps);
	m_maxFps = qMax(m_minFps, maxFps);
	m_targetFps = qBound(m_minFps, m_targetFps, m_maxFps);
}

void AdaptiveBitrateController::reset()
{
	m_bitrateBps = initialBitrateForProfile();
	m_targetFps = qBound(m_minFps, maxFpsForProfile(), m_maxFps);
	m_goodStreak = 0;
	m_badStreak = 0;
}

int AdaptiveBitrateController::minBitrateForProfile() const
{
	switch (m_profile)
	{
	case VncConnectionConfiguration::NetworkProfile::LanFast:
		return 2'500'000;
	case VncConnectionConfiguration::NetworkProfile::Balanced:
		return 1'200'000;
	case VncConnectionConfiguration::NetworkProfile::LowBandwidth:
		return MinBitrateBps;
	case VncConnectionConfiguration::NetworkProfile::Auto:
		return MinBitrateBps;
	}
	return MinBitrateBps;
}

int AdaptiveBitrateController::maxBitrateForProfile() const
{
	switch (m_profile)
	{
	case VncConnectionConfiguration::NetworkProfile::LanFast:
		return MaxBitrateBps;
	case VncConnectionConfiguration::NetworkProfile::Balanced:
		return 8'000'000;
	case VncConnectionConfiguration::NetworkProfile::LowBandwidth:
		return 2'000'000;
	case VncConnectionConfiguration::NetworkProfile::Auto:
		return MaxBitrateBps;
	}
	return MaxBitrateBps;
}

int AdaptiveBitrateController::initialBitrateForProfile() const
{
	switch (m_profile)
	{
	case VncConnectionConfiguration::NetworkProfile::LanFast:
		return 6'000'000;
	case VncConnectionConfiguration::NetworkProfile::Balanced:
		return 2'500'000;
	case VncConnectionConfiguration::NetworkProfile::LowBandwidth:
		return 800'000;
	case VncConnectionConfiguration::NetworkProfile::Auto:
		return 4'000'000;
	}
	return 4'000'000;
}

int AdaptiveBitrateController::maxFpsForProfile() const
{
	switch (m_profile)
	{
	case VncConnectionConfiguration::NetworkProfile::LanFast:
	case VncConnectionConfiguration::NetworkProfile::Auto:
		return m_maxFps;
	case VncConnectionConfiguration::NetworkProfile::Balanced:
		return qMin(m_maxFps, 24);
	case VncConnectionConfiguration::NetworkProfile::LowBandwidth:
		return qMin(m_maxFps, 15);
	}
	return m_maxFps;
}

bool AdaptiveBitrateController::updateFromFeedback(int worstRttMs, int maxBacklogBytes, int minDecodedFps)
{
	const int prevBitrate = m_bitrateBps;
	const int prevFps = m_targetFps;

	const int minBr = minBitrateForProfile();
	const int maxBr = maxBitrateForProfile();
	const int capFps = maxFpsForProfile();

	const bool congested = (worstRttMs > 60) || (maxBacklogBytes > 512 * 1024);
	const bool severelyCongested = (worstRttMs > 120) || (maxBacklogBytes > 1536 * 1024);
	const bool healthy = (worstRttMs > 0 && worstRttMs < 25) &&
						 (maxBacklogBytes < 128 * 1024) &&
						 (minDecodedFps <= 0 || minDecodedFps >= qMax(m_minFps, m_targetFps - 5));

	if (severelyCongested || congested)
	{
		++m_badStreak;
		m_goodStreak = 0;

		if (severelyCongested || m_badStreak >= 2)
		{
			const double factor = severelyCongested ? 0.65 : 0.80;
			m_bitrateBps = qBound(minBr, static_cast<int>(static_cast<double>(m_bitrateBps) * factor), maxBr);
			if (m_bitrateBps <= minBr + 250'000 || severelyCongested)
			{
				m_targetFps = qMax(m_minFps, m_targetFps - 4);
			}
			m_badStreak = 0;
		}
	}
	else if (healthy)
	{
		++m_goodStreak;
		m_badStreak = 0;

		if (m_goodStreak >= 3)
		{
			const int step = qMax(300'000, m_bitrateBps / 5);
			m_bitrateBps = qBound(minBr, m_bitrateBps + step, maxBr);
			if (m_targetFps < capFps)
			{
				m_targetFps = qMin(capFps, m_targetFps + 3);
			}
			m_goodStreak = 0;
		}
	}
	else
	{
		m_goodStreak = 0;
		m_badStreak = 0;
	}

	const bool bitrateChanged = qAbs(m_bitrateBps - prevBitrate) >= 250'000;
	const bool fpsChanged = (m_targetFps != prevFps);
	return bitrateChanged || fpsChanged;
}
