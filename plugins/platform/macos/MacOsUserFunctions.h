// SPDX-FileCopyrightText: 2026 VeyonMacOS Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "PlatformUserFunctions.h"

class MacOsUserFunctions : public PlatformUserFunctions
{
public:
	QString queryCurrentUserProperty(UserProperty property) override;

	QStringList userGroups(bool queryDomainGroups) override;
	QStringList groupsOfUser(const QString& username, bool queryDomainGroups) override;
	QString userGroupSecurityIdentifier(const QString& groupName) override;

	bool isAnyUserLoggedOn() override;

	bool prepareLogon(const QString& username, const Password& password) override;
	bool performLogon(const QString& username, const Password& password) override;
	void logoff() override;

	bool authenticate(const QString& username, const Password& password) override;

private:
	QString currentUserLoginName() const;
	QString currentUserFullName() const;
};
