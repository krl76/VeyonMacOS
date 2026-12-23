// SPDX-FileCopyrightText: 2018-2026 Tobias Junghans <tobydox@veyon.io>
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>

#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QScreen>
#include <QUrl>
#include <QVBoxLayout>

#include "FileTransferController.h"
#include "FileTransferDialog.h"
#include "FileTransferListModel.h"
#include "Filesystem.h"
#include "RemoteFileBrowserDialog.h"
#include "VeyonCore.h"

#include "ui_FileTransferDialog.h"

FileTransferDialog::FileTransferDialog(FileTransferController* controller,
									   QWidget* parent,
									   const QString& initialSourceDir,
									   std::function<void(const QString&)> onSourceDirChanged) :
	QDialog(parent),
	ui(new Ui::FileTransferDialog),
	m_controller(controller),
	m_listModel(new FileTransferListModel(m_controller, this)),
	m_lastSourceDir(initialSourceDir),
	m_onSourceDirChanged(std::move(onSourceDirChanged))
{
	ui->setupUi(this);
	ui->buttonBox->button(QDialogButtonBox::Ok)->setText(tr("Start"));

	const bool isRu = (QLocale().language() == QLocale::Russian);
	const auto darkSuffix = VeyonCore::useDarkMode() ? QStringLiteral("-dark") : QString();

	ui->addFilesButton->setIcon(QIcon(QStringLiteral(":/core/document-open%1.png").arg(darkSuffix)));
	ui->addFolderButton->setIcon(QIcon(QStringLiteral(":/core/document-open%1.png").arg(darkSuffix)));
	ui->removeFilesButton->setIcon(QIcon(QStringLiteral(":/core/edit-delete.png")));

	if (isRu)
	{
		ui->addFilesButton->setText(QStringLiteral("Добавить файлы…"));
		ui->addFolderButton->setText(QStringLiteral("Добавить папку…"));
		ui->removeFilesButton->setText(QStringLiteral("Удалить"));
		ui->clearFilesButton->setText(QStringLiteral("Очистить"));
		ui->presetDestinationButton->setText(QStringLiteral("Папки ▾"));
		ui->presetDestinationButton->setToolTip(QStringLiteral("Быстрый выбор стандартной папки на компьютерах учеников"));
		ui->browseDestinationDirectoryButton->setToolTip(QStringLiteral("Выбрать папку на удалённом компьютере"));
		ui->label->setText(QStringLiteral("Папка назначения на компьютерах учеников:"));
		ui->destinationDirectoryEdit->setPlaceholderText(QStringLiteral("Относительный (Desktop/), абсолютный (C:\\TMP) или пусто — по умолчанию"));
	}
	else
	{
		ui->presetDestinationButton->setText(tr("Presets ▾"));
		ui->presetDestinationButton->setToolTip(tr("Quickly choose a standard destination folder"));
	}

	auto* presetsMenu = new QMenu(this);
	presetsMenu->addAction(isRu ? QStringLiteral("По умолчанию (Домашняя папка)") : tr("Default (Home folder)"),
						   this, [this]() { ui->destinationDirectoryEdit->clear(); });
	presetsMenu->addAction(isRu ? QStringLiteral("Рабочий стол (Desktop/)") : tr("Desktop (Desktop/)"),
						   this, [this]() { ui->destinationDirectoryEdit->setText(QStringLiteral("Desktop/")); });
	presetsMenu->addAction(isRu ? QStringLiteral("Документы (Documents/)") : tr("Documents (Documents/)"),
						   this, [this]() { ui->destinationDirectoryEdit->setText(QStringLiteral("Documents/")); });
	presetsMenu->addAction(isRu ? QStringLiteral("Загрузки (Downloads/)") : tr("Downloads (Downloads/)"),
						   this, [this]() { ui->destinationDirectoryEdit->setText(QStringLiteral("Downloads/")); });
	ui->presetDestinationButton->setMenu(presetsMenu);
	ui->presetDestinationButton->setPopupMode(QToolButton::InstantPopup);

	ui->fileListView->setModel(m_listModel);
	ui->fileListView->installEventFilter(this);

	auto* hintLayout = new QVBoxLayout(ui->fileListView->viewport());
	m_emptyHintLabel = new QLabel(
		isRu ? QStringLiteral("Перетащите сюда файлы или папки из Finder\nили нажмите «Добавить файлы…» / «Добавить папку…»")
			 : tr("Drag files or folders here\nor click \"Add files...\" / \"Add folder...\""),
		ui->fileListView->viewport());
	m_emptyHintLabel->setAlignment(Qt::AlignCenter);
	m_emptyHintLabel->setWordWrap(true);
	m_emptyHintLabel->setAttribute(Qt::WA_TransparentForMouseEvents);
	m_emptyHintLabel->setEnabled(false);
	hintLayout->addWidget(m_emptyHintLabel);

	setAcceptDrops(true);

	ui->browseDestinationDirectoryButton->setIcon(QIcon(QStringLiteral(":/core/document-open%1.png").arg(darkSuffix)));
	connect(ui->browseDestinationDirectoryButton, &QAbstractButton::clicked, this, [this]() {
		RemoteFileBrowserDialog dlg(m_controller->interfaces(),
									RemoteFileBrowserDialog::Mode::SelectDirectory,
									ui->destinationDirectoryEdit->text().trimmed(),
									this);
		if (dlg.exec() == QDialog::Accepted)
		{
			ui->destinationDirectoryEdit->setText(dlg.selectedDirectory());
		}
	});

	connect(ui->addFilesButton, &QPushButton::clicked, this, &FileTransferDialog::addFilesDialog);
	connect(ui->addFolderButton, &QPushButton::clicked, this, &FileTransferDialog::addFolderDialog);
	connect(ui->removeFilesButton, &QPushButton::clicked, this, &FileTransferDialog::removeSelectedFiles);
	connect(ui->clearFilesButton, &QPushButton::clicked, this, &FileTransferDialog::clearAllFiles);

	if (auto* selModel = ui->fileListView->selectionModel())
	{
		connect(selModel, &QItemSelectionModel::selectionChanged,
				this, &FileTransferDialog::updateButtonStates);
	}
	connect(m_controller, &FileTransferController::filesChanged,
			this, &FileTransferDialog::updateButtonStates);

	connect(m_controller, &FileTransferController::progressChanged,
			this, &FileTransferDialog::updateProgress);

	connect(m_controller, &FileTransferController::finished,
			this, &FileTransferDialog::finish);

	connect(m_controller, &FileTransferController::errorOccurred,
			this, &FileTransferDialog::reportError);

	if (m_controller->isRunning())
	{
		ui->optionsGroupBox->setDisabled(true);
		ui->filesToolbarWidget->setDisabled(true);
		ui->buttonBox->setStandardButtons(QDialogButtonBox::Cancel);
	}

	updateButtonStates();

	const auto availableSize = screen()->availableSize();
	move(availableSize.width() / 8, availableSize.height() / 8);
	resize(availableSize * 3 / 4);
}



