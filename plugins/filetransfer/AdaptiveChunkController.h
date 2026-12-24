// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QElapsedTimer>
#include <QtGlobal>

#include "VncConnectionConfiguration.h"

class AdaptiveChunkController
{
public:
	static constexpr int MinChunkSize = 128 * 1024;
	static constexpr int InitialChunkSize = 256 * 1024;
	static constexpr int MaxChunkSize = 4 * 1024 * 1024;

	static constexpr qint64 FastThresholdMs = 45;
	static constexpr qint64 SlowThresholdMs = 260;

	void reset()
	{
		m_currentChunkSize = InitialChunkSize;
		m_smoothedBytesPerSec = 0.0;
		m_fastStreak = 0;
		m_slowStreak = 0;
		m_timerValid = false;
	}

	void markChunkDispatched(int chunkBytes)
	{
		m_pendingBytes = chunkBytes;
		m_chunkTimer.restart();
		m_timerValid = true;
	}

	bool recordChunkCompleted(VncConnectionConfiguration::NetworkProfile profile)
	{
		if (m_timerValid == false || m_pendingBytes <= 0)
		{
			return false;
		}

		const qint64 elapsedMs = qMax<qint64>(1, m_chunkTimer.elapsed());
		m_timerValid = false;

		const double sampleBps = (static_cast<double>(m_pendingBytes) * 1000.0) / static_cast<double>(elapsedMs);
		m_smoothedBytesPerSec = (m_smoothedBytesPerSec > 0.0)
			? (m_smoothedBytesPerSec * 0.65 + sampleBps * 0.35)
			: sampleBps;

		const int cap = maxChunkSizeForProfile(profile);
		const int previousSize = m_currentChunkSize;

		if (elapsedMs <= FastThresholdMs)
		{
			++m_fastStreak;
			m_slowStreak = 0;
			if (m_fastStreak >= 2 && m_currentChunkSize < cap)
			{
				m_currentChunkSize = qMin(cap, m_currentChunkSize * 2);
				m_fastStreak = 0;
			}
		}
		else if (elapsedMs >= SlowThresholdMs)
		{
			++m_slowStreak;
			m_fastStreak = 0;
			if (m_slowStreak >= 1 && m_currentChunkSize > MinChunkSize)
			{
				m_currentChunkSize = qMax(MinChunkSize, m_currentChunkSize / 2);
				m_slowStreak = 0;
			}
		}
		else
		{
			m_fastStreak = 0;
			m_slowStreak = 0;
		}

		if (m_currentChunkSize > cap)
		{
			m_currentChunkSize = cap;
		}

		return m_currentChunkSize != previousSize;
	}

	int currentChunkSize() const
	{
		return m_currentChunkSize;
	}

	double smoothedBytesPerSec() const
	{
		return m_smoothedBytesPerSec;
	}

	static int maxChunkSizeForProfile(VncConnectionConfiguration::NetworkProfile profile)
	{
		switch (profile)
		{
		case VncConnectionConfiguration::NetworkProfile::LowBandwidth:
			return 256 * 1024;
		case VncConnectionConfiguration::NetworkProfile::Balanced:
			return 1024 * 1024;
		case VncConnectionConfiguration::NetworkProfile::LanFast:
		case VncConnectionConfiguration::NetworkProfile::Auto:
			return MaxChunkSize;
		}
		return MaxChunkSize;
	}

private:
	int m_currentChunkSize{InitialChunkSize};
	int m_pendingBytes{0};
	double m_smoothedBytesPerSec{0.0};
	int m_fastStreak{0};
	int m_slowStreak{0};
	QElapsedTimer m_chunkTimer{};
	bool m_timerValid{false};
};
