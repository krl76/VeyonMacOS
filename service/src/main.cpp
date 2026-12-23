// SPDX-FileCopyrightText: 2006-2026 Tobias Junghans <tobydox@veyon.io>
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QCoreApplication>
#include <QThread>
#include <QTimer>

#include "GitHubUpdater.h"
#include "PlatformServiceFunctions.h"
#include "VeyonConfiguration.h"
#include "VeyonServiceControl.h"

int main(int argc, char** argv)
{
	VeyonCore::setupApplicationParameters();

	QCoreApplication app(argc, argv);
	VeyonCore core(&app, VeyonCore::Component::Service, QStringLiteral("Service"));

	auto& serviceFunctions = core.platform().serviceFunctions();

#ifdef Q_OS_WIN
	QThread* updateThread = nullptr;
	if (VeyonCore::config().autoUpdateEnabled() && VeyonCore::config().autoUpdateAutoInstallService())
	{
		updateThread = new QThread();
		auto* updater = new GitHubUpdater();
		updater->setRequireSha256(true);
		updater->moveToThread(updateThread);

		auto* timer = new QTimer();
		const int intervalMs = qMax(1, VeyonCore::config().autoUpdateCheckIntervalHours()) * 3600 * 1000;
		timer->setInterval(intervalMs);
		timer->moveToThread(updateThread);

		QObject::connect(updater, &GitHubUpdater::updateAvailable, updater, [updater](const GitHubUpdater::ReleaseInfo& info) {
			vInfo() << "AutoUpdate: new release available" << info.tagName << "downloading" << info.assetName;
			updater->downloadUpdate(info);
		});
		QObject::connect(updater, &GitHubUpdater::downloadFinished, updater, [](const QString& path, const GitHubUpdater::ReleaseInfo& info) {
			vInfo() << "AutoUpdate: verified" << info.tagName << "at" << path << "- launching silent installer";
			if (GitHubUpdater::installDownloadedUpdate(path, true) == false)
			{
				vWarning() << "AutoUpdate: failed to launch silent installer";
			}
		});
		QObject::connect(updater, &GitHubUpdater::downloadFailed, updater, [](const QString& err) {
			vWarning() << "AutoUpdate: download failed:" << err;
		});
		QObject::connect(updater, &GitHubUpdater::checkFailed, updater, [](const QString& err) {
			vWarning() << "AutoUpdate: check failed:" << err;
		});
		QObject::connect(timer, &QTimer::timeout, updater, &GitHubUpdater::checkForUpdates);
		QObject::connect(updateThread, &QThread::started, updater, [updater, timer]() {
			// Wait 90s after service start so network/DNS are ready before the first check
			QTimer::singleShot(90 * 1000, updater, &GitHubUpdater::checkForUpdates);
			timer->start();
		});
		QObject::connect(updateThread, &QThread::finished, updater, &QObject::deleteLater);
		QObject::connect(updateThread, &QThread::finished, timer, &QObject::deleteLater);
		updateThread->start();
	}
#endif

	const bool ok = serviceFunctions.runAsService(VeyonServiceControl::name(),
												  [&]() { serviceFunctions.manageServerInstances(); });

#ifdef Q_OS_WIN
	if (updateThread)
	{
		updateThread->quit();
		updateThread->wait(3000);
		delete updateThread;
	}
#endif

	return ok ? 0 : -1;
}
