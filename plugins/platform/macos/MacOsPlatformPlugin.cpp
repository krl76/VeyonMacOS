// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "MacOsPlatformPlugin.h"

#include <csignal>
#include <cstdlib>
#include <execinfo.h>

MacOsPlatformPlugin::MacOsPlatformPlugin(QObject* parent) :
	QObject(parent)
{
	// don't abort with SIGPIPE when writing to closed sockets e.g. while shutting down VncConnection
	::signal(SIGPIPE, SIG_IGN);

	::signal(SIGBUS, abort);
	::signal(SIGSEGV, abort);
}



MacOsPlatformPlugin::~MacOsPlatformPlugin() = default;



void MacOsPlatformPlugin::abort(int signal)
{
	vCritical() << "Received signal" << signal;

	qCritical().noquote() << formattedBacktraceString();

	qFatal("Aborting due to severe error");
	::abort();
}



QString MacOsPlatformPlugin::formattedBacktraceString()
{
	static constexpr int BackTraceMaxDepth = 20;

	void* stackFrame[BackTraceMaxDepth + 1];
	const auto frameCount = backtrace(stackFrame, BackTraceMaxDepth + 1);

	char** humanReadableFrames = backtrace_symbols(stackFrame, frameCount);

	QStringList list{QLatin1String("BACKTRACE:")};
	list.reserve(frameCount);
	for (int i = 1; i < frameCount; ++i)
	{
		list.append(QStringLiteral("\t %1").arg(QLatin1String(humanReadableFrames[i])));
	}

	free(humanReadableFrames);

	return list.join(QLatin1String("\n"));
}
