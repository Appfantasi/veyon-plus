// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#ifdef Q_OS_WIN
class InternetControlPolicy
{
public:
	// Applies a persistent, provider-owned WFP policy. Returns false on any
	// partial failure; callers must not report success unless this returns true.
	static bool setInternetBlocked(bool blocked);
};
#endif
