// SPDX-FileCopyrightText: 2010-2026 Tobias Junghans <tobydox@veyon.io>
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QActionGroup>
#include <QCheckBox>
#include <QCloseEvent>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QScrollBar>
#include <QShortcut>
#include <QSettings>
#include <QTimer>
#include <QVBoxLayout>

#include "AboutDialog.h"
#include "Configuration/JsonStore.h"
#include "Configuration/UiMapping.h"
#include "ConfigurationManager.h"
#include "ConfigurationPagePluginInterface.h"
#include "MainWindow.h"
#include "PlatformFilesystemFunctions.h"
#include "PluginManager.h"
#include "VeyonConfiguration.h"

#include "ui_MainWindow.h"


MainWindow::MainWindow(QWidget* parent) :
	QMainWindow(parent),
	ui(new Ui::MainWindow),
	m_configChanged(false)
{
	ui->setupUi(this);

	setWindowTitle(tr("Veyon Configurator %1").arg(VeyonCore::versionString()));

	loadConfigurationPagePlugins();

	// reset all widget's values to current configuration
	reset(true);

	// if local configuration is incomplete, re-enable the apply button
	if (VeyonConfiguration().data().size() < VeyonCore::config().data().size())
	{
		configurationChanged();
	}

	const auto pages = findChildren<ConfigurationPage*>();
	for (auto page : pages)
	{
		page->connectWidgetsToProperties();
		connect(page, &ConfigurationPage::widgetsChanged, this, &MainWindow::updateView);
	}

	connect(ui->buttonBox, &QDialogButtonBox::clicked, this, &MainWindow::resetOrApply);

	// Ctrl+S applies the configuration - use a separate shortcut so the button keeps its mnemonic;
	// click() does nothing while the apply button is disabled
	auto applyButton = ui->buttonBox->button(QDialogButtonBox::Apply);
	auto applyShortcut = new QShortcut(QKeySequence::Save, this);
	connect(applyShortcut, &QShortcut::activated, applyButton, &QAbstractButton::click);
	applyButton->setToolTip(tr("Apply configuration (%1)").arg(applyShortcut->key().toString(QKeySequence::NativeText)));

	connect(ui->actionLoadSettings, &QAction::triggered, this, &MainWindow::loadSettingsFromFile);
	connect(ui->actionSaveSettings, &QAction::triggered, this, &MainWindow::saveSettingsToFile);

	auto viewModeGroup = new QActionGroup(this);
	viewModeGroup->addAction(ui->viewModeStandard);
	viewModeGroup->addAction(ui->viewModeAdvanced);
	viewModeGroup->setExclusive(true);
	ui->viewModeStandard->setChecked(true);

	connect(viewModeGroup, &QActionGroup::triggered, this, &MainWindow::updateView);

	connect(ui->actionAboutQt, &QAction::triggered, QApplication::instance(), &QApplication::aboutQt);

	auto* quickStartAction = new QAction(
		QLocale().language() == QLocale::Russian ? QStringLiteral("Быстрый старт...") : tr("Quick Start Guide..."),
		this);
	connect(quickStartAction, &QAction::triggered, this, [this]() { showQuickStartGuide(false); });
	ui->menu_Help->insertAction(ui->actionAboutVeyon, quickStartAction);
	ui->menu_Help->insertSeparator(ui->actionAboutVeyon);

	connect(&VeyonCore::config(), &VeyonConfiguration::configurationChanged, this, &MainWindow::configurationChanged);

	connect(ui->configPages, &QStackedWidget::currentChanged, this, [this]() {
		updateSizes();
		QTimer::singleShot(0, this, &MainWindow::updateSizes);
	});

	const int initialWidth = qMax(980, ui->pageSelector->width() + ui->generalConfigurationPage->minimumSizeHint().width() + 80);
	const int initialHeight = qMax(660, ui->generalConfigurationPage->minimumSizeHint().height() + 40);
	resize(initialWidth, initialHeight);

	updateView();

#ifdef Q_OS_MACOS
	QTimer::singleShot(150, this, [this]() { showQuickStartGuide(true); });
#endif
}



