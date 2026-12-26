// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#ifdef _WIN32

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <QDebug>

namespace UsbPolicy
{
inline constexpr auto RemovableStoragePolicyKey =
	L"SOFTWARE\\Policies\\Microsoft\\Windows\\RemovableStorageDevices";

inline bool setDwordValue(const wchar_t* subKey, const wchar_t* valueName, DWORD value)
{
	HKEY key = nullptr;
	DWORD disposition = 0;
	const LSTATUS openStatus = RegCreateKeyExW(
		HKEY_LOCAL_MACHINE,
		subKey,
		0,
		nullptr,
		REG_OPTION_NON_VOLATILE,
		KEY_SET_VALUE | KEY_WOW64_64KEY,
		nullptr,
		&key,
		&disposition);

	if (openStatus != ERROR_SUCCESS)
	{
		qWarning() << "USB Storage Control: RegCreateKeyExW failed for"
				   << QString::fromWCharArray(subKey) << "error" << openStatus;
		return false;
	}

	const LSTATUS setStatus = RegSetValueExW(
		key,
		valueName,
		0,
		REG_DWORD,
		reinterpret_cast<const BYTE*>(&value),
		sizeof(value));
	RegCloseKey(key);

	if (setStatus != ERROR_SUCCESS)
	{
		qWarning() << "USB Storage Control: RegSetValueExW failed for"
				   << QString::fromWCharArray(subKey) << "/"
				   << QString::fromWCharArray(valueName) << "error" << setStatus;
		return false;
	}

	return true;
}

inline bool setServiceStartValue(const wchar_t* serviceKey, DWORD startValue)
{
	HKEY key = nullptr;
	const LSTATUS openStatus = RegOpenKeyExW(
		HKEY_LOCAL_MACHINE,
		serviceKey,
		0,
		KEY_SET_VALUE | KEY_WOW64_64KEY,
		&key);

	if (openStatus == ERROR_FILE_NOT_FOUND || openStatus == ERROR_PATH_NOT_FOUND)
	{
		qInfo() << "USB Storage Control: service key not present; skipping"
				<< QString::fromWCharArray(serviceKey);
		return true;
	}

	if (openStatus != ERROR_SUCCESS)
	{
		qWarning() << "USB Storage Control: cannot open service key"
				   << QString::fromWCharArray(serviceKey) << "error" << openStatus;
		return false;
	}

	const LSTATUS setStatus = RegSetValueExW(
		key,
		L"Start",
		0,
		REG_DWORD,
		reinterpret_cast<const BYTE*>(&startValue),
		sizeof(startValue));
	RegCloseKey(key);

	if (setStatus != ERROR_SUCCESS)
	{
		qWarning() << "USB Storage Control: cannot update service Start value for"
				   << QString::fromWCharArray(serviceKey) << "error" << setStatus;
		return false;
	}

	return true;
}

// The system Worker runs as LocalSystem and applies the machine-wide settings.
inline bool apply(bool block)
{
	const DWORD policyValue = block ? 1u : 0u;
	const DWORD serviceStart = block ? 4u : 3u;

	const bool policyOk = setDwordValue(RemovableStoragePolicyKey, L"Deny_All", policyValue);

	// USBSTOR covers the classic USB mass-storage stack; UASPStor covers UASP storage.
	const bool usbStorOk = setServiceStartValue(
		L"SYSTEM\\CurrentControlSet\\Services\\USBSTOR", serviceStart);
	const bool uaspStorOk = setServiceStartValue(
		L"SYSTEM\\CurrentControlSet\\Services\\UASPStor", serviceStart);

	qInfo() << "USB Storage Control: removable-storage policy"
			<< (block ? "enabled" : "disabled")
			<< "Deny_All=" << policyValue
			<< "USBSTOR/UASPStor Start=" << serviceStart;

	return policyOk && usbStorOk && uaspStorOk;
}
} // namespace UsbPolicy

#endif // _WIN32
