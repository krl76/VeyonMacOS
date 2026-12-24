// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "GitHubUpdater.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>

#include "VeyonConfiguration.h"

#ifdef Q_OS_WIN
#include <windows.h>
#include <shellapi.h>
#endif

#ifndef VEYON_FORK_RELEASE
#define VEYON_FORK_RELEASE "4.11.7-macos.6"
#endif

namespace {

struct ParsedVersion
{
	int major = 0;
	int minor = 0;
	int patch = 0;
	int build = 0;
	int forkRevision = 0;
};

ParsedVersion parseVersion(const QString& raw)
{
	ParsedVersion pv;
	QString s = GitHubUpdater::normalizeVersion(raw);

	static const QRegularExpression re(
		QStringLiteral("^(\\d+)\\.(\\d+)(?:\\.(\\d+))?(?:\\.(\\d+))?(?:[-+](?:macos|win|rev|build)?\\.?(\\d+))?"),
		QRegularExpression::CaseInsensitiveOption);
	const auto m = re.match(s);
	if (m.hasMatch())
	{
		pv.major = m.captured(1).toInt();
		pv.minor = m.captured(2).toInt();
		pv.patch = m.captured(3).toInt();
		pv.build = m.captured(4).toInt();
		pv.forkRevision = m.captured(5).toInt();
	}
	return pv;
}

bool matchesPlatformAsset(const QString& name, int* outPriority)
{
	const QString lower = name.toLower();
#ifdef Q_OS_MACOS
#if defined(Q_PROCESSOR_ARM_64) || defined(__aarch64__)
	if (lower.endsWith(QStringLiteral("-macos-arm64.pkg")))
	{
		*outPriority = 10;
		return true;
	}
	if (lower.endsWith(QStringLiteral("-macos-arm64.dmg")))
	{
		*outPriority = 20;
		return true;
	}
#else
	if (lower.endsWith(QStringLiteral("-macos-x86_64.pkg")))
	{
		*outPriority = 10;
		return true;
	}
	if (lower.endsWith(QStringLiteral("-macos-x86_64.dmg")))
	{
		*outPriority = 20;
		return true;
	}
#endif
	return false;
#elif defined(Q_OS_WIN)
	if (lower.endsWith(QStringLiteral("-win64-setup.exe")))
	{
		*outPriority = 10;
		return true;
	}
	return false;
#else
	Q_UNUSED(lower)
	Q_UNUSED(outPriority)
	return false;
#endif
}

bool isValidSha256Hex(const QString& hex)
{
	static const QRegularExpression re(QStringLiteral("^[0-9a-fA-F]{64}$"));
	return re.match(hex).hasMatch();
}

} // namespace



GitHubUpdater::GitHubUpdater(QObject* parent) :
	QObject(parent),
	m_nam(new QNetworkAccessManager(this)),
	m_repository(defaultRepository())
{
}



GitHubUpdater::~GitHubUpdater()
{
	cancel();
}



QString GitHubUpdater::currentVersion()
{
	return QStringLiteral(VEYON_FORK_RELEASE);
}



QString GitHubUpdater::defaultRepository()
{
	const QString configured = VeyonCore::config().autoUpdateRepository().trimmed();
	return configured.isEmpty() ? QStringLiteral("krl76/VeyonMacOS") : configured;
}



QString GitHubUpdater::normalizeVersion(const QString& tagOrVersion)
{
	QString s = tagOrVersion.trimmed();
	if (s.startsWith(QLatin1Char('v'), Qt::CaseInsensitive))
	{
		s = s.mid(1);
	}
	return s;
}



int GitHubUpdater::compareVersions(const QString& lhs, const QString& rhs)
{
	const ParsedVersion a = parseVersion(lhs);
	const ParsedVersion b = parseVersion(rhs);

	const int fieldsA[] = {a.major, a.minor, a.patch, a.build, a.forkRevision};
	const int fieldsB[] = {b.major, b.minor, b.patch, b.build, b.forkRevision};

	for (int i = 0; i < 5; ++i)
	{
		if (fieldsA[i] < fieldsB[i])
		{
			return -1;
		}
		if (fieldsA[i] > fieldsB[i])
		{
			return 1;
		}
	}
	return 0;
}



