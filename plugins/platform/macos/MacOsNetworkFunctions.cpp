// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QProcess>
#include <QRegularExpression>

#include "MacOsNetworkFunctions.h"
#include "ProcessHelper.h"

#include <algorithm>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>


MacOsNetworkFunctions::PingResult MacOsNetworkFunctions::ping(const QString& hostAddress)
{
	QProcess pingProcess;
	// macOS ping: -c 1 (count), -W <ms> (wait time in ms)
	pingProcess.start(QStringLiteral("/sbin/ping"),
					  {QStringLiteral("-c"), QStringLiteral("1"),
					   QStringLiteral("-W"), QString::number(PingTimeout),
					   hostAddress});
	if (pingProcess.waitForFinished(PingProcessTimeout))
	{
		switch (pingProcess.exitCode())
		{
		case 0: return PingResult::ReplyReceived;
		case 2: return PingResult::TimedOut;
		case 68: return PingResult::NameResolutionFailed;
		default:
			break;
		}
	}

	return PingResult::Unknown;
}



bool MacOsNetworkFunctions::configureFirewallException(const QString& applicationPath, const QString& description, bool enabled)
{
	Q_UNUSED(applicationPath)
	Q_UNUSED(description)
	Q_UNUSED(enabled)

	return true;
}



bool MacOsNetworkFunctions::configureSocketKeepalive(Socket socket, bool enabled, int idleTime, int interval, int probes)
{
	int optval = 0;
	socklen_t optlen = sizeof(optval);
	const auto fd = static_cast<int>(socket);

	optval = enabled ? 1 : 0;
	if (setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &optval, optlen) < 0)
	{
		vWarning() << "could not set SO_KEEPALIVE";
		return false;
	}

#ifdef TCP_KEEPALIVE
	optval = std::max<int>(1, idleTime / 1000);
	if (setsockopt(fd, IPPROTO_TCP, TCP_KEEPALIVE, &optval, optlen) < 0)
	{
		vWarning() << "could not set TCP_KEEPALIVE";
		return false;
	}
#else
	Q_UNUSED(idleTime)
#endif

#ifdef TCP_KEEPINTVL
	optval = std::max<int>(1, interval / 1000);
	if (setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &optval, optlen) < 0)
	{
		vWarning() << "could not set TCP_KEEPINTVL";
		return false;
	}
#else
	Q_UNUSED(interval)
#endif

#ifdef TCP_KEEPCNT
	optval = probes;
	if (setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &optval, optlen) < 0)
	{
		vWarning() << "could not set TCP_KEEPCNT";
		return false;
	}
#else
	Q_UNUSED(probes)
#endif

	return true;
}



QNetworkInterface MacOsNetworkFunctions::defaultRouteNetworkInterface()
{
	const auto output = ProcessHelper(QStringLiteral("/sbin/route"),
									  {QStringLiteral("-n"), QStringLiteral("get"), QStringLiteral("default")})
							.runAndReadAll();
	static const QRegularExpression ifaceRX(QStringLiteral("interface:\\s+(\\S+)"));
	const auto match = ifaceRX.match(QString::fromUtf8(output));
	if (match.hasMatch())
	{
		return QNetworkInterface::interfaceFromName(match.captured(1));
	}

	return {};
}



int MacOsNetworkFunctions::networkInterfaceSpeedInMBitPerSecond(const QNetworkInterface& networkInterface)
{
	if (networkInterface.isValid() == false)
	{
		return 0;
	}

	const auto output = ProcessHelper(QStringLiteral("/sbin/ifconfig"), {networkInterface.name()}).runAndReadAll();
	static const QRegularExpression mediaRX(QStringLiteral("media:.*\\((\\d+)(?:G|base)"));
	const auto text = QString::fromUtf8(output);
	const auto match = mediaRX.match(text);
	if (match.hasMatch())
	{
		const int value = match.captured(1).toInt();
		if (match.captured(0).contains(QLatin1Char('G')))
		{
			return value * 1000;
		}
		return value;
	}

	return 0;
}
