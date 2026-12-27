// SPDX-FileCopyrightText: 2017-2026 Tobias Junghans <tobydox@veyon.io>
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QCoreApplication>
#include <QDesktopServices>
#include <QKeyEvent>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QToolButton>
#include <QUrl>

#include "ComputerControlInterface.h"
#include "DesktopServicesConfigurationPage.h"
#include "DesktopServicesFeaturePlugin.h"
#include "FeatureWorkerManager.h"
#include "ObjectManager.h"
#include "OpenWebsiteDialog.h"
#include "PlatformCoreFunctions.h"
#include "PlatformUserFunctions.h"
#include "StartAppDialog.h"
#include "VeyonConfiguration.h"
#include "VeyonMasterInterface.h"
#include "VeyonServerInterface.h"


DesktopServicesFeaturePlugin::DesktopServicesFeaturePlugin(QObject* parent) :
	QObject(parent),
	m_configuration(&VeyonCore::config()),
	m_startAppFeature(QStringLiteral("StartApp"),
					  Feature::Flag::Action | Feature::Flag::AllComponents,
					  Feature::Uid("da9ca56a-b2ad-4fff-8f8a-929b2927b442"),
					  Feature::Uid(),
					  tr("Start application"), {},
					  tr("Click this button to start an application on all computers."),
					  QStringLiteral(":/desktopservices/preferences-desktop-launch-feedback.png")),
	m_openWebsiteFeature(QStringLiteral("OpenWebsite"),
						 Feature::Flag::Action | Feature::Flag::AllComponents,
						 Feature::Uid("8a11a75d-b3db-48b6-b9cb-f8422ddd5b0c"),
						 Feature::Uid(),
						 tr("Open website"), {},
						 tr("Click this button to open a website on all computers."),
						 QStringLiteral(":/desktopservices/internet-web-browser.png")),
	m_closeAllAppsFeature(QStringLiteral("CloseAllApps"),
						  Feature::Flag::Action | Feature::Flag::Master,
						  Feature::Uid("c7a4f3b2-91e8-4d6f-a52c-8e3b1f0d9471"),
						  Feature::Uid(),
						  QLocale().language() == QLocale::Russian ? QStringLiteral("Закрыть приложения") : tr("Close apps"), {},
						  QLocale().language() == QLocale::Russian
							  ? QStringLiteral("Закрыть все открытые приложения на выбранных или всех компьютерах.")
							  : tr("Click this button to close all open applications on all or selected computers."),
						  QStringLiteral(":/desktopservices/close-all-apps.png")),
	m_closeAllAppsGracefulFeature(QStringLiteral("CloseAllAppsGraceful"),
								  Feature::Flag::Action | Feature::Flag::Master,
								  Feature::Uid("4f92e1a6-5c38-4b7d-9a14-2e6d8c0f3518"),
								  m_closeAllAppsFeature.uid(),
								  QLocale().language() == QLocale::Russian ? QStringLiteral("Закрыть все (мягко)") : tr("Close all (graceful)"), {},
								  QLocale().language() == QLocale::Russian
									  ? QStringLiteral("Отправить стандартную команду закрытия всем окнам и папкам Проводника (позволяет сохранить изменения).")
									  : tr("Ask all open windows and Explorer folders to close normally so unsaved work can be saved."),
								  QStringLiteral(":/desktopservices/close-all-apps.png")),
	m_closeAllAppsForceFeature(QStringLiteral("CloseAllAppsForce"),
							   Feature::Flag::Action | Feature::Flag::Master,
							   Feature::Uid("b3d8a7e4-16f2-4c9a-8b50-7f1e4d2c6893"),
							   m_closeAllAppsFeature.uid(),
							   QLocale().language() == QLocale::Russian ? QStringLiteral("Закрыть все (принудительно)") : tr("Close all (force)"), {},
							   QLocale().language() == QLocale::Russian
								   ? QStringLiteral("Мягко закрыть все окна, подождать 1,2 с и принудительно завершить оставшиеся приложения.")
								   : tr("Close all open windows, wait 1.2 seconds, then force-terminate any remaining applications."),
							   QStringLiteral(":/desktopservices/close-all-apps.png")),
	m_features({m_startAppFeature, m_openWebsiteFeature, m_closeAllAppsFeature,
				m_closeAllAppsGracefulFeature, m_closeAllAppsForceFeature})
{
	connect(VeyonCore::instance(), &VeyonCore::applicationLoaded,
			this, &DesktopServicesFeaturePlugin::updateFeatures);
}