QString GitHubUpdater::extractSha256FromNotes(const QString& notes, const QString& assetName)
{
	if (notes.isEmpty() || assetName.isEmpty())
	{
		return {};
	}

	const QString escapedName = QRegularExpression::escape(assetName);
	// Match either "<sha256>  <assetName>" or "<assetName> ... <sha256>" on the same line
	const QRegularExpression re1(QStringLiteral("([0-9a-fA-F]{64})\\s+\\*?%1").arg(escapedName));
	if (const auto m = re1.match(notes); m.hasMatch())
	{
		return m.captured(1).toLower();
	}

	const QRegularExpression re2(QStringLiteral("%1[^\\r\\n]{0,40}?([0-9a-fA-F]{64})").arg(escapedName));
	if (const auto m = re2.match(notes); m.hasMatch())
	{
		return m.captured(1).toLower();
	}

	return {};
}



QString GitHubUpdater::downloadDirectory()
{
	return QDir::cleanPath(QStandardPaths::writableLocation(QStandardPaths::TempLocation) +
						   QStringLiteral("/VeyonUpdate"));
}



bool GitHubUpdater::installDownloadedUpdate(const QString& filePath, bool silent)
{
	const QFileInfo fi(filePath);
	if (fi.exists() == false || fi.isFile() == false)
	{
		vWarning() << "GitHubUpdater: installer file does not exist:" << filePath;
		return false;
	}

	const QString expectedDir = QDir::cleanPath(downloadDirectory()) + QLatin1Char('/');
	const QString actualPath = QDir::cleanPath(fi.absoluteFilePath());
#ifdef Q_OS_WIN
	const bool insideUpdateDir = actualPath.startsWith(expectedDir, Qt::CaseInsensitive);
#else
	const bool insideUpdateDir = actualPath.startsWith(expectedDir);
#endif
	if (insideUpdateDir == false)
	{
		vWarning() << "GitHubUpdater: refusing to execute file outside update directory:" << actualPath;
		return false;
	}

#ifdef Q_OS_MACOS
	Q_UNUSED(silent)
	const QString lower = actualPath.toLower();
	if (lower.endsWith(QStringLiteral(".dmg")))
	{
		return QProcess::startDetached(QStringLiteral("/usr/bin/open"), {actualPath});
	}
	if (lower.endsWith(QStringLiteral(".pkg")) == false)
	{
		return false;
	}

	auto shellQuote = [](QString s) {
		s.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
		return QLatin1Char('\'') + s + QLatin1Char('\'');
	};
	auto appleScriptQuote = [](QString s) {
		s.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
		s.replace(QLatin1Char('"'), QStringLiteral("\\\""));
		return QLatin1Char('"') + s + QLatin1Char('"');
	};

	const QString quotedPkg = shellQuote(actualPath);
	const QString installCmd = QStringLiteral(
								   "/usr/sbin/installer -pkg %1 -target / && "
								   "(/usr/bin/xattr -dr com.apple.quarantine '/Applications/Veyon Master.app' '/Applications/Veyon Configurator.app' >/dev/null 2>&1 || true) && "
								   "/bin/rm -f %1")
								   .arg(quotedPkg);
	const QString prompt = (QLocale().language() == QLocale::Russian)
							   ? QStringLiteral("Veyon Master хочет установить скачанное обновление.")
							   : QStringLiteral("Veyon Master wants to install the downloaded update.");
	const QString osaExpr = QStringLiteral("do shell script %1 with administrator privileges with prompt %2")
								.arg(appleScriptQuote(installCmd), appleScriptQuote(prompt));
	const QString script = QStringLiteral(
							   "pid=\"$1\"; app=\"$2\"; "
							   "i=0; while kill -0 \"$pid\" 2>/dev/null && [ $i -lt 60 ]; do sleep 0.1; i=$((i+1)); done; "
							   "/usr/bin/osascript -e %1 >/dev/null 2>&1 || true; "
							   "/usr/bin/open -n \"$app\"")
							   .arg(shellQuote(osaExpr));

	return QProcess::startDetached(
		QStringLiteral("/bin/sh"),
		{QStringLiteral("-c"), script, QStringLiteral("veyon-updater"),
		 QString::number(QCoreApplication::applicationPid()),
		 QStringLiteral("/Applications/Veyon Master.app")});
#elif defined(Q_OS_WIN)
	if (actualPath.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive) == false)
	{
		return false;
	}

	const QString nativePath = QDir::toNativeSeparators(actualPath);
	if (silent)
	{
		return QProcess::startDetached(nativePath, {QStringLiteral("/S")});
	}

	const auto res = ShellExecuteW(
		nullptr,
		L"runas",
		reinterpret_cast<const wchar_t*>(nativePath.utf16()),
		L"/S",
		nullptr,
		SW_SHOWNORMAL);
	return reinterpret_cast<INT_PTR>(res) > 32;
