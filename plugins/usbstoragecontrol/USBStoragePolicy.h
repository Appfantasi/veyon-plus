// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#ifdef _WIN32
class USBStoragePolicy
{
public:
	static bool setBlocked(bool blocked);
	static bool isBlocked();
	static bool enforceOnPresentDevices();
	static bool restoreDevicesDisabledByPlugin();
};
#endif
