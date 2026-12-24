// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "UpdateDialog.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QProgressBar>
#include <QPushButton>
#include <QTextBrowser>
#include <QVBoxLayout>

UpdateDialog::UpdateDialog(GitHubUpdater* updater,
						   const GitHubUpdater::ReleaseInfo& releaseInfo,
						   QWidget* parent) :
	QDialog(parent),
	m_updater(updater),
	m_releaseInfo(releaseInfo)
{
	const bool isRu = (QLocale().language() == QLocale::Russian);

	setAttribute(Qt::WA_DeleteOnClose, true);
	setWindowTitle(isRu ? QStringLiteral("Доступно обновление Veyon") : tr("Veyon update available"));
	resize(540, 400);

	auto* layout = new QVBoxLayout(this);
	layout->setContentsMargins(16, 16, 16, 16);
	layout->setSpacing(10);

	const QString titleText = isRu
								  ? QStringLiteral("<b>Доступна новая версия: %1</b><br/>Установлена: %2")
										.arg(m_releaseInfo.tagName, GitHubUpdater::currentVersion())
								  : tr("<b>New version available: %1</b><br/>Installed: %2")
										.arg(m_releaseInfo.tagName, GitHubUpdater::currentVersion());
	m_headerLabel = new QLabel(titleText, this);
	m_headerLabel->setWordWrap(true);
	layout->addWidget(m_headerLabel);

	m_notesView = new QTextBrowser(this);
	m_notesView->setOpenExternalLinks(true);
	m_notesView->setPlainText(m_releaseInfo.releaseNotes.isEmpty()
								  ? (isRu ? QStringLiteral("Описание изменений отсутствует.") : tr("No release notes provided."))
								  : m_releaseInfo.releaseNotes);
	layout->addWidget(m_notesView, 1);

	m_progressBar = new QProgressBar(this);
	m_progressBar->setRange(0, 100);
	m_progressBar->setValue(0);
	m_progressBar->hide();
	layout->addWidget(m_progressBar);

	m_statusLabel = new QLabel(this);
	m_statusLabel->setWordWrap(true);
	if (m_releaseInfo.assetSha256.isEmpty() == false)
	{
		m_statusLabel->setText(isRu ? QStringLiteral("Проверка целостности SHA-256 включена.")
									: tr("SHA-256 integrity verification enabled."));
	}
	layout->addWidget(m_statusLabel);

	auto* btnRow = new QHBoxLayout();
	m_openPageButton = new QPushButton(isRu ? QStringLiteral("Открыть на GitHub") : tr("Open on GitHub"), this);
	connect(m_openPageButton, &QPushButton::clicked, this, [this]() {
		if (m_releaseInfo.htmlUrl.isValid())
		{
			QDesktopServices::openUrl(m_releaseInfo.htmlUrl);
		}
	});
	btnRow->addWidget(m_openPageButton);

	btnRow->addStretch(1);

	m_closeButton = new QPushButton(isRu ? QStringLiteral("Позже") : tr("Later"), this);
	connect(m_closeButton, &QPushButton::clicked, this, [this]() {
		if (m_updater && m_updater->isBusy())
		{
			m_updater->cancel();
		}
		reject();
	});
	btnRow->addWidget(m_closeButton);

	m_installButton = new QPushButton(isRu ? QStringLiteral("Скачать и установить") : tr("Download and install"), this);
	m_installButton->setDefault(true);
	connect(m_installButton, &QPushButton::clicked, this, [this]() {
		if (m_downloadedPath.isEmpty() == false)
		{
			if (GitHubUpdater::installDownloadedUpdate(m_downloadedPath, false))
			{
#ifdef Q_OS_WIN
				QCoreApplication::quit();
#elif defined(Q_OS_MACOS)
				if (m_downloadedPath.endsWith(QStringLiteral(".pkg"), Qt::CaseInsensitive))
				{
					QCoreApplication::quit();
				}
				else
				{
					accept();
				}
#else
				accept();
#endif
			}
			return;
		}
		startDownload();
	});
	btnRow->addWidget(m_installButton);

	layout->addLayout(btnRow);

	if (m_updater)
	{
		connect(m_updater, &GitHubUpdater::downloadProgress, this, [this](qint64 received, qint64 total) {
			if (total > 0)
			{
				m_progressBar->setRange(0, 100);
				m_progressBar->setValue(static_cast<int>((received * 100) / total));
			}
			else
			{
				m_progressBar->setRange(0, 0);
			}
		});

		connect(m_updater, &GitHubUpdater::downloadFinished, this, [this, isRu](const QString& filePath, const GitHubUpdater::ReleaseInfo&) {
			m_downloadedPath = filePath;
			m_progressBar->setRange(0, 100);
			m_progressBar->setValue(100);
			m_statusLabel->setText(isRu ? QStringLiteral("Загрузка и проверка завершены. Устанавливаю обновление и перезапускаю приложение…")
										: tr("Download verified. Installing update and restarting…"));
			m_installButton->setEnabled(true);
			m_installButton->setText(isRu ? QStringLiteral("Установить") : tr("Install"));

			if (GitHubUpdater::installDownloadedUpdate(filePath, false))
			{
#ifdef Q_OS_WIN
				QCoreApplication::quit();
#elif defined(Q_OS_MACOS)
				if (filePath.endsWith(QStringLiteral(".pkg"), Qt::CaseInsensitive))
				{
					QCoreApplication::quit();
				}
				else
				{
					accept();
				}
#else
				accept();
#endif
			}
		});

		connect(m_updater, &GitHubUpdater::downloadFailed, this, [this, isRu](const QString& err) {
			m_progressBar->hide();
			m_installButton->setEnabled(true);
			m_statusLabel->setText(isRu ? QStringLiteral("Ошибка загрузки: %1").arg(err)
										: tr("Download failed: %1").arg(err));
		});
	}
}



void UpdateDialog::startDownload()
{
	if (m_updater == nullptr || m_updater->isBusy())
	{
		return;
	}

	const bool isRu = (QLocale().language() == QLocale::Russian);
	m_installButton->setEnabled(false);
	m_progressBar->show();
	m_progressBar->setRange(0, 100);
	m_progressBar->setValue(0);
	m_statusLabel->setText(isRu ? QStringLiteral("Скачивание %1…").arg(m_releaseInfo.assetName)
								: tr("Downloading %1…").arg(m_releaseInfo.assetName));

	m_updater->downloadUpdate(m_releaseInfo);
}