MainWindow::~MainWindow()
{
	delete ui;
}



void MainWindow::reset(bool onlyUI)
{
	if (onlyUI == false)
	{
		VeyonCore::config().clear();
		VeyonCore::config().reloadFromStore();
	}

	const auto pages = findChildren<ConfigurationPage*>();
	for (auto page : pages)
	{
		page->resetWidgets();
	}

	ui->buttonBox->setEnabled(false);
	m_configChanged = false;
}



void MainWindow::apply()
{
	const auto showError = [this](const ConfigurationManager& configurationManager) {
		vCritical() << configurationManager.errorString().toUtf8().constData();

		QMessageBox::critical(this, tr("Veyon Configurator"), configurationManager.errorString());
	};

	ConfigurationManager configurationManager;
	if (configurationManager.saveConfiguration())
	{
		if (configurationManager.applyConfiguration() == false)
		{
			showError(configurationManager);
		}

		const auto pages = findChildren<ConfigurationPage*>();
		for (auto page : pages)
		{
			page->applyConfiguration();
		}

		ui->buttonBox->setEnabled(false);
		m_configChanged = false;
	}
	else
	{
		showError(configurationManager);
	}
}



void MainWindow::resizeEvent(QResizeEvent* event)
{
	QMainWindow::resizeEvent(event);

	updateSizes();
}



void MainWindow::configurationChanged()
{
	ui->buttonBox->setEnabled(true);
	m_configChanged = true;
}



void MainWindow::resetOrApply(QAbstractButton* btn)
{
	if (ui->buttonBox->standardButton(btn) & QDialogButtonBox::Apply)
	{
		apply();
	}
	else if (ui->buttonBox->standardButton(btn) & QDialogButtonBox::Reset)
	{
		reset();
	}
}



void MainWindow::loadSettingsFromFile()
{
	QString fileName = QFileDialog::getOpenFileName(this, tr("Load settings from file"),
													QDir::homePath(), tr("JSON files (*.json)"));
	if (!fileName.isEmpty())
	{
		// check file before loading it since JsonStore::load() only logs errors
		QFile jsonFile(fileName);
		if (jsonFile.open(QFile::ReadOnly) == false)
		{
			QMessageBox::critical(this, tr("Load settings from file"),
								  tr("Could not open the file %1 for reading: %2").arg(fileName, jsonFile.errorString()));
			return;
		}

		QJsonParseError parseError{};
		const auto jsonDocument = QJsonDocument::fromJson(jsonFile.readAll(), &parseError);
		jsonFile.close();

		if (parseError.error != QJsonParseError::NoError || jsonDocument.isObject() == false)
		{
			auto message = tr("The file %1 does not contain valid settings.").arg(fileName);
			if (parseError.error != QJsonParseError::NoError)
			{
				message += QLatin1Char('\n') + parseError.errorString();
			}
			QMessageBox::critical(this, tr("Load settings from file"), message);
			return;
		}

		// write current configuration to output file
		Configuration::JsonStore(Configuration::JsonStore::Scope::System, fileName).load(&VeyonCore::config());
		reset(true);
		configurationChanged(); // give user a chance to apply possible changes
	}
}