void DesktopServicesFeaturePlugin::upgrade(const QVersionNumber& oldVersion)
{
	if (oldVersion < QVersionNumber(2, 0) &&
		m_configuration.legacyPredefinedPrograms().isEmpty() == false)
	{
		m_configuration.setPredefinedApplications(m_configuration.legacyPredefinedPrograms());
	}
}



bool DesktopServicesFeaturePlugin::controlFeature(Feature::Uid featureUid, Operation operation, const QVariantMap& arguments,
												  const ComputerControlInterfaceList& computerControlInterfaces)
{
	if (operation != Operation::Start)
	{
		return false;
	}

	if (featureUid == m_startAppFeature.uid())
	{
		const auto apps = arguments.value(argToString(Argument::Applications)).toStringList();

		sendFeatureMessage(FeatureMessage{featureUid, FeatureMessage::Command::Default}
							   .addArgument(Argument::Applications, apps),
						   computerControlInterfaces);

		return true;
	}

	if (featureUid == m_openWebsiteFeature.uid())
	{
		const auto websites = arguments.value(argToString(Argument::WebsiteUrls)).toStringList();

		sendFeatureMessage(FeatureMessage{featureUid, FeatureMessage::Command::Default}
							   .addArgument(Argument::WebsiteUrls, websites),
						   computerControlInterfaces);

		return true;
	}

	if (featureUid == m_closeAllAppsFeature.uid() ||
		featureUid == m_closeAllAppsGracefulFeature.uid() ||
		featureUid == m_closeAllAppsForceFeature.uid())
	{
		const bool force = (featureUid == m_closeAllAppsForceFeature.uid());
		sendFeatureMessage(FeatureMessage{m_startAppFeature.uid(), FeatureMessage::Command::Default}
							   .addArgument(Argument::Applications, QStringList{closeAllAppsCommand(force)}),
						   computerControlInterfaces);

		return true;
	}

	return false;
}



bool DesktopServicesFeaturePlugin::startFeature(VeyonMasterInterface& master, const Feature& feature,
												const ComputerControlInterfaceList& computerControlInterfaces)
{
	if (feature == m_startAppFeature)
	{
		executeStartAppDialog(master, computerControlInterfaces);
	}
	else if (feature == m_openWebsiteFeature)
	{
		executeOpenWebsiteDialog(master, computerControlInterfaces);
	}
	else if (feature == m_closeAllAppsFeature || feature == m_closeAllAppsGracefulFeature)
	{
		closeAllApps(false, master, computerControlInterfaces);
	}
	else if (feature == m_closeAllAppsForceFeature)
	{
		closeAllApps(true, master, computerControlInterfaces);
	}
	else if (m_predefinedAppsFeatures.contains(feature))
	{
		sendFeatureMessage(FeatureMessage(m_startAppFeature.uid(), FeatureMessage::Command::Default).addArgument(Argument::Applications, predefinedServicePath(feature.uid())),
						   computerControlInterfaces);
	}
	else if (m_predefinedWebsitesFeatures.contains(feature))
	{
		sendFeatureMessage(FeatureMessage(m_openWebsiteFeature.uid(), FeatureMessage::Command::Default).addArgument(Argument::WebsiteUrls, predefinedServicePath(feature.uid())),
						   computerControlInterfaces);
	}
	else
	{
		return false;
	}

	return true;
}



bool DesktopServicesFeaturePlugin::handleFeatureMessage(VeyonServerInterface& server,
														const MessageContext& messageContext,
														const FeatureMessage& message)
{
	Q_UNUSED(messageContext)

	if (message.featureUid() == m_startAppFeature.uid())
	{
		const auto apps = message.argument(Argument::Applications).toStringList();
		for (const auto& app : apps)
		{
			runApplicationAsUser(app);
		}
	}
	else if (message.featureUid() == m_openWebsiteFeature.uid())
	{
		// forward message to worker running with user privileges
		server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(message);
	}
	else
	{
		return false;
	}

	return true;
}