#else
	Q_UNUSED(silent)
	return false;
#endif
}



void GitHubUpdater::setRepository(const QString& repository)
{
	const QString trimmed = repository.trimmed();
	if (trimmed.isEmpty() == false)
	{
		m_repository = trimmed;
	}
}



void GitHubUpdater::checkForUpdates()
{
	if (isBusy())
	{
		return;
	}

	const QUrl apiUrl(QStringLiteral("https://api.github.com/repos/%1/releases/latest").arg(m_repository));
	if (apiUrl.isValid() == false || apiUrl.scheme() != QStringLiteral("https"))
	{
		Q_EMIT checkFailed(tr("Invalid update repository URL."));
		return;
	}

	QNetworkRequest req(apiUrl);
	req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
	req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("VeyonMacOS/%1").arg(currentVersion()));
	req.setRawHeader("Accept", "application/vnd.github+json");
	req.setTransferTimeout(15000);

	m_activeReply = m_nam->get(req);
	connect(m_activeReply, &QNetworkReply::finished, this, &GitHubUpdater::onCheckReplyFinished);
}



void GitHubUpdater::onCheckReplyFinished()
{
	auto* reply = m_activeReply;
	m_activeReply = nullptr;
	if (reply == nullptr)
	{
		return;
	}
	reply->deleteLater();

	if (reply->error() != QNetworkReply::NoError)
	{
		Q_EMIT checkFailed(reply->errorString());
		return;
	}

	QJsonParseError parseError{};
	const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll(), &parseError);
	if (parseError.error != QJsonParseError::NoError || doc.isObject() == false)
	{
		Q_EMIT checkFailed(tr("Invalid response from GitHub Releases."));
		return;
	}

	const QJsonObject root = doc.object();
	if (root.value(QStringLiteral("draft")).toBool())
	{
		Q_EMIT noUpdateAvailable(currentVersion());
		return;
	}

	ReleaseInfo info;
	info.tagName = root.value(QStringLiteral("tag_name")).toString();
	info.version = normalizeVersion(info.tagName);
	info.title = root.value(QStringLiteral("name")).toString();
	info.releaseNotes = root.value(QStringLiteral("body")).toString();
	info.publishedAt = root.value(QStringLiteral("published_at")).toString();
	info.htmlUrl = QUrl(root.value(QStringLiteral("html_url")).toString());

	if (info.version.isEmpty())
	{
		Q_EMIT checkFailed(tr("Latest release has no version tag."));
		return;
	}

	if (compareVersions(info.version, currentVersion()) <= 0)
	{
		Q_EMIT noUpdateAvailable(info.version);
		return;
	}

	int bestPriority = 1000;
	const QJsonArray assets = root.value(QStringLiteral("assets")).toArray();
	for (const auto& item : assets)
	{
		const QJsonObject asset = item.toObject();
		const QString name = asset.value(QStringLiteral("name")).toString();
		int priority = 1000;
		if (matchesPlatformAsset(name, &priority) && priority < bestPriority)
		{
			const QUrl url(asset.value(QStringLiteral("browser_download_url")).toString());
			if (url.isValid() && url.scheme() == QStringLiteral("https"))
			{
				bestPriority = priority;
				info.assetName = name;
				info.assetUrl = url;
				info.assetSize = static_cast<qint64>(asset.value(QStringLiteral("size")).toDouble());

				const QString digest = asset.value(QStringLiteral("digest")).toString();
				if (digest.startsWith(QStringLiteral("sha256:"), Qt::CaseInsensitive))
				{
					const QString hex = digest.mid(7).trimmed().toLower();
					if (isValidSha256Hex(hex))
					{
						info.assetSha256 = hex;
					}
				}
				if (info.assetSha256.isEmpty())
				{
					info.assetSha256 = extractSha256FromNotes(info.releaseNotes, name);
				}
			}
		}
	}

	if (info.isValid() == false)
	{
		Q_EMIT noUpdateAvailable(info.version);
		return;
	}

	Q_EMIT updateAvailable(info);
}



