// SPDX-FileCopyrightText: 2026 Veyon Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "UsbStorageFeaturePlugin.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <setupapi.h>

namespace
{
void setServiceStartType(const wchar_t* serviceSubKey, DWORD startValue)
{
	HKEY hKey = nullptr;
	if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, serviceSubKey, 0, KEY_SET_VALUE, &hKey) == ERROR_SUCCESS)
	{
		RegSetValueExW(hKey, L"Start", 0, REG_DWORD,
					   reinterpret_cast<const BYTE*>(&startValue), sizeof(startValue));
		RegCloseKey(hKey);
	}
}

void setDwordValue(HKEY root, const wchar_t* subKey, const wchar_t* valueName, DWORD value)
{
	HKEY hKey = nullptr;
	if (RegCreateKeyExW(root, subKey, 0, nullptr, REG_OPTION_NON_VOLATILE,
						KEY_SET_VALUE, nullptr, &hKey, nullptr) == ERROR_SUCCESS)
	{
		RegSetValueExW(hKey, valueName, 0, REG_DWORD,
					   reinterpret_cast<const BYTE*>(&value), sizeof(value));
		RegCloseKey(hKey);
	}
}

void setStringValue(HKEY root, const wchar_t* subKey, const wchar_t* valueName, const wchar_t* value)
{
	HKEY hKey = nullptr;
	if (RegCreateKeyExW(root, subKey, 0, nullptr, REG_OPTION_NON_VOLATILE,
						KEY_SET_VALUE, nullptr, &hKey, nullptr) == ERROR_SUCCESS)
	{
		const DWORD bytes = static_cast<DWORD>((wcslen(value) + 1) * sizeof(wchar_t));
		RegSetValueExW(hKey, valueName, 0, REG_SZ,
					   reinterpret_cast<const BYTE*>(value), bytes);
		RegCloseKey(hKey);
	}
}

void setUsbDeviceInstallBlocked(bool blocked)
{
	const wchar_t* restrictionsKey = L"SOFTWARE\\Policies\\Microsoft\\Windows\\DeviceInstall\\Restrictions";
	const wchar_t* denyIdsKey = L"SOFTWARE\\Policies\\Microsoft\\Windows\\DeviceInstall\\Restrictions\\DenyDeviceIDs";

	if (blocked)
	{
		setDwordValue(HKEY_LOCAL_MACHINE, restrictionsKey, L"DenyDeviceIDs", 1);
		setDwordValue(HKEY_LOCAL_MACHINE, restrictionsKey, L"DenyDeviceIDsRetroactive", 1);

		// Block all USB Mass Storage compatible IDs (BOT & UASP) before driver installation
		setStringValue(HKEY_LOCAL_MACHINE, denyIdsKey, L"1", L"USB\\Class_08");
		setStringValue(HKEY_LOCAL_MACHINE, denyIdsKey, L"2", L"USB\\Class_08&SubClass_06");
		setStringValue(HKEY_LOCAL_MACHINE, denyIdsKey, L"3", L"USB\\Class_08&SubClass_06&Prot_50");
		setStringValue(HKEY_LOCAL_MACHINE, denyIdsKey, L"4", L"USB\\Class_08&SubClass_06&Prot_62");
		setStringValue(HKEY_LOCAL_MACHINE, denyIdsKey, L"5", L"USB\\Class_08&SubClass_05&Prot_50");
	}
	else
	{
		RegDeleteTreeW(HKEY_LOCAL_MACHINE, denyIdsKey);
		setDwordValue(HKEY_LOCAL_MACHINE, restrictionsKey, L"DenyDeviceIDs", 0);
		setDwordValue(HKEY_LOCAL_MACHINE, restrictionsKey, L"DenyDeviceIDsRetroactive", 0);
	}
}

void setRemovableDiskPolicyBlocked(bool blocked)
{
	// {53f5630d-b6bf-11d0-94f2-00a0c91efb8b} = Removable Disks
	const wchar_t* removableDiskKey =
		L"SOFTWARE\\Policies\\Microsoft\\Windows\\RemovableStorageDevices\\{53f5630d-b6bf-11d0-94f2-00a0c91efb8b}";

	if (blocked)
	{
		setDwordValue(HKEY_LOCAL_MACHINE, removableDiskKey, L"Deny_Read", 1);
		setDwordValue(HKEY_LOCAL_MACHINE, removableDiskKey, L"Deny_Write", 1);
		setDwordValue(HKEY_LOCAL_MACHINE, removableDiskKey, L"Deny_Execute", 1);
	}
	else
	{
		RegDeleteTreeW(HKEY_LOCAL_MACHINE, removableDiskKey);
	}
}