bool DesktopServicesFeaturePlugin::handleFeatureMessage(VeyonWorkerInterface& worker, const FeatureMessage& message)
{
	Q_UNUSED(worker)

	if (message.featureUid() == m_openWebsiteFeature.uid())
	{
		// a list (master, controlFeature()) or a single string (predefined websites)
		const auto websites = message.argument(Argument::WebsiteUrls).toStringList();
		for (const auto& website : websites)
		{
			openWebsite(website);
		}
		QCoreApplication::quit();
		return true;
	}

	return false;
}



ConfigurationPage* DesktopServicesFeaturePlugin::createConfigurationPage()
{
	return new DesktopServicesConfigurationPage(m_configuration);
}



bool DesktopServicesFeaturePlugin::eventFilter(QObject* object, QEvent* event)
{
	auto menu = qobject_cast<QMenu*>(object);
	auto master = VeyonCore::instance()->findChild<VeyonMasterInterface*>();

	if (master != nullptr &&
		menu != nullptr &&
		menu->activeAction() != nullptr &&
		event->type() == QEvent::KeyPress &&
		static_cast<QKeyEvent*>(event)->key() == Qt::Key_Delete)
	{
		DesktopServicesConfiguration userConfig(master->userConfigurationObject());

		if (menu->objectName() == m_startAppFeature.name())
		{
			ObjectManager<DesktopServiceObject> objectManager(userConfig.predefinedApplications());
			objectManager.remove(DesktopServiceObject::Uid(menu->activeAction()->objectName()));
			userConfig.setPredefinedApplications(objectManager.objects());
		}
		else if (menu->objectName() == m_openWebsiteFeature.name())
		{
			ObjectManager<DesktopServiceObject> objectManager(userConfig.predefinedWebsites());
			objectManager.remove(DesktopServiceObject::Uid(menu->activeAction()->objectName()));
			userConfig.setPredefinedWebsites(objectManager.objects());
		}

		userConfig.flushStore();

		QTimer::singleShot(0, this, &DesktopServicesFeaturePlugin::updateFeatures);
		QTimer::singleShot(0, this, [=, this]() { openMenu(menu->objectName()); });

		return true;
	}

	return QObject::eventFilter(object, event);
}



void DesktopServicesFeaturePlugin::updateFeatures()
{
	updatePredefinedApplicationFeatures();
	updatePredefinedWebsiteFeatures();

	m_features = FeatureList({m_startAppFeature, m_openWebsiteFeature, m_closeAllAppsFeature,
							  m_closeAllAppsGracefulFeature, m_closeAllAppsForceFeature}) +
		m_predefinedAppsFeatures + m_predefinedWebsitesFeatures;

	auto master = VeyonCore::instance()->findChild<VeyonMasterInterface*>();
	if (master)
	{
		master->reloadSubFeatures();

		auto startAppButton = master->mainWindow()->findChild<QToolButton*>(m_startAppFeature.name());
		if (startAppButton && startAppButton->menu())
		{
			startAppButton->menu()->installEventFilter(this);
		}

		auto openWebsiteButton = master->mainWindow()->findChild<QToolButton*>(m_openWebsiteFeature.name());
		if (openWebsiteButton && openWebsiteButton->menu())
		{
			openWebsiteButton->menu()->installEventFilter(this);
		}
	}
}



void DesktopServicesFeaturePlugin::openMenu(const QString& objectName)
{
	auto master = VeyonCore::instance()->findChild<VeyonMasterInterface*>();
	if (master)
	{
		auto button = master->mainWindow()->findChild<QToolButton*>(objectName);
		if (button && button->menu())
		{
			button->showMenu();
		}
	}
}



void DesktopServicesFeaturePlugin::executeStartAppDialog(VeyonMasterInterface& master,
														 const ComputerControlInterfaceList& computerControlInterfaces)
{
	StartAppDialog startAppDialog(master.mainWindow(), computerControlInterfaces);

	if (startAppDialog.exec() == QDialog::Accepted)
	{
		startApp(startAppDialog.apps(),
				 startAppDialog.remember() ? startAppDialog.presetName() : QString{},
				 master, computerControlInterfaces);
	}
}



