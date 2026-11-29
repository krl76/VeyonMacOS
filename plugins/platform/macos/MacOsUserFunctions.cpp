// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QProcess>

#include "MacOsUserFunctions.h"

#include <algorithm>
#include <grp.h>
#include <pwd.h>
#include <unistd.h>
#include <vector>


QString MacOsUserFunctions::queryCurrentUserProperty(UserProperty property)
{
	switch (property)
	{
	case UserProperty::LoginName: return currentUserLoginName();
	case UserProperty::FullName: return currentUserFullName();
	case UserProperty::None: break;
	}

	return {};
}



QStringList MacOsUserFunctions::userGroups(bool queryDomainGroups)
{
	Q_UNUSED(queryDomainGroups)

	QStringList groupList;

	QProcess dsclProcess;
	dsclProcess.start(QStringLiteral("/usr/bin/dscl"), {QStringLiteral("."), QStringLiteral("-list"), QStringLiteral("/Groups")});
	if (dsclProcess.waitForFinished(5000))
	{
		const auto groups = QString::fromUtf8(dsclProcess.readAllStandardOutput()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
		groupList.reserve(groups.size());
		for (const auto& group : groups)
		{
			const auto trimmed = group.trimmed();
			// skip macOS internal system/daemon groups starting with '_'
			if (trimmed.isEmpty() == false && trimmed.startsWith(QLatin1Char('_')) == false)
			{
				groupList.append(trimmed);
			}
		}
	}

	if (groupList.isEmpty())
	{
		setgrent();
		while (const auto* grp = getgrent())
		{
			if (grp->gr_name && grp->gr_name[0] != '_')
			{
				groupList.append(QString::fromUtf8(grp->gr_name));
			}
		}
		endgrent();
	}

	groupList.removeDuplicates();
	groupList.sort();

	return groupList;
}



QStringList MacOsUserFunctions::groupsOfUser(const QString& username, bool queryDomainGroups)
{
	Q_UNUSED(queryDomainGroups)

	QStringList groupList;

	const auto user = username.toUtf8();
	const auto* pwEntry = getpwnam(user.constData());
	if (pwEntry)
	{
		static constexpr int MaxGroupCount = 65536;
		const auto primaryGroupId = static_cast<int>(pwEntry->pw_gid);
		std::vector<int> groupIds(64);
		auto groupCount = static_cast<int>(groupIds.size());
		while (getgrouplist(user.constData(), primaryGroupId, groupIds.data(), &groupCount) < 0)
		{
			groupCount = std::max(groupCount, static_cast<int>(groupIds.size()) * 2);
			if (groupCount > MaxGroupCount)
			{
				groupCount = 0;
				break;
			}
			groupIds.resize(static_cast<size_t>(groupCount));
		}

		for (int i = 0; i < groupCount; ++i)
		{
			const auto* grEntry = getgrgid(static_cast<gid_t>(groupIds[static_cast<size_t>(i)]));
			if (grEntry && grEntry->gr_name)
			{
				groupList.append(QString::fromUtf8(grEntry->gr_name));
			}
		}

		groupList.removeDuplicates();
		groupList.removeAll(QString());
	}

	return groupList;
}



QString MacOsUserFunctions::userGroupSecurityIdentifier(const QString& groupName)
{
	const auto* group = getgrnam(groupName.toUtf8().constData());
	if (group)
	{
		return QString::number(group->gr_gid);
	}

	return {};
}



bool MacOsUserFunctions::isAnyUserLoggedOn()
{
	return true;
}



bool MacOsUserFunctions::prepareLogon(const QString& username, const Password& password)
{
	Q_UNUSED(username)
	Q_UNUSED(password)
	return false;
}



bool MacOsUserFunctions::performLogon(const QString& username, const Password& password)
{
	Q_UNUSED(username)
	Q_UNUSED(password)
	return false;
}



void MacOsUserFunctions::logoff()
{
}



bool MacOsUserFunctions::authenticate(const QString& username, const Password& password)
{
	Q_UNUSED(username)
	Q_UNUSED(password)
	return false;
}



QString MacOsUserFunctions::currentUserLoginName() const
{
	if (const auto* pwEntry = getpwuid(getuid()))
	{
		if (pwEntry->pw_name && *pwEntry->pw_name)
		{
			return QString::fromUtf8(pwEntry->pw_name);
		}
	}

	return QString::fromUtf8(qgetenv("USER"));
}



QString MacOsUserFunctions::currentUserFullName() const
{
	if (const auto* pwEntry = getpwuid(getuid()))
	{
		if (pwEntry->pw_gecos && *pwEntry->pw_gecos)
		{
			return QString::fromUtf8(pwEntry->pw_gecos).split(QLatin1Char(',')).first();
		}
	}

	return currentUserLoginName();
}
