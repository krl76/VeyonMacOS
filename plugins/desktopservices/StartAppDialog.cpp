// SPDX-FileCopyrightText: 2004-2026 Tobias Junghans <tobydox@veyon.io>
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QPushButton>

#include "RemoteFileBrowserDialog.h"
#include "StartAppDialog.h"
#include "VeyonCore.h"

#include "ui_StartAppDialog.h"

StartAppDialog::StartAppDialog(QWidget* parent, const ComputerControlInterfaceList& interfaces) :
	QDialog(parent),
	ui(new Ui::StartAppDialog),
	m_interfaces(interfaces),
	m_apps(),
	m_remember(false),
	m_presetName()
{
	ui->setupUi(this);

	const auto darkSuffix = VeyonCore::useDarkMode() ? QStringLiteral("-dark") : QString();
	ui->browseRemoteAppButton->setIcon(QIcon(QStringLiteral(":/core/document-open%1.png").arg(darkSuffix)));
	ui->browseRemoteAppButton->setVisible(m_interfaces.isEmpty() == false);
	connect(ui->browseRemoteAppButton, &QPushButton::clicked, this, [this]() {
		RemoteFileBrowserDialog dlg(m_interfaces, RemoteFileBrowserDialog::Mode::SelectApplication, {}, this);
		if (dlg.exec() == QDialog::Accepted)
		{
			const auto appPath = dlg.selectedApplicationPath();
			if (appPath.isEmpty() == false)
			{
				const auto current = ui->appInputTextEdit->toPlainText().trimmed();
				const auto formatted = appPath.contains(QLatin1Char(' '))
										   ? QStringLiteral("\"%1\"").arg(appPath)
										   : appPath;
				ui->appInputTextEdit->setPlainText(current.isEmpty() ? formatted : current + QLatin1Char('\n') + formatted);
			}
		}
	});

	connect(ui->appInputTextEdit, &QTextEdit::textChanged, this, &StartAppDialog::validate);
	connect(ui->rememberCheckBox, &QCheckBox::toggled, this, &StartAppDialog::validate);
	connect(ui->presetNameEdit, &QLineEdit::textChanged, this, &StartAppDialog::validate);

	validate();

	ui->appInputTextEdit->setFocus();
}



StartAppDialog::~StartAppDialog()
{
	delete ui;
}



void StartAppDialog::validate()
{
	ui->buttonBox->button(QDialogButtonBox::Ok)->setEnabled(ui->appInputTextEdit->toPlainText().isEmpty() == false && (ui->rememberCheckBox->isChecked() == false || ui->presetNameEdit->text().isEmpty() == false));
}



void StartAppDialog::accept()
{
	m_apps = ui->appInputTextEdit->toPlainText();
	m_remember = ui->rememberCheckBox->isChecked();
	m_presetName = ui->presetNameEdit->text();

	QDialog::accept();
}
