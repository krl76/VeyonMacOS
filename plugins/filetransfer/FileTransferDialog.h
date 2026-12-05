// SPDX-FileCopyrightText: 2018-2026 Tobias Junghans <tobydox@veyon.io>
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>

#include <QDialog>
#include <QString>

class QLabel;

namespace Ui {
class FileTransferDialog;
}

class FileTransferController;
class FileTransferListModel;

class FileTransferDialog : public QDialog
{
	Q_OBJECT
public:
	FileTransferDialog(FileTransferController* controller,
					   QWidget* parent,
					   const QString& initialSourceDir = {},
					   std::function<void(const QString&)> onSourceDirChanged = {});
	~FileTransferDialog() override;

protected:
	bool eventFilter(QObject* watched, QEvent* event) override;

private:
	void accept() override;
	void reject() override;
	void dragEnterEvent(QDragEnterEvent* event) override;
	void dropEvent(QDropEvent* event) override;
	void finish();

	void addFilesDialog();
	void addFolderDialog();
	void removeSelectedFiles();
	void clearAllFiles();
	void updateButtonStates();

	void updateProgress(int progress);
	void reportError(const QString& message);

	Ui::FileTransferDialog* ui;

	FileTransferController* m_controller;
	FileTransferListModel* m_listModel;
	QLabel* m_emptyHintLabel{nullptr};
	QString m_lastSourceDir;
	std::function<void(const QString&)> m_onSourceDirChanged;
};