void DesktopServicesFeaturePlugin::startApp(const QString& app, const QString& saveItemName,
											VeyonMasterInterface& master,
											const ComputerControlInterfaceList& computerControlInterfaces)
{
	controlFeature(m_startAppFeature.uid(), Operation::Start,
				   {{argToString(Argument::Applications), app.split(QLatin1Char('\n'))}},
				   computerControlInterfaces);

	if (saveItemName.isEmpty() == false)
	{
		DesktopServicesConfiguration userConfig(master.userConfigurationObject());

		ObjectManager<DesktopServiceObject> objectManager(userConfig.predefinedApplications());
		objectManager.add(DesktopServiceObject(DesktopServiceObject::Type::Application,
											   saveItemName, app));
		userConfig.setPredefinedApplications(objectManager.objects());
		userConfig.flushStore();

		updateFeatures();
	}
}



void DesktopServicesFeaturePlugin::executeOpenWebsiteDialog(VeyonMasterInterface& master,
															const ComputerControlInterfaceList& computerControlInterfaces)
{
	OpenWebsiteDialog openWebsiteDialog(master.mainWindow());

	if (openWebsiteDialog.exec() == QDialog::Accepted)
	{
		openWebsite(openWebsiteDialog.website(),
					openWebsiteDialog.remember() ? openWebsiteDialog.presetName() : QString{},
					master, computerControlInterfaces);
	}
}



void DesktopServicesFeaturePlugin::openWebsite(const QString& website, const QString& saveItemName,
											   VeyonMasterInterface& master,
											   const ComputerControlInterfaceList& computerControlInterfaces)
{
	controlFeature(m_openWebsiteFeature.uid(), Operation::Start,
				   {{argToString(Argument::WebsiteUrls), website}},
				   computerControlInterfaces);

	if (saveItemName.isEmpty() == false)
	{
		DesktopServicesConfiguration userConfig(master.userConfigurationObject());

		ObjectManager<DesktopServiceObject> objectManager(userConfig.predefinedWebsites());
		objectManager.add(DesktopServiceObject(DesktopServiceObject::Type::Website,
											   saveItemName, website));
		userConfig.setPredefinedWebsites(objectManager.objects());
		userConfig.flushStore();

		updateFeatures();
	}
}



void DesktopServicesFeaturePlugin::closeAllApps(bool force,
												VeyonMasterInterface& master,
												const ComputerControlInterfaceList& computerControlInterfaces)
{
	if (computerControlInterfaces.isEmpty())
	{
		return;
	}

	if (VeyonCore::config().confirmUnsafeActions())
	{
		const bool isRu = (QLocale().language() == QLocale::Russian);
		const bool all = computerControlInterfaces.size() >= master.filteredComputerControlInterfaces().size();

		QString title;
		QString text;
		if (isRu)
		{
			title = force ? QStringLiteral("Принудительное закрытие приложений")
						  : QStringLiteral("Закрытие приложений");
			const QString target = all
				? QStringLiteral("на <b>ВСЕХ</b> компьютерах")
				: QStringLiteral("на выбранных компьютерах (%1)").arg(computerControlInterfaces.size());
			text = force
				? QStringLiteral("Принудительно закрыть все открытые приложения %1?<br>Несохранённые данные могут быть потеряны.").arg(target)
				: QStringLiteral("Закрыть все открытые приложения %1?").arg(target);
		}
		else
		{
			title = force ? tr("Confirm force close applications") : tr("Confirm close applications");
			const QString target = all
				? tr("on <b>ALL</b> computers")
				: tr("on the selected computers (%1)").arg(computerControlInterfaces.size());
			text = force
				? tr("Force-close all open applications %1?<br>Unsaved work may be lost.").arg(target)
				: tr("Close all open applications %1?").arg(target);
		}

		if (QMessageBox::question(master.mainWindow(), title, text) != QMessageBox::Yes)
		{
			return;
		}
	}

	controlFeature(force ? m_closeAllAppsForceFeature.uid() : m_closeAllAppsGracefulFeature.uid(),
				   Operation::Start, {}, computerControlInterfaces);
}



