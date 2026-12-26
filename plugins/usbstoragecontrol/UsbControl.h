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
inline constexpr GUID DiskDriveClassGuid{
	0x4d36e967, 0xe325, 0x11ce, {0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18}
};

inline constexpr auto StateSettingsGroup = "UsbStorageControl";
inline constexpr auto DisabledDevicesValue = "DisabledDeviceInstanceIds";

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
		qWarning() << "USB Storage Control: cannot persist the list of disabled USB devices";
		return false;
	}

	return true;
}

inline QStringList loadOwnedDeviceIds(QSettings& settings)
{
	return settings.value(QString::fromLatin1(StateSettingsGroup) + QLatin1Char('/') +
						  QString::fromLatin1(DisabledDevicesValue)).toStringList();
}

inline QString getDeviceInstanceId(HDEVINFO deviceSet, SP_DEVINFO_DATA& deviceInfo)
{
	DWORD requiredSize = 0;
	SetLastError(ERROR_SUCCESS);
	SetupDiGetDeviceInstanceIdW(deviceSet, &deviceInfo, nullptr, 0, &requiredSize);

	if (requiredSize == 0 || GetLastError() != ERROR_INSUFFICIENT_BUFFER)
	{
		qWarning() << "USB Storage Control: SetupDiGetDeviceInstanceIdW size query failed:"
				   << GetLastError();
		return {};
	}

	std::vector<wchar_t> buffer(requiredSize, L'\\0');
	if (!SetupDiGetDeviceInstanceIdW(
			deviceSet, &deviceInfo, buffer.data(), requiredSize, nullptr))
	{
		qWarning() << "USB Storage Control: SetupDiGetDeviceInstanceIdW failed:"
				   << GetLastError();
		return {};
	}

	return QString::fromWCharArray(buffer.data());
}

inline QString getDevNodeId(DEVINST devNode)
{
	ULONG requiredSize = 0;
	const CONFIGRET sizeResult = CM_Get_Device_ID_Size(&requiredSize, devNode, 0);
	if (sizeResult != CR_SUCCESS)
	{
		qWarning() << "USB Storage Control: CM_Get_Device_ID_Size failed:"
				   << static_cast<unsigned long>(sizeResult);
		return {};
	}

	std::vector<wchar_t> buffer(static_cast<size_t>(requiredSize) + 1u, L'\\0');
	const CONFIGRET idResult = CM_Get_Device_IDW(
		devNode, buffer.data(), static_cast<ULONG>(buffer.size()), 0);
	if (idResult != CR_SUCCESS)
	{
		qWarning() << "USB Storage Control: CM_Get_Device_IDW failed:"
				   << static_cast<unsigned long>(idResult);
		return {};
	}

	return QString::fromWCharArray(buffer.data());
}

inline bool hasUsbParent(DEVINST devNode)
{
	DEVINST current = devNode;

	// Walk the full PnP parent chain: UASP disks often have an intermediate SCSI node.
	for (unsigned int depth = 0; depth < 16; ++depth)
	{
		DEVINST parent = 0;
		const CONFIGRET parentResult = CM_Get_Parent(&parent, current, 0);
		if (parentResult != CR_SUCCESS || parent == current)
			return false;

		const QString parentId = getDevNodeId(parent);
		if (parentId.startsWith(QStringLiteral("USB\\"), Qt::CaseInsensitive))
			return true;

		current = parent;
	}

	return false;
}

inline bool isUsbStorageDisk(HDEVINFO deviceSet, SP_DEVINFO_DATA& deviceInfo)
{
	const QString instanceId = getDeviceInstanceId(deviceSet, deviceInfo);
	if (instanceId.startsWith(QStringLiteral("USBSTOR\\"), Qt::CaseInsensitive))
		return true;

	return hasUsbParent(deviceInfo.DevInst);
}

inline bool queryDevNodeStarted(DEVINST devNode, bool* started)
{
	ULONG status = 0;
	ULONG problem = 0;
	const CONFIGRET result = CM_Get_DevNode_Status(&status, &problem, devNode, 0);
	if (result != CR_SUCCESS)
	{
		qWarning() << "USB Storage Control: CM_Get_DevNode_Status failed:"
				   << static_cast<unsigned long>(result);
		return false;
	}

	if (started)
		*started = (status & DN_STARTED) != 0;

	return true;
}

