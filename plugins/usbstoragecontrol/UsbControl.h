// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#ifdef _WIN32

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cfgmgr32.h>
#include <setupapi.h>

#include <QDebug>
#include <QSettings>
#include <QString>
#include <QStringList>

#include <string>
#include <vector>

namespace UsbControl
{
inline constexpr auto StateSettingsGroup = "UsbStorageControl";
inline constexpr auto DisabledDevicesValue = "DisabledDeviceInstanceIds";
inline constexpr auto BlockActiveValue = "BlockActive";

inline QSettings createStateSettings()
{
	return QSettings(QSettings::NativeFormat,
					 QSettings::SystemScope,
					 QStringLiteral("Appfantasi"),
					 QStringLiteral("VeyonPlus"));
}

inline bool saveOwnedDeviceIds(QSettings& settings, const QStringList& ids)
{
	settings.setValue(QString::fromLatin1(StateSettingsGroup) + QLatin1Char('/') +
					  QString::fromLatin1(DisabledDevicesValue), ids);
	settings.sync();
	if (settings.status() != QSettings::NoError)
	{
		qWarning() << "USB Storage Control: cannot persist ownership of disabled devices";
		return false;
	}
	return true;
}

inline QStringList loadOwnedDeviceIds(QSettings& settings)
{
	return settings.value(QString::fromLatin1(StateSettingsGroup) + QLatin1Char('/') +
						  QString::fromLatin1(DisabledDevicesValue)).toStringList();
}

inline bool isBlockActive()
{
	auto settings = createStateSettings();
	return settings.value(QString::fromLatin1(StateSettingsGroup) + QLatin1Char('/') +
						  QString::fromLatin1(BlockActiveValue), false).toBool();
}

inline bool setBlockActive(bool active)
{
	auto settings = createStateSettings();
	settings.setValue(QString::fromLatin1(StateSettingsGroup) + QLatin1Char('/') +
					  QString::fromLatin1(BlockActiveValue), active);
	settings.sync();
	if (settings.status() != QSettings::NoError)
	{
		qWarning() << "USB Storage Control: cannot persist block state";
		return false;
	}
	return true;
}

inline QString getDeviceInstanceId(HDEVINFO deviceSet, SP_DEVINFO_DATA& deviceInfo)
{
	DWORD requiredSize = 0;
	SetLastError(ERROR_SUCCESS);
	SetupDiGetDeviceInstanceIdW(deviceSet, &deviceInfo, nullptr, 0, &requiredSize);
	if (requiredSize == 0 || GetLastError() != ERROR_INSUFFICIENT_BUFFER)
	{
		qWarning() << "USB Storage Control: device instance ID size query failed:" << GetLastError();
		return {};
	}

	std::vector<wchar_t> buffer(requiredSize, L'\0');
	if (!SetupDiGetDeviceInstanceIdW(deviceSet, &deviceInfo, buffer.data(), requiredSize, nullptr))
	{
		qWarning() << "USB Storage Control: cannot read device instance ID:" << GetLastError();
		return {};
	}
	return QString::fromWCharArray(buffer.data());
}

inline QString getDeviceService(HDEVINFO deviceSet, SP_DEVINFO_DATA& deviceInfo)
{
	DWORD requiredSize = 0;
	DWORD propertyType = 0;
	SetupDiGetDeviceRegistryPropertyW(
		deviceSet, &deviceInfo, SPDRP_SERVICE, &propertyType, nullptr, 0, &requiredSize);
	if (requiredSize == 0 || GetLastError() != ERROR_INSUFFICIENT_BUFFER)
	{
		return {};
	}

	std::vector<BYTE> buffer(requiredSize + sizeof(wchar_t), 0);
	if (!SetupDiGetDeviceRegistryPropertyW(
			deviceSet, &deviceInfo, SPDRP_SERVICE, &propertyType,
			buffer.data(), static_cast<DWORD>(buffer.size()), nullptr) || propertyType != REG_SZ)
	{
		qWarning() << "USB Storage Control: cannot read device service:" << GetLastError();
		return {};
	}
	return QString::fromWCharArray(reinterpret_cast<const wchar_t*>(buffer.data()));
}

inline bool isUsbStorageFunction(HDEVINFO deviceSet, SP_DEVINFO_DATA& deviceInfo)
{
	// Match only the actual storage function driver. Do not disable USB composite parents
	// or sibling HID interfaces (pen, touch, keyboard, mouse, etc.).
	const QString service = getDeviceService(deviceSet, deviceInfo);
	return service.compare(QStringLiteral("USBSTOR"), Qt::CaseInsensitive) == 0 ||
			service.compare(QStringLiteral("UASPStor"), Qt::CaseInsensitive) == 0;
}

inline bool queryDevNodeState(DEVINST devNode, ULONG* status, ULONG* problem)
{
	ULONG localStatus = 0;
	ULONG localProblem = 0;
	const CONFIGRET result = CM_Get_DevNode_Status(&localStatus, &localProblem, devNode, 0);
	if (result != CR_SUCCESS)
	{
		qWarning() << "USB Storage Control: CM_Get_DevNode_Status failed:"
				   << static_cast<unsigned long>(result);
		return false;
	}
	if (status)
		*status = localStatus;
	if (problem)
		*problem = localProblem;
	return true;
}

inline bool queryDevNodeStarted(DEVINST devNode, bool* started)
{
	ULONG status = 0;
	if (!queryDevNodeState(devNode, &status, nullptr))
		return false;
	if (started)
		*started = (status & DN_STARTED) != 0;
	return true;
}

inline bool hasPendingRestore()
{
	auto settings = createStateSettings();
	return !loadOwnedDeviceIds(settings).isEmpty();
}

inline bool disableStorageFunction(
	SP_DEVINFO_DATA& deviceInfo,
	QStringList& ownedIds,
	QSettings& settings,
	HDEVINFO deviceSet)
{
	bool started = false;
	if (!queryDevNodeStarted(deviceInfo.DevInst, &started))
		return false;
	if (!started)
		return true;

	const QString id = getDeviceInstanceId(deviceSet, deviceInfo);
	if (id.isEmpty())
		return false;

	const bool newlyOwned = !ownedIds.contains(id);
	if (newlyOwned)
	{
		ownedIds.append(id);
		if (!saveOwnedDeviceIds(settings, ownedIds))
		{
			ownedIds.removeAll(id);
			return false;
		}
	}

	const CONFIGRET result = CM_Disable_DevNode(
		deviceInfo.DevInst, CM_DISABLE_UI_NOT_OK | CM_DISABLE_PERSIST);
	if (result != CR_SUCCESS)
	{
		qWarning() << "USB Storage Control: CM_Disable_DevNode failed for"
				   << id << "CONFIGRET" << static_cast<unsigned long>(result);
		if (newlyOwned)
		{
			ownedIds.removeAll(id);
			saveOwnedDeviceIds(settings, ownedIds);
		}
		return false;
	}

	started = true;
	if (!queryDevNodeStarted(deviceInfo.DevInst, &started) || started)
	{
		qWarning() << "USB Storage Control: device disable not confirmed:" << id;
		return false;
	}
	qInfo() << "USB Storage Control: disabled USB storage function" << id;
	return true;
}

inline bool blockPresentUsbStorage()
{
	// Enumerate all present PnP classes and select only devnodes whose service is
	// USBSTOR or UASPStor. This avoids disabling an entire composite USB device.
	HDEVINFO deviceSet = SetupDiGetClassDevsW(
		nullptr, nullptr, nullptr, DIGCF_PRESENT | DIGCF_ALLCLASSES);
	if (deviceSet == INVALID_HANDLE_VALUE)
	{
		qWarning() << "USB Storage Control: SetupDiGetClassDevsW failed:" << GetLastError();
		return false;
	}

	auto settings = createStateSettings();
	QStringList ownedIds = loadOwnedDeviceIds(settings);
	bool success = true;
	unsigned int devicesSeen = 0;
	unsigned int storageFunctions = 0;

	for (DWORD index = 0;; ++index)
	{
		SP_DEVINFO_DATA deviceInfo{};
		deviceInfo.cbSize = sizeof(deviceInfo);
		if (!SetupDiEnumDeviceInfo(deviceSet, index, &deviceInfo))
		{
			const DWORD error = GetLastError();
			if (error != ERROR_NO_MORE_ITEMS)
			{
				qWarning() << "USB Storage Control: SetupDiEnumDeviceInfo failed:" << error;
				success = false;
			}
			break;
		}

		++devicesSeen;
		if (!isUsbStorageFunction(deviceSet, deviceInfo))
			continue;

		++storageFunctions;
		if (!disableStorageFunction(deviceInfo, ownedIds, settings, deviceSet))
			success = false;
	}

	SetupDiDestroyDeviceInfoList(deviceSet);
	qInfo() << "USB Storage Control: PnP nodes examined=" << devicesSeen
			<< "USBSTOR/UASPStor functions=" << storageFunctions
			<< "success=" << success;
	return success;
}

inline bool restoreUsbStorageDisabledByPlugin()
{
	auto settings = createStateSettings();
	const QStringList ownedIds = loadOwnedDeviceIds(settings);
	QStringList remainingIds;
	bool success = true;
	unsigned int restored = 0;
	unsigned int alreadyEnabled = 0;
	unsigned int pendingLookup = 0;

	for (const QString& id : ownedIds)
	{
		const std::wstring wideId = id.toStdWString();
		DEVINST devNode = 0;

		// PHANTOM also locates a device instance that was disconnected while
		// storage blocking was active. NORMAL would miss it and could discard
		// the ownership record before the same USB device is plugged back in.
		CONFIGRET locateResult = CM_Locate_DevNodeW(
			&devNode, const_cast<DEVINSTID_W>(wideId.c_str()), CM_LOCATE_DEVNODE_PHANTOM);
		if (locateResult == CR_NO_SUCH_DEVNODE)
		{
			qWarning() << "USB Storage Control: owned device is not currently in the PnP tree; keep restore pending:" << id;
			remainingIds.append(id);
			++pendingLookup;
			success = false;
			continue;
		}
		if (locateResult != CR_SUCCESS)
		{
			qWarning() << "USB Storage Control: cannot locate owned device" << id
					   << static_cast<unsigned long>(locateResult);
			remainingIds.append(id);
			success = false;
			continue;
		}

		ULONG nodeStatus = 0;
		ULONG problem = 0;
		if (!queryDevNodeState(devNode, &nodeStatus, &problem))
		{
			remainingIds.append(id);
			success = false;
			continue;
		}
		if ((nodeStatus & DN_STARTED) != 0)
		{
			++alreadyEnabled;
			continue;
		}

		// CM_Enable_DevNode returns before the device stack is necessarily
		// started. Re-enumerate and poll the PnP state. A non-present phantom
		// device is considered restored once Windows no longer marks it
		// CM_PROB_DISABLED; it cannot report DN_STARTED until reconnected.
		CONFIGRET enableResult = CM_Enable_DevNode(devNode, 0);
		if (enableResult != CR_SUCCESS)
		{
			qWarning() << "USB Storage Control: first CM_Enable_DevNode attempt failed for"
					   << id << static_cast<unsigned long>(enableResult);
		}

		const CONFIGRET reenumerateResult =
			CM_Reenumerate_DevNode(devNode, CM_REENUMERATE_SYNCHRONOUS);
		if (reenumerateResult != CR_SUCCESS)
		{
			qWarning() << "USB Storage Control: CM_Reenumerate_DevNode reported"
					   << static_cast<unsigned long>(reenumerateResult) << "for" << id;
		}

		bool restoredDevice = false;
		for (unsigned int attempt = 0; attempt < 30; ++attempt)
		{
			devNode = 0;
			locateResult = CM_Locate_DevNodeW(
				&devNode, const_cast<DEVINSTID_W>(wideId.c_str()), CM_LOCATE_DEVNODE_PHANTOM);
			if (locateResult == CR_SUCCESS)
			{
				if (queryDevNodeState(devNode, &nodeStatus, &problem))
				{
					const bool stillDisabled =
						(nodeStatus & DN_HAS_PROBLEM) != 0 && problem == CM_PROB_DISABLED;
					if ((nodeStatus & DN_STARTED) != 0 || !stillDisabled)
					{
						restoredDevice = true;
						break;
					}
				}

				// Retry while Windows still reports the device as disabled.
				enableResult = CM_Enable_DevNode(devNode, 0);
				if (enableResult != CR_SUCCESS && attempt == 0)
				{
					qWarning() << "USB Storage Control: CM_Enable_DevNode retry failed for"
							   << id << static_cast<unsigned long>(enableResult);
				}
			}
			else if (locateResult != CR_NO_SUCH_DEVNODE && attempt == 0)
			{
				qWarning() << "USB Storage Control: device lookup during restore failed for"
						   << id << static_cast<unsigned long>(locateResult);
			}

			Sleep(200);
		}

		if (!restoredDevice)
		{
			qWarning() << "USB Storage Control: device still disabled or not verifiable after enable/re-enumeration:"
					   << id;
			remainingIds.append(id);
			success = false;
			continue;
		}

		++restored;
		qInfo() << "USB Storage Control: restored storage function" << id;
	}

	const bool stateSaved = saveOwnedDeviceIds(settings, remainingIds);
	qInfo() << "USB Storage Control: restored=" << restored
			<< "already enabled=" << alreadyEnabled
			<< "not currently located=" << pendingLookup
			<< "pending restoration=" << remainingIds.size();
	return success && stateSaved;
}

inline bool apply(bool block)
{
	if (!setBlockActive(block))
		return false;
	return block ? blockPresentUsbStorage() : restoreUsbStorageDisabledByPlugin();
}

} // namespace UsbControl

#endif // _WIN32