QString DesktopServicesFeaturePlugin::closeAllAppsCommand(bool force)
{
	// Sent over the standard StartApp wire protocol so official upstream Veyon 4.x
	// Windows student PCs execute it without requiring any client-side update.
	// Uses plain readable PowerShell (no -EncodedCommand) and single quotes only so
	// CommandLineToArgvW and DesktopServicesFeaturePlugin::runApplicationAsUser preserve
	// the script verbatim.
	static const QString gracefulScript = QStringLiteral(
		"$s=(Get-Process -Id $PID).SessionId;"
		"$skip=@('explorer','veyon-server','veyon-worker','veyon-service','veyon-master','veyon-configurator',"
		"'conhost','dwm','winlogon','csrss','sihost','taskhostw','ctfmon','TextInputHost',"
		"'ShellExperienceHost','StartMenuExperienceHost','SearchHost','SearchApp','LockApp');"
		"Get-Process -ErrorAction SilentlyContinue|Where-Object{"
		"$_.SessionId -eq $s -and $_.Id -ne $PID -and $_.MainWindowHandle -ne 0 -and "
		"$_.MainWindowTitle -and $skip -notcontains $_.ProcessName}|"
		"ForEach-Object{try{[void]$_.CloseMainWindow()}catch{}};"
		"try{(New-Object -ComObject Shell.Application).Windows()|ForEach-Object{try{$_.Quit()}catch{}}}catch{}");

	static const QString forceScript = QStringLiteral(
		"$s=(Get-Process -Id $PID).SessionId;"
		"$skip=@('explorer','veyon-server','veyon-worker','veyon-service','veyon-master','veyon-configurator',"
		"'conhost','dwm','winlogon','csrss','sihost','taskhostw','ctfmon','TextInputHost',"
		"'ShellExperienceHost','StartMenuExperienceHost','SearchHost','SearchApp','LockApp');"
		"$apps=@(Get-Process -ErrorAction SilentlyContinue|Where-Object{"
		"$_.SessionId -eq $s -and $_.Id -ne $PID -and $_.MainWindowHandle -ne 0 -and "
		"$_.MainWindowTitle -and $skip -notcontains $_.ProcessName});"
		"$apps|ForEach-Object{try{[void]$_.CloseMainWindow()}catch{}};"
		"try{(New-Object -ComObject Shell.Application).Windows()|ForEach-Object{try{$_.Quit()}catch{}}}catch{};"
		"Start-Sleep -Milliseconds 1200;"
		"$apps|ForEach-Object{try{if(-not $_.HasExited -and $_.ProcessName -ne 'ApplicationFrameHost'){"
		"Stop-Process -Id $_.Id -Force -ErrorAction SilentlyContinue}}catch{}}");

	return QStringLiteral("powershell.exe -NoProfile -NonInteractive -WindowStyle Hidden -Command \"%1\"")
		.arg(force ? forceScript : gracefulScript);
}



void DesktopServicesFeaturePlugin::runApplicationAsUser(const QString& commandLine)
{
	vDebug() << "launching" << commandLine;

	QString program;
	QStringList parameters;

	// parse command line format "C:\Program Files\..." -foo -bar
	if (commandLine.startsWith(QLatin1Char('"')) && commandLine.count(QLatin1Char('"')) > 1)
	{
		const auto commandLineSplit = commandLine.split(QLatin1Char('"'));
		program = commandLineSplit.value(1);
		parameters = commandLine.mid(program.size() + 2).split(QLatin1Char(' '));
	}
	// parse command line format program.exe -foo -bar
	else if (commandLine.contains(QLatin1Char(' ')))
	{
		const auto commandLineSplit = commandLine.split(QLatin1Char(' '));
		program = commandLineSplit.first();
		parameters = commandLineSplit.mid(1);
	}
	else
	{
		// no arguments so use command line as program name
		program = commandLine;
	}

	VeyonCore::platform().coreFunctions().runProgramAsUser(program, parameters,
														   VeyonCore::platform().userFunctions().queryCurrentUserProperty(PlatformUserFunctions::UserProperty::LoginName),
														   VeyonCore::platform().coreFunctions().activeDesktopName());
}