inline bool disableUsbDisk(
	SP_DEVINFO_DATA& deviceInfo,
	QStringList& ownedIds,
	QSettings& settings)
{
	bool started = false;
	if (!queryDevNodeStarted(deviceInfo.DevInst, &started))
		return false;

	if (!started)
	{
		qInfo() << "USB Storage Control: USB disk is already disabled; leaving its state unchanged";
		return true;
	}

	const QString id = getDevNodeId(deviceInfo.DevInst);
	if (id.isEmpty())
		return false;

	const bool newlyOwned = !ownedIds.contains(id);
	if (newlyOwned)
	{
		ownedIds.append(id);

		// Persist ownership before disabling so a later Allow command can restore it.
		if (!saveOwnedDeviceIds(settings, ownedIds))
		{
			ownedIds.removeAll(id);
			return false;
		}
	}

	const CONFIGRET disableResult = CM_Disable_DevNode(
		deviceInfo.DevInst, CM_DISABLE_UI_NOT_OK | CM_DISABLE_PERSIST);

	if (disableResult != CR_SUCCESS)
	{
		qWarning() << "USB Storage Control: CM_Disable_DevNode failed for"
				   << id << "CONFIGRET" << static_cast<unsigned long>(disableResult);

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
		qWarning() << "USB Storage Control: disable request returned success but the device is still started:"
				   << id;
		return false;
	}

	qInfo() << "USB Storage Control: disabled USB storage device" << id;
	return true;
}

inline bool blockPresentUsbStorage()
{
	HDEVINFO deviceSet = SetupDiGetClassDevsW(
		&DiskDriveClassGuid, nullptr, nullptr, DIGCF_PRESENT);

	if (deviceSet == INVALID_HANDLE_VALUE)
	{
		qWarning() << "USB Storage Control: SetupDiGetClassDevsW failed:" << GetLastError();
		return false;
	}

	auto settings = createStateSettings();
	QStringList ownedIds = loadOwnedDeviceIds(settings);
	bool success = true;
	unsigned int disksSeen = 0;
	unsigned int usbDisksSeen = 0;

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

		++disksSeen;
		if (!isUsbStorageDisk(deviceSet, deviceInfo))
			continue;

		++usbDisksSeen;
		if (!disableUsbDisk(deviceInfo, ownedIds, settings))
			success = false;
	}

	SetupDiDestroyDeviceInfoList(deviceSet);

	qInfo() << "USB Storage Control: disks examined=" << disksSeen
			<< "USB storage disks recognized=" << usbDisksSeen
			<< "operation success=" << success;

	return success;
}

inline bool restoreUsbStorageDisabledByPlugin()
{
	auto settings = createStateSettings();
	QStringList ownedIds = loadOwnedDeviceIds(settings);
	QStringList remainingIds;
	bool success = true;
	unsigned int restored = 0;
	unsigned int alreadyEnabled = 0;
	unsigned int noLongerPresent = 0;

	for (const QString& id : ownedIds)
	{
		const std::wstring wideId = id.toStdWString();
		DEVINST devNode = 0;
		const CONFIGRET locateResult = CM_Locate_DevNodeW(
			&devNode,
			const_cast<DEVINSTID_W>(wideId.c_str()),
			CM_LOCATE_DEVNODE_NORMAL);

		if (locateResult == CR_NO_SUCH_DEVNODE)
		{
			++noLongerPresent;
			continue;
		}

		if (locateResult != CR_SUCCESS)
		{
			qWarning() << "USB Storage Control: CM_Locate_DevNodeW failed for"
					   << id << "CONFIGRET" << static_cast<unsigned long>(locateResult);
			remainingIds.append(id);
			success = false;
			continue;
		}

		bool started = false;
		if (!queryDevNodeStarted(devNode, &started))
		{
			remainingIds.append(id);
			success = false;
			continue;
		}

		if (started)
		{
			++alreadyEnabled;
			continue;
		}

		const CONFIGRET enableResult = CM_Enable_DevNode(devNode, 0);
		if (enableResult != CR_SUCCESS)
		{
			qWarning() << "USB Storage Control: CM_Enable_DevNode failed for"
					   << id << "CONFIGRET" << static_cast<unsigned long>(enableResult);
			remainingIds.append(id);
			success = false;
			continue;
		}

		started = false;
		if (!queryDevNodeStarted(devNode, &started) || !started)
		{
			qWarning() << "USB Storage Control: enable request was accepted but device state is not yet confirmed:"
					   << id;
			remainingIds.append(id);
			success = false;
			continue;
		}

		++restored;
		qInfo() << "USB Storage Control: restored USB storage device" << id;
	}

	const bool stateSaved = saveOwnedDeviceIds(settings, remainingIds);
	qInfo() << "USB Storage Control: restored=" << restored
			<< "already enabled=" << alreadyEnabled
			<< "no longer present=" << noLongerPresent
			<< "remaining errors=" << remainingIds.size();

	return success && stateSaved;
}

inline bool apply(bool block)
{
	return block ? blockPresentUsbStorage() : restoreUsbStorageDisabledByPlugin();
}

} // namespace UsbControl

#endif // _WIN32