FileTransferDialog::~FileTransferDialog()
{
	delete ui;

	delete m_listModel;
}



void FileTransferDialog::accept()
{
	if (m_controller->files().isEmpty())
	{
		return;
	}

	ui->optionsGroupBox->setDisabled(true);
	ui->filesToolbarWidget->setDisabled(true);
	ui->buttonBox->setStandardButtons(QDialogButtonBox::Cancel);

	FileTransferController::Flags flags(FileTransferController::Transfer);

	if (ui->transferAndOpenFolder->isChecked())
	{
		flags |= FileTransferController::OpenTransferFolder;
	}

	if (ui->transferAndOpenProgram->isChecked())
	{
		flags |= FileTransferController::OpenFilesInApplication;
	}

	if (ui->overwriteExistingFiles->isChecked())
	{
		flags |= FileTransferController::OverwriteExistingFiles;
	}

	// Always sync destination directory so clearing it resets back to default
	m_controller->setDestinationDirectory(ui->destinationDirectoryEdit->text().trimmed());

	m_controller->setFlags(flags);
	m_controller->start();
}



void FileTransferDialog::reject()
{
	if (m_controller->isRunning())
	{
		m_controller->stop();
	}

	QDialog::reject();
}



void FileTransferDialog::dragEnterEvent(QDragEnterEvent* event)
{
	if (m_controller->isRunning() == false && event->mimeData() && event->mimeData()->hasUrls())
	{
		event->acceptProposedAction();
	}
}



