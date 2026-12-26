// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QString>

#ifdef _WIN32
class USBStoragePolicy
{
public:
	static bool setBlocked(bool blocked, QString* details = nullptr);
	static bool isBlocked();
	static bool enforceOnPresentDevices(QString* details = nullptr);
	static bool restoreDevicesDisabledByPlugin(QString* details = nullptr);
};
#endif
