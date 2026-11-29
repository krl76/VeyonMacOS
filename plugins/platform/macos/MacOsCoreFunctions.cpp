// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QProcess>
#include <QScreen>
#include <QSocketNotifier>
#include <QTextStream>
#include <QWidget>

#include <grp.h>
#include <libproc.h>
#include <pwd.h>
#include <unistd.h>

#include "MacOsCoreFunctions.h"
#include "StandardInputReader.h"


bool MacOsCoreFunctions::applyConfiguration()
{
	return true;
}



bool MacOsCoreFunctions::prepareSessionBusAccess()
{
	return true;
}



void MacOsCoreFunctions::initNativeLoggingSystem(const QString& appName)
{
	Q_UNUSED(appName)
}



void MacOsCoreFunctions::writeToNativeLoggingSystem(const QString& message, Logger::LogLevel loglevel)
{
	Q_UNUSED(message)
	Q_UNUSED(loglevel)
}



StandardInputReader* MacOsCoreFunctions::createStandardInputReader(QObject* parent)
{
	auto reader = new StandardInputReader(parent);

	auto notifier = new QSocketNotifier(STDIN_FILENO, QSocketNotifier::Read, reader);
	QObject::connect(notifier, &QSocketNotifier::activated,
					 reader, [reader]() {
		reader->lineRead(QTextStream(stdin).readLine());
	});

	return reader;
}



void MacOsCoreFunctions::reboot()
{
	vWarning() << "Local reboot is not implemented on macOS";
}



void MacOsCoreFunctions::powerDown(bool installUpdates)
{
	Q_UNUSED(installUpdates)
	vWarning() << "Local powerDown is not implemented on macOS";
}



void MacOsCoreFunctions::raiseWindow(QWidget* widget, bool stayOnTop)
{
	if (widget == nullptr)
	{
		return;
	}

	if (stayOnTop)
	{
		const auto isVisible = widget->isVisible();
		const auto isFullscreen = widget->isFullScreen();

		widget->setWindowFlag(Qt::WindowStaysOnTopHint, true);

		if (isFullscreen)
		{
			widget->showFullScreen();
		}
		else if (isVisible)
		{
			widget->show();
		}
	}

	widget->activateWindow();
	widget->raise();
}



void MacOsCoreFunctions::disableScreenSaver()
{
}



void MacOsCoreFunctions::restoreScreenSaverSettings()
{
}



void MacOsCoreFunctions::setSystemUiState(bool enabled)
{
	Q_UNUSED(enabled)
}



QString MacOsCoreFunctions::activeDesktopName()
{
	return {};
}



bool MacOsCoreFunctions::isRunningAsAdmin() const
{
	return getuid() == 0 || geteuid() == 0;
}



static QString shellQuote(const QString& arg)
{
	auto escaped = arg;
	escaped.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
	return QStringLiteral("'%1'").arg(escaped);
}



static QString appleScriptEscape(const QString& value)
{
	auto escaped = value;
	escaped.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
	escaped.replace(QLatin1Char('"'), QStringLiteral("\\\""));
	return escaped;
}



bool MacOsCoreFunctions::runProgramAsAdmin(const QString& program, const QStringList& parameters)
{
	QStringList quotedArgs;
	quotedArgs.reserve(parameters.size() + 1);
	quotedArgs.append(shellQuote(program));
	for (const auto& param : parameters)
	{
		quotedArgs.append(shellQuote(param));
	}

	const auto command = quotedArgs.join(QLatin1Char(' '));
	const auto script = QStringLiteral("do shell script \"%1\" with administrator privileges")
							.arg(appleScriptEscape(command));

	return QProcess::execute(QStringLiteral("/usr/bin/osascript"), {QStringLiteral("-e"), script}) == 0;
}



bool MacOsCoreFunctions::runProgramAsUser(const QString& program, const QStringList& parameters,
										  const QString& username, const QString& desktop,
										  const QByteArray& stdInData)
{
	Q_UNUSED(desktop)

	const auto pwEntry = getpwnam(username.toUtf8().constData());
	const auto uid = pwEntry ? pwEntry->pw_uid : getuid();
	const auto gid = pwEntry ? pwEntry->pw_gid : getgid();

	auto process = new QProcess;
	process->setChildProcessModifier([uid, gid]() {
		const auto isRoot = getuid() == 0 || geteuid() == 0;
		if (isRoot)
		{
			if (setgroups(0, nullptr) != 0)
			{
				qFatal("Could not drop all supplementary groups for child process!");
			}
			if (setgid(gid) != 0)
			{
				qFatal("Could not set GID for child process!");
			}
			if (setuid(uid) != 0)
			{
				qFatal("Could not set UID for child process!");
			}
		}
	});

	process->setStandardOutputFile(QProcess::nullDevice());
	process->setStandardErrorFile(QProcess::nullDevice());

	if (stdInData.isEmpty() == false)
	{
		QObject::connect(process, &QProcess::started, process, [process, stdInData]() {
			process->write(stdInData);
			process->closeWriteChannel();
		});
	}

	QObject::connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), process, &QProcess::deleteLater);
	process->start(program, parameters);

	return true;
}



QString MacOsCoreFunctions::genericUrlHandler() const
{
	return QStringLiteral("/usr/bin/open");
}



QString MacOsCoreFunctions::queryDisplayDeviceName(const QScreen& screen) const
{
	QStringList nameParts;
	nameParts.append(screen.manufacturer());
	nameParts.append(screen.model());
	nameParts.removeAll({});
	if (nameParts.isEmpty())
	{
		return screen.name();
	}

	return QStringLiteral("%1 [%2]").arg(nameParts.join(QLatin1Char(' ')), screen.name());
}



QString MacOsCoreFunctions::getApplicationName(ProcessId processId) const
{
	char nameBuffer[PROC_PIDPATHINFO_MAXSIZE] = {};
	if (proc_name(static_cast<int>(processId), nameBuffer, sizeof(nameBuffer)) > 0)
	{
		return QString::fromUtf8(nameBuffer);
	}

	return {};
}