void FileTransferDialog::dropEvent(QDropEvent* event)
{
	if (m_controller->isRunning() || event->mimeData() == nullptr || event->mimeData()->hasUrls() == false)
	{
		return;
	}

	QStringList localPaths;
	for (const auto& url : event->mimeData()->urls())
	{
		if (url.isLocalFile())
		{
			localPaths.append(url.toLocalFile());
		}
	}

	if (localPaths.isEmpty() == false)
	{
		const int beforeCount = m_controller->files().size();
		m_controller->addFiles(localPaths);
		const bool droppedDir = std::any_of(localPaths.cbegin(), localPaths.cend(), [](const QString& p) {
			return QFileInfo(p).isDir();
		});
		if (droppedDir && m_controller->files().size() == beforeCount)
		{
			const bool isRu = (QLocale().language() == QLocale::Russian);
			QMessageBox::information(this,
									 isRu ? QStringLiteral("Передача файлов") : tr("File transfer"),
									 isRu ? QStringLiteral("В выбранной папке нет файлов для передачи.")
										  : tr("The selected folder does not contain any files to transfer."));
		}
		event->acceptProposedAction();
	}
}



bool FileTransferDialog::eventFilter(QObject* watched, QEvent* event)
{
	if (watched == ui->fileListView && event->type() == QEvent::KeyPress)
	{
		const auto key = static_cast<QKeyEvent*>(event)->key();
		if (key == Qt::Key_Delete || key == Qt::Key_Backspace)
		{
			removeSelectedFiles();
			return true;
		}
	}

	return QDialog::eventFilter(watched, event);
}



void FileTransferDialog::addFilesDialog()
{
	const QString startDir = m_lastSourceDir.isEmpty() ? QDir::homePath() : m_lastSourceDir;
	const auto files = QFileDialog::getOpenFileNames(this,
													 tr("Select one or more files to transfer"),
													 startDir);
	if (files.isEmpty() == false)
	{
		m_lastSourceDir = QFileInfo(files.first()).absolutePath();
		if (m_onSourceDirChanged)
		{
			m_onSourceDirChanged(m_lastSourceDir);
		}
		m_controller->addFiles(files);
	}
}



void FileTransferDialog::addFolderDialog()
{
	const QString startDir = m_lastSourceDir.isEmpty() ? QDir::homePath() : m_lastSourceDir;
	const bool isRu = (QLocale().language() == QLocale::Russian);
	const auto folder = QFileDialog::getExistingDirectory(this,
														  isRu ? QStringLiteral("Выберите папку для передачи")
															   : tr("Select a folder to transfer"),
														  startDir);
	if (folder.isEmpty() == false)
	{
		const QFileInfo fi(folder);
		m_lastSourceDir = fi.absolutePath();
		if (m_onSourceDirChanged)
		{
			m_onSourceDirChanged(m_lastSourceDir);
		}

		const int beforeCount = m_controller->files().size();
		m_controller->addFiles({folder});
		if (m_controller->files().size() == beforeCount)
		{
			QMessageBox::information(this,
									 isRu ? QStringLiteral("Передача файлов") : tr("File transfer"),
									 isRu ? QStringLiteral("В выбранной папке «%1» нет файлов для передачи.").arg(fi.fileName())
										  : tr("The selected folder \"%1\" does not contain any files to transfer.").arg(fi.fileName()));
		}
	}
}



void FileTransferDialog::removeSelectedFiles()
{
	if (auto* selModel = ui->fileListView->selectionModel())
	{
		QList<int> rows;
		const auto selected = selModel->selectedRows();
		rows.reserve(selected.size());
		for (const auto& idx : selected)
		{
			rows.append(idx.row());
		}
		m_controller->removeFilesAt(rows);
	}
}



void FileTransferDialog::clearAllFiles()
{
	if (m_controller->isRunning() == false)
	{
		m_controller->setFiles({});
	}
}



void FileTransferDialog::updateButtonStates()
{
	const bool running = m_controller->isRunning();
	const bool hasFiles = m_controller->files().isEmpty() == false;
	const bool hasSelection = ui->fileListView->selectionModel() &&
							  ui->fileListView->selectionModel()->hasSelection();

	if (auto* okBtn = ui->buttonBox->button(QDialogButtonBox::Ok))
	{
		okBtn->setEnabled(!running && hasFiles);
	}
	ui->removeFilesButton->setEnabled(!running && hasSelection);
	ui->clearFilesButton->setEnabled(!running && hasFiles);
	if (m_emptyHintLabel)
	{
		m_emptyHintLabel->setVisible(!hasFiles);
	}
}



void FileTransferDialog::finish()
{
	ui->buttonBox->setStandardButtons(QDialogButtonBox::Close);
	connect(ui->buttonBox->button(QDialogButtonBox::Close), &QPushButton::clicked,
			this, &FileTransferDialog::close);
}



void FileTransferDialog::updateProgress(int progress)
{
	ui->progressBar->setValue(progress);
}



void FileTransferDialog::reportError(const QString& message)
{
	QMessageBox::critical(this, tr("File transfer error"), message);
}
