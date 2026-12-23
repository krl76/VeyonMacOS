// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QDialog>

#include "GitHubUpdater.h"

class QLabel;
class QProgressBar;
class QPushButton;
class QTextBrowser;

class UpdateDialog : public QDialog
{
	Q_OBJECT
public:
	explicit UpdateDialog(GitHubUpdater* updater,
						  const GitHubUpdater::ReleaseInfo& releaseInfo,
						  QWidget* parent = nullptr);
	~UpdateDialog() override = default;

private:
	void startDownload();

	GitHubUpdater* m_updater = nullptr;
	GitHubUpdater::ReleaseInfo m_releaseInfo;

	QLabel* m_headerLabel = nullptr;
	QLabel* m_statusLabel = nullptr;
	QTextBrowser* m_notesView = nullptr;
	QProgressBar* m_progressBar = nullptr;
	QPushButton* m_installButton = nullptr;
	QPushButton* m_openPageButton = nullptr;
	QPushButton* m_closeButton = nullptr;
	QString m_downloadedPath;
};