void MainWindow::saveSettingsToFile()
{
	QString fileName = QFileDialog::getSaveFileName(this, tr("Save settings to file"),
													QDir::homePath(), tr("JSON files (*.json)"));
	if (!fileName.isEmpty())
	{
		if (!fileName.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive))
		{
			fileName += QStringLiteral(".json");
		}

		// check file before writing to it since JsonStore::flush() only logs errors - don't truncate
		// an existing file here
		QFile outputFile(fileName);
		if (outputFile.open(QFile::WriteOnly | QFile::Append) == false)
		{
			QMessageBox::critical(this, tr("Save settings to file"),
								  tr("Could not open the file %1 for writing: %2").arg(fileName, outputFile.errorString()));
			return;
		}
		outputFile.close();

		bool configChangedPrevious = m_configChanged;

		// write current configuration to output file
		Configuration::JsonStore(Configuration::JsonStore::Scope::System, fileName).flush(&VeyonCore::config());

		m_configChanged = configChangedPrevious;
		ui->buttonBox->setEnabled(m_configChanged);

		// verify the written file to also report errors while writing (e.g. disk full)
		QJsonParseError parseError{};
		if (outputFile.open(QFile::ReadOnly) == false ||
			QJsonDocument::fromJson(outputFile.readAll(), &parseError).isObject() == false ||
			parseError.error != QJsonParseError::NoError)
		{
			QMessageBox::critical(this, tr("Save settings to file"),
								  tr("Could not write the settings to the file %1.").arg(fileName));
		}
	}
}



void MainWindow::resetConfiguration()
{
	if (QMessageBox::warning(this, tr("Reset configuration"),
							 tr("Do you really want to reset the local configuration and revert "
								"all settings to their defaults?"),
							 QMessageBox::Yes | QMessageBox::No, QMessageBox::No) ==
		QMessageBox::Yes)
	{
		ConfigurationManager().clearConfiguration();
		reset(false);
	}
}



void MainWindow::aboutVeyon()
{
	AboutDialog(this).exec();
}



