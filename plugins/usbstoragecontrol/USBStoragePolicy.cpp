// SPDX-License-Identifier: GPL-2.0-or-later
#ifdef _WIN32
#include "USBStoragePolicy.h"

#include <windows.h>
#include <cfgmgr32.h>
#include <devguid.h>
#include <setupapi.h>

#include <QSettings>
#include <QStringList>
#include <memory>
#include <string>
#include <QDebug>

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
			std::wstring id(static_cast<size_t>(idLength) + 1, L'\0');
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

bool isUsbStorageDevice(SP_DEVINFO_DATA& deviceInfo)
{
	// USBSTOR and UASP devices are identified through their PnP parent chain.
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

bool isDevNodeInDesiredState(DEVINST devNode, bool enabled)
{
	ULONG status = 0;
	ULONG problem = 0;
	if (CM_Get_DevNode_Status(&status, &problem, devNode, 0) != CR_SUCCESS)
		return false;
	return ((status & DN_STARTED) != 0) == enabled;
}

bool disableDevNodeVerified(HDEVINFO deviceSet, SP_DEVINFO_DATA& deviceInfo)
{
	// Prefer the SetupAPI class-installer path used by Device Manager.
	// DIF_PROPERTYCHANGE with DICS_DISABLE persists the disabled state.
	SP_PROPCHANGE_PARAMS change{};
	change.ClassInstallHeader.cbSize = sizeof(SP_CLASSINSTALL_HEADER);
	change.ClassInstallHeader.InstallFunction = DIF_PROPERTYCHANGE;
	change.StateChange = DICS_DISABLE;
	change.Scope = DICS_FLAG_GLOBAL;
	change.HwProfile = 0;

	SetLastError(ERROR_SUCCESS);
	const BOOL parametersSet = SetupDiSetClassInstallParamsW(
		deviceSet, &deviceInfo, &change.ClassInstallHeader, sizeof(change));
	const DWORD parameterError = parametersSet ? ERROR_SUCCESS : GetLastError();
	BOOL changeApplied = FALSE;
	DWORD changeError = ERROR_SUCCESS;
	if (parametersSet)
	{
		SetLastError(ERROR_SUCCESS);
		changeApplied = SetupDiCallClassInstaller(DIF_PROPERTYCHANGE, deviceSet, &deviceInfo);
		changeError = changeApplied ? ERROR_SUCCESS : GetLastError();
		SetupDiSetClassInstallParamsW(deviceSet, &deviceInfo, nullptr, 0);
	}
	if (changeApplied && isDevNodeInDesiredState(deviceInfo.DevInst, false))
		return true;

	// Fallback for PnP stacks which reject the class-installer request.
	// CM_DISABLE_PERSIST is required to keep this state across Windows restarts.
	const CONFIGRET cmResult = CM_Disable_DevNode(
		deviceInfo.DevInst, CM_DISABLE_UI_NOT_OK | CM_DISABLE_PERSIST);
	const bool verified = isDevNodeInDesiredState(deviceInfo.DevInst, false);
	if (!verified)
	{
		qWarning() << "USB Storage Control: unable to disable USB disk devnode."
				   << "SetupDiSetClassInstallParams=" << parameterError
				   << "SetupDiCallClassInstaller=" << changeError
				   << "changeApplied=" << changeApplied
				   << "CM_Disable_DevNode=" << static_cast<unsigned long>(cmResult);
	}
	return verified;
}

bool disableOneUsbStorageDevice(HDEVINFO deviceSet, SP_DEVINFO_DATA& deviceInfo,
								QStringList& disabledIds, QSettings& settings,
								int* disabledNow, int* alreadyDisabled)
{
	if (!isUsbStorageDevice(deviceInfo))
		return true;

	ULONG status = 0;
	ULONG problem = 0;
	const CONFIGRET statusResult = CM_Get_DevNode_Status(&status, &problem, deviceInfo.DevInst, 0);
	if (statusResult != CR_SUCCESS)
		return false;
	if ((status & DN_STARTED) == 0)
	{
		if (alreadyDisabled)
			++(*alreadyDisabled);
		return true; // Already disabled; do not claim ownership of this state.
	}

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

	if (disableDevNodeVerified(deviceSet, deviceInfo))
	{
		if (disabledNow)
			++(*disabledNow);
		return true;
	}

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

bool USBStoragePolicy::setBlocked(bool blocked, QString* details)
{
	auto settings = policySettings();
	const auto key = QString::fromLatin1(SettingsGroup) + QLatin1Char('/') +
					 QString::fromLatin1(BlockedKey);
	settings->setValue(key, blocked);
	settings->sync();
	if (settings->status() != QSettings::NoError)
	{
		if (details)
			*details = QStringLiteral("Impossibile salvare la policy USB nelle impostazioni di sistema.");
		return false;
	}
	return blocked ? enforceOnPresentDevices(details) : restoreDevicesDisabledByPlugin(details);
}

bool USBStoragePolicy::enforceOnPresentDevices(QString* details)
{
	if (!isBlocked())
	{
		if (details)
			*details = QStringLiteral("Blocco USB non attivo nelle impostazioni locali.");
		return false;
	}

	HDEVINFO deviceSet = SetupDiGetClassDevsW(&GUID_DEVCLASS_DISKDRIVE, nullptr, nullptr, DIGCF_PRESENT);
	if (deviceSet == INVALID_HANDLE_VALUE)
	{
		const DWORD error = GetLastError();
		if (details)
			*details = QStringLiteral("SetupDiGetClassDevs(DiskDrive) non riuscito: errore Windows %1.").arg(error);
		qWarning() << "USB Storage Control: SetupDiGetClassDevs failed:" << error;
		return false;
	}

	auto settings = policySettings();
	auto ids = disabledInstanceIds(*settings);
	bool success = true;
	int diskDevices = 0;
	int usbStorageDevices = 0;
	int disabledNow = 0;
	int alreadyDisabled = 0;
	for (DWORD index = 0;; ++index)
	{
		SP_DEVINFO_DATA deviceInfo{};
		deviceInfo.cbSize = sizeof(deviceInfo);
		if (!SetupDiEnumDeviceInfo(deviceSet, index, &deviceInfo))
		{
			if (GetLastError() != ERROR_NO_MORE_ITEMS)
			{
				success = false;
				qWarning() << "USB Storage Control: SetupDiEnumDeviceInfo failed:" << GetLastError();
			}
			break;
		}
		++diskDevices;
		if (isUsbStorageDevice(deviceInfo))
			++usbStorageDevices;
		if (!disableOneUsbStorageDevice(deviceSet, deviceInfo, ids, *settings,
										   &disabledNow, &alreadyDisabled))
			success = false;
	}
	SetupDiDestroyDeviceInfoList(deviceSet);

	const bool persisted = persistDisabledIds(*settings, ids);
	if (details)
	{
		*details = QStringLiteral(
			"Dischi esaminati: %1; dispositivi USB storage riconosciuti: %2; "
			"disabilitati ora: %3; già disabilitati: %4; salvataggio stato: %5.")
					   .arg(diskDevices).arg(usbStorageDevices).arg(disabledNow).arg(alreadyDisabled)
					   .arg(persisted ? QStringLiteral("OK") : QStringLiteral("ERRORE"));
		if (usbStorageDevices == 0)
			*details += QStringLiteral(
				" Nessun disco USB riconosciuto nella classe DiskDrive: controllare in Gestione dispositivi "
				"> Unità disco e verificare gli ID PnP. Il controllo periodico resta attivo per i nuovi collegamenti.");
		if (!success)
			*details += QStringLiteral(" Uno o più dispositivi non sono stati disabilitati; consultare il log Worker.");
	}
	qInfo() << "USB Storage Control: disk devices=" << diskDevices
			<< "USB storage matches=" << usbStorageDevices
			<< "disabled now=" << disabledNow
			<< "already disabled=" << alreadyDisabled
			<< "success=" << (success && persisted);
	return success && persisted;
}

bool USBStoragePolicy::restoreDevicesDisabledByPlugin(QString* details)
{
	auto settings = policySettings();
	auto ids = disabledInstanceIds(*settings);
	QStringList remaining;
	int restored = 0;
	int alreadyEnabled = 0;
	int missing = 0;
	int failed = 0;
	bool success = true;

	for (const auto& id : ids)
	{
		DEVINST devNode = 0;
		const auto wideId = id.toStdWString();
		CONFIGRET result = CM_Locate_DevNodeW(&devNode, const_cast<DEVINSTID_W>(wideId.c_str()),
											  CM_LOCATE_DEVNODE_NORMAL);
		if (result == CR_NO_SUCH_DEVNODE)
		{
			++missing;
			continue; // Device was removed; no state remains to restore.
		}
		if (result != CR_SUCCESS)
		{
			remaining.append(id);
			success = false;
			++failed;
			continue;
		}

		ULONG status = 0;
		ULONG problem = 0;
		if (CM_Get_DevNode_Status(&status, &problem, devNode, 0) == CR_SUCCESS &&
			(status & DN_STARTED) != 0)
		{
			++alreadyEnabled;
			continue;
		}

		result = CM_Enable_DevNode(devNode, 0);
		if (!isDevNodeInDesiredState(devNode, true))
		{
			remaining.append(id);
			success = false;
			++failed;
			qWarning() << "USB Storage Control: unable to restore USB disk devnode."
					   << "CM_Enable_DevNode=" << static_cast<unsigned long>(result)
					   << "instanceId=" << id;
		}
		else
		{
			++restored;
		}
	}

	settings->setValue(QString::fromLatin1(SettingsGroup) + QLatin1Char('/') +
					  QString::fromLatin1(DisabledDevicesKey), remaining);
	settings->sync();
	const bool persisted = settings->status() == QSettings::NoError;
	if (!persisted)
	{
		success = false;
		++failed;
	}
	if (details)
		*details = QStringLiteral("Dispositivi riattivati: %1; già attivi: %2; non più presenti: %3; errori: %4.")
					   .arg(restored).arg(alreadyEnabled).arg(missing).arg(failed);
	return success && persisted;
}
#endif