void toggleEnumeratorDevices(const wchar_t* enumerator, bool enabled)
{
	const DWORD flags = enabled
							? DIGCF_ALLCLASSES
							: (DIGCF_ALLCLASSES | DIGCF_PRESENT);
	HDEVINFO devInfo = SetupDiGetClassDevsW(nullptr, enumerator, nullptr, flags);
	if (devInfo == INVALID_HANDLE_VALUE)
	{
		return;
	}

	SP_DEVINFO_DATA devInfoData{};
	devInfoData.cbSize = sizeof(SP_DEVINFO_DATA);

	for (DWORD i = 0; SetupDiEnumDeviceInfo(devInfo, i, &devInfoData); ++i)
	{
		SP_PROPCHANGE_PARAMS propChange{};
		propChange.ClassInstallHeader.cbSize = sizeof(SP_CLASSINSTALL_HEADER);
		propChange.ClassInstallHeader.InstallFunction = DIF_PROPERTYCHANGE;
		propChange.StateChange = enabled ? DICS_ENABLE : DICS_DISABLE;
		propChange.Scope = DICS_FLAG_GLOBAL;
		propChange.HwProfile = 0;

		if (SetupDiSetClassInstallParamsW(devInfo,
										 &devInfoData,
										 &propChange.ClassInstallHeader,
										 sizeof(propChange)))
		{
			SetupDiCallClassInstaller(DIF_PROPERTYCHANGE, devInfo, &devInfoData);
		}
	}

	SetupDiDestroyDeviceInfoList(devInfo);
}
}
#endif

UsbStorageFeaturePlugin::UsbStorageFeaturePlugin(QObject* parent) :
	QObject(parent),
	m_disableUsbFeature(Feature(QStringLiteral("DisableUsbStorage"),
								Feature::Flag::Action | Feature::Flag::AllComponents,
								Feature::Uid("d5e6f7a8-3333-4444-8555-666677778888"),
								Feature::Uid(),
								tr("Disable USB storage"), {},
								tr("Block existing and newly inserted USB mass storage devices on selected computers."),
								QStringLiteral(":/usbstorage/usb-off.png"))),
	m_enableUsbFeature(Feature(QStringLiteral("EnableUsbStorage"),
							   Feature::Flag::Action | Feature::Flag::AllComponents,
							   Feature::Uid("e6f7a8b9-4444-4555-8666-777788889999"),
							   Feature::Uid(),
							   tr("Enable USB storage"), {},
							   tr("Allow and re-enable USB mass storage devices on selected computers."),
							   QStringLiteral(":/usbstorage/usb-on.png"))),
	m_features({m_disableUsbFeature, m_enableUsbFeature})
{
}

bool UsbStorageFeaturePlugin::controlFeature(Feature::Uid featureUid,
											 Operation operation,
											 const QVariantMap& arguments,
											 const ComputerControlInterfaceList& computerControlInterfaces)
{
	Q_UNUSED(arguments)

	if (operation != Operation::Start)
	{
		return false;
	}

	if (featureUid == m_disableUsbFeature.uid())
	{
		sendFeatureMessage(FeatureMessage{featureUid, FeatureCommand::DisableUsbStorage},
						   computerControlInterfaces);
		return true;
	}

	if (featureUid == m_enableUsbFeature.uid())
	{
		sendFeatureMessage(FeatureMessage{featureUid, FeatureCommand::EnableUsbStorage},
						   computerControlInterfaces);
		return true;
	}

	return false;
}

bool UsbStorageFeaturePlugin::handleFeatureMessage(VeyonServerInterface& server,
												   const MessageContext& messageContext,
												   const FeatureMessage& message)
{
	Q_UNUSED(server)
	Q_UNUSED(messageContext)

	if (message.featureUid() == m_disableUsbFeature.uid() ||
		message.featureUid() == m_enableUsbFeature.uid())
	{
		const bool enable = (message.command<FeatureCommand>() == FeatureCommand::EnableUsbStorage);
		setUsbStorageEnabled(enable);
		return true;
	}

	return false;
}

void UsbStorageFeaturePlugin::setUsbStorageEnabled(bool enabled)
{
#ifdef Q_OS_WIN
	const DWORD startValue = enabled ? 3 : 4; // 3 = Manual (enabled), 4 = Disabled

	// 1. Block/unblock USB Mass Storage (USBSTOR) and USB 3.x UASP (uaspstor) kernel drivers
	//    so newly inserted drives cannot start even before being plugged in.
	setServiceStartType(L"SYSTEM\\CurrentControlSet\\Services\\USBSTOR", startValue);
	setServiceStartType(L"SYSTEM\\CurrentControlSet\\Services\\uaspstor", startValue);

	// 2. Block/unblock PnP driver installation for new USB Mass Storage devices (USB\Class_08).
	setUsbDeviceInstallBlocked(!enabled);

	// 3. Enforce/clear Removable Disks read/write/execute policy.
	setRemovableDiskPolicyBlocked(!enabled);

	// 4. Disable/re-enable any already-attached USB storage devices via SetupAPI.
	toggleEnumeratorDevices(L"USBSTOR", enabled);
	toggleEnumeratorDevices(L"UASPSTOR", enabled);
#else
	Q_UNUSED(enabled)
#endif
}