void MainWindow::showQuickStartGuide(bool onlyIfFirstRun)
{
	const auto statePath = VeyonCore::platform().filesystemFunctions().personalAppDataPath() + QStringLiteral("/ConfiguratorUi.ini");
	QSettings uiState(statePath, QSettings::IniFormat);

	if (onlyIfFirstRun && uiState.value(QStringLiteral("QuickStartShown"), false).toBool())
	{
		return;
	}

	const bool isRu = (QLocale().language() == QLocale::Russian);

	QDialog dialog(this);
	dialog.setWindowTitle(isRu ? QStringLiteral("Быстрый старт — Veyon для macOS")
							   : QStringLiteral("Quick Start — Veyon for macOS"));
	dialog.setMinimumWidth(520);

	auto* layout = new QVBoxLayout(&dialog);
	layout->setSpacing(12);
	layout->setContentsMargins(20, 18, 20, 16);

	auto* titleLabel = new QLabel(
		isRu ? QStringLiteral("<h2 style='margin:0; color:#0AAEE3;'>Быстрая настройка класса (macOS ↔ Windows)</h2>")
			 : QStringLiteral("<h2 style='margin:0; color:#0AAEE3;'>Quick Classroom Setup (macOS ↔ Windows)</h2>"),
		&dialog);
	layout->addWidget(titleLabel);

	auto* bodyLabel = new QLabel(&dialog);
	bodyLabel->setWordWrap(true);
	bodyLabel->setTextFormat(Qt::RichText);
	bodyLabel->setText(isRu
		? QStringLiteral(
			"<p>Чтобы подключить учебные Windows-компьютеры к этому Mac, выполните 4 шага:</p>"
			"<ol style='margin-top:6px; margin-bottom:8px; padding-left:20px;'>"
			"<li style='margin-bottom:8px;'><b>Включите аутентификацию по ключу:</b><br>"
			"Откройте раздел <b>Главное → Аутентификация</b> и выберите <i>«Аутентификация по файлу ключа»</i>.</li>"
			"<li style='margin-bottom:8px;'><b>Создайте и передайте ключ на Windows:</b><br>"
			"В разделе <b>Ключи аутентификации</b> нажмите <i>«Создать пару ключей»</i>, затем выделите <b>открытый (public)</b> ключ и нажмите <i>«Экспортировать ключ»</i>.<br>"
			"На каждом учебном Windows-ПК в Veyon Configurator выберите аутентификацию по ключу и импортируйте этот <code>*_public_key.pem</code> файл.</li>"
			"<li style='margin-bottom:8px;'><b>Найдите компьютеры в сети:</b><br>"
			"Перейдите в <b>Места и компьютеры</b>, нажмите <b>«Найти в сети...»</b>, отметьте найденные ПК и нажмите <b>Apply</b> внизу окна.</li>"
			"<li><b>Запустите Veyon Master:</b><br>"
			"Откройте <b>Veyon Master</b> из папки Программы (при первом запросе macOS разрешите доступ к <i>Локальной сети</i>).</li>"
			"</ol>"
			"<p style='opacity:0.8;'><i>Эту инструкцию всегда можно открыть снова через меню <b>Справка → Быстрый старт...</b></i></p>")
		: QStringLiteral(
			"<p>Follow these 4 steps to connect Windows/Linux student computers to this Mac:</p>"
			"<ol style='margin-top:6px; margin-bottom:8px; padding-left:20px;'>"
			"<li style='margin-bottom:8px;'><b>Enable Key File Authentication:</b><br>"
			"Go to <b>General → Authentication</b> and choose <i>Key file authentication</i>.</li>"
			"<li style='margin-bottom:8px;'><b>Create &amp; share your public key:</b><br>"
			"Open <b>Authentication keys</b>, click <i>Create key pair</i>, then select the <b>public</b> key and click <i>Export key</i>.<br>"
			"On each student Windows PC, open Veyon Configurator, select Key file authentication, and import the exported <code>*_public_key.pem</code> file.</li>"
			"<li style='margin-bottom:8px;'><b>Discover classroom computers:</b><br>"
			"Open <b>Locations &amp; computers</b>, click <b>Scan network...</b>, select your student PCs, and click <b>Apply</b>.</li>"
			"<li><b>Launch Veyon Master:</b><br>"
			"Open <b>Veyon Master</b> from Applications (click <i>Allow</i> when macOS asks for <i>Local Network</i> permission).</li>"
			"</ol>"
			"<p style='opacity:0.8;'><i>You can reopen this guide anytime via <b>Help → Quick Start Guide...</b></i></p>"));
	layout->addWidget(bodyLabel);

	auto* dontShowAgain = new QCheckBox(
		isRu ? QStringLiteral("Больше не показывать при запуске")
			 : QStringLiteral("Don't show again on startup"),
		&dialog);
	dontShowAgain->setChecked(true);
	layout->addWidget(dontShowAgain);

	auto* buttons = new QDialogButtonBox(&dialog);
	auto* okButton = buttons->addButton(isRu ? QStringLiteral("Понятно") : QStringLiteral("Got it"), QDialogButtonBox::AcceptRole);
	okButton->setDefault(true);
	connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	layout->addWidget(buttons);

	dialog.exec();

	if (dontShowAgain->isChecked())
	{
		QDir().mkpath(VeyonCore::platform().filesystemFunctions().personalAppDataPath());
		uiState.setValue(QStringLiteral("QuickStartShown"), true);
	}
}



void MainWindow::updateSizes()
{
	auto* current = ui->configPages->currentWidget();
	for (int i = 0; i < ui->configPages->count(); ++i)
	{
		auto* page = ui->configPages->widget(i);
		const bool isCurrent = (page == current);
		page->setSizePolicy(QSizePolicy::Expanding, isCurrent ? QSizePolicy::Expanding : QSizePolicy::Ignored);
		if (isCurrent)
		{
			page->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
		}
		else
		{
			page->setMaximumSize(0, 0);
		}
	}

	if (current)
	{
		current->adjustSize();
		const int viewportWidth = ui->scrollArea->viewport()->width();
		const int viewportHeight = ui->scrollArea->viewport()->height();
		const int verticalMargins = ui->scrollAreaWidgetContents->layout()
			? ui->scrollAreaWidgetContents->layout()->contentsMargins().top() +
			  ui->scrollAreaWidgetContents->layout()->contentsMargins().bottom()
			: 20;
		const int availableHeight = qMax(0, viewportHeight - verticalMargins);
		const int neededHeight = current->minimumSizeHint().height();
		const int targetHeight = qMax(neededHeight, availableHeight);

		ui->configPages->setMinimumSize(0, targetHeight);
		ui->configPages->setMaximumHeight(targetHeight);
		ui->scrollAreaWidgetContents->setMinimumWidth(viewportWidth);
		ui->scrollAreaWidgetContents->adjustSize();
	}
}



