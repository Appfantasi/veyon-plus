// SPDX-License-Identifier: GPL-2.0-or-later
#ifdef _WIN32
#include "USBStoragePolicy.h"

#include <windows.h>
#include <cfgmgr32.h>
#include <devguid.h>
#include <devpkey.h>
#include <ntddstor.h>
#include <setupapi.h>

#include <QSettings>
#include <QStringList>
#include <memory>
#include <string>

namespace
{
constexpr auto SettingsGroup = "USBStorageControl";
constexpr auto BlockedKey = "blocked";
constexpr auto DisabledDevicesKey = "disabledDeviceInstanceIds";

std::unique_ptr<QSettings> policySettings()
{
	return std::make_unique<QSettings>(QSettings::NativeFormat, QSettings::SystemScope,
										 QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus"));
}

QStringList disabledInstanceIds(QSettings& settings)
{
	return settings.value(QString::fromLatin1(SettingsGroup) + QLatin1Char('/') +
						  QString::fromLatin1(DisabledDevicesKey)).toStringList();
}

bool hasUsbStorageAncestor(DEVINST deviceNode)
{
	// UASP disks can expose a SCSI disk devnode whose own bus-type property
	// does not identify USB. Walk the PnP parent chain to find the physical
	// USB device, but only for devnodes already enumerated in DiskDrive class.
	DEVINST current = deviceNode;
	for (unsigned int depth = 0; depth < 16; ++depth)
	{
		ULONG idLength = 0;
		if (CM_Get_Device_ID_Size(&idLength, current, 0) == CR_SUCCESS && idLength > 0)
		{
			std::wstring id(static_cast<size_t>(idLength) + 1, L'\\0');
			if (CM_Get_Device_IDW(current, id.data(), idLength + 1, 0) == CR_SUCCESS)
			{
				const auto instance = QString::fromWCharArray(id.c_str());
				if (instance.startsWith(QStringLiteral("USBSTOR\\"), Qt::CaseInsensitive) ||
					instance.startsWith(QStringLiteral("USB\\VID_"), Qt::CaseInsensitive))
					return true;
			}
		}

		DEVINST parent = 0;
		if (CM_Get_Parent(&parent, current, 0) != CR_SUCCESS || parent == current)
			break;
		current = parent;
	}
	return false;
}

bool isUsbStorageDevice(HDEVINFO deviceSet, SP_DEVINFO_DATA& deviceInfo)
{
	DEVPROPTYPE propertyType = 0;
	GUID busType{};
	if (SetupDiGetDevicePropertyW(deviceSet, &deviceInfo, &DEVPKEY_Device_BusTypeGuid,
								  &propertyType, reinterpret_cast<PBYTE>(&busType),
								  sizeof(busType), nullptr, 0) &&
		propertyType == DEVPROP_TYPE_GUID && IsEqualGUID(busType, GUID_BUS_TYPE_USB))
		return true;

	// Fallback for USBSTOR and UASP (USB-attached SCSI) parent chains.
	return hasUsbStorageAncestor(deviceInfo.DevInst);
}

QString instanceId(HDEVINFO deviceSet, SP_DEVINFO_DATA& deviceInfo)
{
	DWORD required = 0;
	SetupDiGetDeviceInstanceIdW(deviceSet, &deviceInfo, nullptr, 0, &required);
	if (required == 0)
		return {};
	std::wstring buffer(required, L'\0');
	if (!SetupDiGetDeviceInstanceIdW(deviceSet, &deviceInfo, buffer.data(), required, nullptr))
		return {};
	return QString::fromWCharArray(buffer.c_str());
}

bool persistDisabledIds(QSettings& settings, const QStringList& ids)
{
	settings.setValue(QString::fromLatin1(SettingsGroup) + QLatin1Char('/') +
					  QString::fromLatin1(DisabledDevicesKey), ids);
	settings.sync();
	return settings.status() == QSettings::NoError;
}

bool disableOneUsbStorageDevice(HDEVINFO deviceSet, SP_DEVINFO_DATA& deviceInfo,
								QStringList& disabledIds, QSettings& settings)
{
	if (!isUsbStorageDevice(deviceSet, deviceInfo))
		return true;

	ULONG status = 0;
	ULONG problem = 0;
	const CONFIGRET statusResult = CM_Get_DevNode_Status(&status, &problem, deviceInfo.DevInst, 0);
	if (statusResult != CR_SUCCESS)
		return false;
	if ((status & DN_STARTED) == 0)
		return true; // Already disabled; do not claim ownership of this state.

	const auto id = instanceId(deviceSet, deviceInfo);
	if (id.isEmpty())
		return false;

	// Record ownership before disabling the devnode. If the process crashes
	// immediately after CM_Disable_DevNode(), unblock can still restore it.
	const bool newlyOwned = !disabledIds.contains(id);
	if (newlyOwned)
	{
		disabledIds.append(id);
		if (!persistDisabledIds(settings, disabledIds))
		{
			disabledIds.removeAll(id);
			return false;
		}
	}

	const CONFIGRET result = CM_Disable_DevNode(deviceInfo.DevInst, CM_DISABLE_UI_NOT_OK);
	if (result == CR_SUCCESS)
		return true;

	// A failed call may still have changed the devnode; retain ownership only
	// if Windows now reports it as stopped.
	ULONG afterStatus = 0;
	ULONG afterProblem = 0;
	if (CM_Get_DevNode_Status(&afterStatus, &afterProblem, deviceInfo.DevInst, 0) == CR_SUCCESS &&
		(afterStatus & DN_STARTED) == 0)
		return true;

	if (newlyOwned)
	{
		disabledIds.removeAll(id);
		persistDisabledIds(settings, disabledIds);
	}
	return false;
}
}

bool USBStoragePolicy::isBlocked()
{
	auto settings = policySettings();
	return settings->value(QString::fromLatin1(SettingsGroup) + QLatin1Char('/') +
						  QString::fromLatin1(BlockedKey), false).toBool();
}

bool USBStoragePolicy::setBlocked(bool blocked)
{
	auto settings = policySettings();
	const auto key = QString::fromLatin1(SettingsGroup) + QLatin1Char('/') +
					 QString::fromLatin1(BlockedKey);
	settings->setValue(key, blocked);
	settings->sync();
	if (settings->status() != QSettings::NoError)
		return false;
	return blocked ? enforceOnPresentDevices() : restoreDevicesDisabledByPlugin();
}

bool USBStoragePolicy::enforceOnPresentDevices()
{
	if (!isBlocked())
		return false;

	HDEVINFO deviceSet = SetupDiGetClassDevsW(&GUID_DEVCLASS_DISKDRIVE, nullptr, nullptr, DIGCF_PRESENT);
	if (deviceSet == INVALID_HANDLE_VALUE)
		return false;

	auto settings = policySettings();
	auto ids = disabledInstanceIds(*settings);
	bool success = true;
	for (DWORD index = 0;; ++index)
	{
		SP_DEVINFO_DATA deviceInfo{};
		deviceInfo.cbSize = sizeof(deviceInfo);
		if (!SetupDiEnumDeviceInfo(deviceSet, index, &deviceInfo))
		{
			if (GetLastError() != ERROR_NO_MORE_ITEMS)
				success = false;
			break;
		}
		if (!disableOneUsbStorageDevice(deviceSet, deviceInfo, ids, *settings))
			success = false;
	}
	SetupDiDestroyDeviceInfoList(deviceSet);

	const bool persisted = persistDisabledIds(*settings, ids);
	return success && persisted;
}

bool USBStoragePolicy::restoreDevicesDisabledByPlugin()
{
	auto settings = policySettings();
	auto ids = disabledInstanceIds(*settings);
	QStringList remaining;
	bool success = true;

	for (const auto& id : ids)
	{
		DEVINST devNode = 0;
		const auto wideId = id.toStdWString();
		CONFIGRET result = CM_Locate_DevNodeW(&devNode, const_cast<DEVINSTID_W>(wideId.c_str()),
											  CM_LOCATE_DEVNODE_NORMAL);
		if (result == CR_NO_SUCH_DEVNODE)
			continue; // Device was removed; no state remains to restore.
		if (result != CR_SUCCESS)
		{
			remaining.append(id);
			success = false;
			continue;
		}

		ULONG status = 0;
		ULONG problem = 0;
		if (CM_Get_DevNode_Status(&status, &problem, devNode, 0) == CR_SUCCESS &&
			(status & DN_STARTED) != 0)
			continue;

		result = CM_Enable_DevNode(devNode, CM_ENABLE_UI_NOT_OK);
		if (result != CR_SUCCESS)
		{
			remaining.append(id);
			success = false;
		}
	}

	settings->setValue(QString::fromLatin1(SettingsGroup) + QLatin1Char('/') +
					  QString::fromLatin1(DisabledDevicesKey), remaining);
	settings->sync();
	return success && settings->status() == QSettings::NoError;
}
#endif