bool DesktopServicesFeaturePlugin::openWebsite(const QString& urlString)
{
	QUrl url(urlString, QUrl::TolerantMode);
	if (url.scheme().isEmpty())
	{
		url = QUrl(QStringLiteral("http://") + urlString, QUrl::TolerantMode);
	}

	if (url.isEmpty() || url.isValid() == false)
	{
		vWarning() << "empty or invalid URL";
		return false;
	}

	if (QDesktopServices::openUrl(url) == false)
	{
		vWarning() << "could not open URL" << url << "via QDesktopServices - trying native generic URL handler";

		runApplicationAsUser(QStringLiteral("%1 %2").arg(
			VeyonCore::platform().coreFunctions().genericUrlHandler(),
			url.toString()));
	}

	return true;
}



void DesktopServicesFeaturePlugin::updatePredefinedApplications()
{
	m_predefinedApps = m_configuration.predefinedApplications();

	auto master = VeyonCore::instance()->findChild<VeyonMasterInterface*>();
	if (master)
	{
		const auto userApps = DesktopServicesConfiguration(master->userConfigurationObject()).predefinedApplications();
		for (const auto& userApp : userApps)
		{
			m_predefinedApps.append(userApp);
		}
	}
}



void DesktopServicesFeaturePlugin::updatePredefinedWebsites()
{
	m_predefinedWebsites = m_configuration.predefinedWebsites();

	auto master = VeyonCore::instance()->findChild<VeyonMasterInterface*>();
	if (master)
	{
		const auto userWebsites = DesktopServicesConfiguration(master->userConfigurationObject()).predefinedWebsites();
		for (const auto& userWebsite : userWebsites)
		{
			m_predefinedWebsites.append(userWebsite);
		}
	}
}



void DesktopServicesFeaturePlugin::updatePredefinedApplicationFeatures()
{
	m_predefinedAppsFeatures.clear();

	updatePredefinedApplications();

	if (m_predefinedApps.isEmpty() == false)
	{
		m_predefinedAppsFeatures.reserve(m_predefinedApps.size() + 1);

		for (const auto& app : std::as_const(m_predefinedApps))
		{
			const auto appObject = DesktopServiceObject(app.toObject());
			m_predefinedAppsFeatures.append(Feature(m_startAppFeature.name(), Feature::Flag::Action | Feature::Flag::Master,
													appObject.uid(), m_startAppFeature.uid(),
													appObject.name(), {},
													tr("Start application \"%1\"").arg(appObject.path())));
		}

		auto primaryFeature = m_startAppFeature;
		primaryFeature.setIconUrl(QStringLiteral(":/core/document-edit.png"));
		primaryFeature.setParentUid(m_startAppFeature.uid());
		primaryFeature.setDisplayName(tr("Custom application"));
		m_predefinedAppsFeatures.append(primaryFeature);
	}
}



void DesktopServicesFeaturePlugin::updatePredefinedWebsiteFeatures()
{
	m_predefinedWebsitesFeatures.clear();

	updatePredefinedWebsites();

	if (m_predefinedWebsites.isEmpty() == false)
	{
		m_predefinedWebsitesFeatures.reserve(m_predefinedWebsites.size() + 1);

		for (const auto& website : std::as_const(m_predefinedWebsites))
		{
			const auto websiteObject = DesktopServiceObject(website.toObject());
			m_predefinedWebsitesFeatures.append(Feature(m_openWebsiteFeature.name(), Feature::Flag::Action | Feature::Flag::Master,
														websiteObject.uid(), m_openWebsiteFeature.uid(),
														websiteObject.name(), {},
														tr("Open website \"%1\"").arg(websiteObject.path())));
		}

		auto primaryFeature = m_openWebsiteFeature;
		primaryFeature.setIconUrl(QStringLiteral(":/core/document-edit.png"));
		primaryFeature.setParentUid(m_openWebsiteFeature.uid());
		primaryFeature.setDisplayName(tr("Custom website"));
		m_predefinedWebsitesFeatures.append(primaryFeature);
	}
}



QString DesktopServicesFeaturePlugin::predefinedServicePath(Feature::Uid subFeatureUid) const
{
	for (const auto& services : {m_predefinedApps, m_predefinedWebsites})
	{
		for (const auto& service : services)
		{
			const auto serviceObject = DesktopServiceObject(service.toObject());
			if (serviceObject.uid() == subFeatureUid)
			{
				return serviceObject.path();
			}
		}
	}

	return {};
}


IMPLEMENT_CONFIG_PROXY(DesktopServicesConfiguration)
