// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QStringList>

#ifdef _WIN32
class InternetControlPolicy
{
public:
	// Applies a persistent, provider-owned WFP policy. Returns false on any
	// partial failure; callers must not report success unless this returns true.
	static bool setInternetBlocked(bool blocked, const QStringList& trustedSubnets = {});
};
#endif