void GitHubUpdater::downloadUpdate(const ReleaseInfo& info)
{
	if (isBusy())
	{
		return;
	}

	if (info.isValid() == false || info.assetUrl.scheme() != QStringLiteral("https"))
	{
		Q_EMIT downloadFailed(tr("Invalid update download URL."));
		return;
	}

	if (m_requireSha256 && isValidSha256Hex(info.assetSha256) == false)
	{
		Q_EMIT downloadFailed(tr("Refusing unattended update without a valid SHA-256 checksum."));
		return;
	}

	const QString dirPath = downloadDirectory();
	if (QDir().mkpath(dirPath) == false)
	{
		Q_EMIT downloadFailed(tr("Could not create temporary download directory."));
		return;
	}

	const QString safeName = QFileInfo(info.assetName).fileName();
	if (safeName.isEmpty())
	{
		Q_EMIT downloadFailed(tr("Invalid installer filename."));
		return;
	}

	m_downloadPath = QDir(dirPath).filePath(safeName);
	m_downloadingRelease = info;

	cleanupDownloadFile();
	m_downloadFile = new QFile(m_downloadPath, this);
	if (m_downloadFile->open(QIODevice::WriteOnly | QIODevice::Truncate) == false)
	{
		const QString err = m_downloadFile->errorString();
		delete m_downloadFile;
		m_downloadFile = nullptr;
		Q_EMIT downloadFailed(tr("Could not save installer: %1").arg(err));
		return;
	}

	QNetworkRequest req(info.assetUrl);
	req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
	req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("VeyonMacOS/%1").arg(currentVersion()));
	req.setTransferTimeout(120000);

	m_activeReply = m_nam->get(req);
	connect(m_activeReply, &QNetworkReply::readyRead, this, &GitHubUpdater::onDownloadReadyRead);
	connect(m_activeReply, &QNetworkReply::downloadProgress, this, &GitHubUpdater::downloadProgress);
	connect(m_activeReply, &QNetworkReply::finished, this, &GitHubUpdater::onDownloadFinished);
}



void GitHubUpdater::onDownloadReadyRead()
{
	if (m_activeReply && m_downloadFile && m_downloadFile->isOpen())
	{
		m_downloadFile->write(m_activeReply->readAll());
	}
}



void GitHubUpdater::onDownloadFinished()
{
	auto* reply = m_activeReply;
	m_activeReply = nullptr;
	if (reply == nullptr)
	{
		return;
	}
	reply->deleteLater();

	if (m_downloadFile && m_downloadFile->isOpen())
	{
		m_downloadFile->write(reply->readAll());
		m_downloadFile->flush();
		m_downloadFile->close();
	}

	if (reply->error() != QNetworkReply::NoError)
	{
		const QString err = reply->errorString();
		cleanupDownloadFile();
		Q_EMIT downloadFailed(err);
		return;
	}

	// Verify SHA-256 checksum whenever available (mandatory when m_requireSha256 is true)
	if (isValidSha256Hex(m_downloadingRelease.assetSha256))
	{
		QFile verifyFile(m_downloadPath);
		if (verifyFile.open(QIODevice::ReadOnly) == false)
		{
			cleanupDownloadFile();
			Q_EMIT downloadFailed(tr("Could not open downloaded installer for verification."));
			return;
		}
		QCryptographicHash hash(QCryptographicHash::Sha256);
		if (hash.addData(&verifyFile) == false)
		{
			cleanupDownloadFile();
			Q_EMIT downloadFailed(tr("Could not compute SHA-256 checksum of downloaded installer."));
			return;
		}
		const QString actualHash = QString::fromLatin1(hash.result().toHex()).toLower();
		if (actualHash != m_downloadingRelease.assetSha256.toLower())
		{
			cleanupDownloadFile();
			Q_EMIT downloadFailed(tr("SHA-256 verification failed! Expected %1, got %2.")
									  .arg(m_downloadingRelease.assetSha256, actualHash));
			return;
		}
	}
	else if (m_requireSha256)
	{
		cleanupDownloadFile();
		Q_EMIT downloadFailed(tr("Missing SHA-256 checksum for downloaded update."));
		return;
	}

	delete m_downloadFile;
	m_downloadFile = nullptr;

	Q_EMIT downloadFinished(m_downloadPath, m_downloadingRelease);
}



void GitHubUpdater::cleanupDownloadFile()
{
	if (m_downloadFile)
	{
		m_downloadFile->close();
		delete m_downloadFile;
		m_downloadFile = nullptr;
	}
	if (m_downloadPath.isEmpty() == false && QFile::exists(m_downloadPath))
	{
		QFile::remove(m_downloadPath);
	}
}



void GitHubUpdater::cancel()
{
	if (m_activeReply)
	{
		auto* reply = m_activeReply;
		m_activeReply = nullptr;
		reply->disconnect(this);
		reply->abort();
		reply->deleteLater();
	}
	cleanupDownloadFile();
}
