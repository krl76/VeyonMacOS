// SPDX-FileCopyrightText: 2026 Veyon Community
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QObject>
#include <QTimer>

#include "FeatureMessage.h"

class VeyonWorkerInterface;

class RemoteFileSystemWorker : public QObject
{
	Q_OBJECT
public:
	explicit RemoteFileSystemWorker(QObject* parent = nullptr);

	bool handleFeatureMessage(VeyonWorkerInterface& worker, const FeatureMessage& message);

private:
	void handleGetStandardPaths(VeyonWorkerInterface& worker, const FeatureMessage& message);
	void handleListDirectory(VeyonWorkerInterface& worker, const FeatureMessage& message);
	void handleCreateDirectory(VeyonWorkerInterface& worker, const FeatureMessage& message);
	void handleRenameEntry(VeyonWorkerInterface& worker, const FeatureMessage& message);
	void handleDeleteEntries(VeyonWorkerInterface& worker, const FeatureMessage& message);
	void handleOpenEntry(VeyonWorkerInterface& worker, const FeatureMessage& message);

	static QString resolvePath(const QString& path);
	static bool hasControlCharacters(const QString& value);

	QTimer m_inactivityTimer;
	static constexpr int InactivityTimeoutMs = 5 * 60 * 1000;
};