void MainWindow::updateView()
{
	if (ui->viewModeAdvanced->isChecked())
	{
		switchToAdvancedView();
	}
	else
	{
		switchToStandardView();
	}

	QTimer::singleShot(0, this, &MainWindow::updateSizes);
}



void MainWindow::switchToStandardView()
{
	const auto widgets = findChildren<QWidget*>();

	// hide widgets with advanced property flag
	for (auto widget : widgets)
	{
		const auto flags = Configuration::UiMapping::flags(widget);
		if (flags & Configuration::Property::Flag::Hidden)
		{
			widget->hide();
		}
		else if (flags & Configuration::Property::Flag::Advanced)
		{
			widget->hide();
		}
	}

	// hide page selector items for advanced pages
	for (int i = 0; i < ui->pageSelector->count(); ++i)
	{
		auto item = ui->pageSelector->item(i);
		auto page = item->data(Qt::UserRole).value<ConfigurationPage*>();
		if (page)
		{
			const auto flags = Configuration::UiMapping::flags(page);

			ui->pageSelector->setRowHidden(i, flags & Configuration::Property::Flag::Advanced);
			ui->configPages->widget(i)->setVisible(i == ui->pageSelector->currentRow());
			if (flags & Configuration::Property::Flag::Advanced &&
				i == ui->pageSelector->currentRow())
			{
				ui->pageSelector->setCurrentRow(0);
			}
		}
	}
}



void MainWindow::switchToAdvancedView()
{
	const auto widgets = findChildren<QWidget*>();
	for (auto widget : widgets)
	{
		const auto flags = Configuration::UiMapping::flags(widget);
		if (flags & Configuration::Property::Flag::Advanced)
		{
			widget->show();
		}
	}

	for (int i = 0; i < ui->pageSelector->count(); ++i)
	{
		ui->pageSelector->setRowHidden(i, false);
		ui->configPages->widget(i)->setVisible(i == ui->pageSelector->currentRow());
	}
}



void MainWindow::loadConfigurationPagePlugins()
{
	for (auto pluginObject : std::as_const(VeyonCore::pluginManager().pluginObjects()))
	{
		auto pluginInterface = qobject_cast<PluginInterface*>(pluginObject);
		auto configurationPagePluginInterface = qobject_cast<ConfigurationPagePluginInterface*>(pluginObject);

		if (pluginInterface && configurationPagePluginInterface)
		{
			auto page = configurationPagePluginInterface->createConfigurationPage();
			if (page)
			{
				ui->configPages->addWidget(page);

				auto item = new QListWidgetItem(page->windowIcon(), page->windowTitle());
				item->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
				item->setData(Qt::UserRole, QVariant::fromValue(page));
				ui->pageSelector->addItem(item);
			}
		}
	}

	// adjust minimum size
	ui->pageSelector->setMinimumSize(ui->pageSelector->sizeHintForColumn(0) + 3 * ui->pageSelector->spacing(),
									 ui->pageSelector->minimumHeight());
}



void MainWindow::closeEvent(QCloseEvent* closeEvent)
{
	if (m_configChanged &&
		QMessageBox::question(this, tr("Unsaved settings"),
							  tr("There are unsaved settings. "
								 "Quit anyway?"),
							  QMessageBox::Yes | QMessageBox::No) !=
			QMessageBox::Yes)
	{
		closeEvent->ignore();
		return;
	}

	closeEvent->accept();
	QMainWindow::closeEvent(closeEvent);
}
