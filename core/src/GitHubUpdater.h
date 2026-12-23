// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QObject>
#include <QString>
#include <QUrl>

#include "VeyonCore.h"

class QFile;
class QNetworkAccessManager;
class QNetworkReply;

class VEYON_CORE_EXPORT GitHubUpdater : public QObject
{
	Q_OBJECT
public:
	struct ReleaseInfo
	{
		QString tagName;
		QString version;
		QString title;
		QString releaseNotes;
		QString publishedAt;
		QUrl htmlUrl;
		QString assetName;
		QUrl assetUrl;
		QString assetSha256;
		qint64 assetSize = 0;

		bool isValid() const
		{
			return version.isEmpty() == false && assetUrl.isValid();
		}
	};

	explicit GitHubUpdater(QObject* parent = nullptr);
	~GitHubUpdater() override;

	static QString currentVersion();
	static QString defaultRepository();
	static int compareVersions(const QString& lhs, const QString& rhs);
	static QString normalizeVersion(const QString& tagOrVersion);
	static QString extractSha256FromNotes(const QString& notes, const QString& assetName);
	static QString downloadDirectory();
	static bool installDownloadedUpdate(const QString& filePath, bool silent = false);

	void setRepository(const QString& repository);
	QString repository() const
	{
		return m_repository;
	}

	void setRequireSha256(bool required)
	{
		m_requireSha256 = required;
	}

	bool isBusy() const
	{
		return m_activeReply != nullptr;
	}

public Q_SLOTS:
	void checkForUpdates();
	void downloadUpdate(const GitHubUpdater::ReleaseInfo& info);
	void cancel();

Q_SIGNALS:
	void updateAvailable(const GitHubUpdater::ReleaseInfo& info);
	void noUpdateAvailable(const QString& latestVersion);
	void checkFailed(const QString& errorMessage);
	void downloadProgress(qint64 bytesReceived, qint64 bytesTotal);
	void downloadFinished(const QString& filePath, const GitHubUpdater::ReleaseInfo& info);
	void downloadFailed(const QString& errorMessage);

private:
	void onCheckReplyFinished();
	void onDownloadReadyRead();
	void onDownloadFinished();
	void cleanupDownloadFile();

	QNetworkAccessManager* m_nam = nullptr;
	QNetworkReply* m_activeReply = nullptr;
	QFile* m_downloadFile = nullptr;
	QString m_downloadPath;
	ReleaseInfo m_downloadingRelease;
	QString m_repository;
	bool m_requireSha256 = false;
};
