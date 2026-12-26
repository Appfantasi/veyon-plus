// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <netfw.h>
#include <objbase.h>
#include <oleauto.h>

#include <QDebug>
#include <QString>
#include <QStringList>

#include <string>
#include <vector>

namespace InternetControl
{
inline constexpr wchar_t RuleName[] = L"VeyonBloccoInternet";
inline constexpr wchar_t RemoteIpRanges[] =
	L"1.0.0.0-9.255.255.255,"
	L"11.0.0.0-126.255.255.255,"
	L"128.0.0.0-169.253.255.255,"
	L"169.255.0.0-172.15.255.255,"
	L"172.32.0.0-192.167.255.255,"
	L"192.169.0.0-223.255.255.255,"
	L"2000::/3";

inline QString hresultText(HRESULT value)
{
	return QStringLiteral("0x%1").arg(static_cast<quint32>(value), 8, 16, QLatin1Char('0'));
}

class ComApartment
{
public:
	ComApartment() :
		m_result(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)),
		m_uninitialize(SUCCEEDED(m_result)),
		m_usable(SUCCEEDED(m_result) || m_result == RPC_E_CHANGED_MODE) {}
	~ComApartment() { if (m_uninitialize) CoUninitialize(); }
	bool isUsable() const { return m_usable; }
	HRESULT result() const { return m_result; }
private:
	HRESULT m_result;
	bool m_uninitialize;
	bool m_usable;
};

inline bool createFirewallPolicy(INetFwPolicy2** policy, QString* details)
{
	if (!policy) return false;
	*policy = nullptr;
	CLSID classId{};
	IID interfaceId{};
	HRESULT hr = CLSIDFromString(L"{E2B3C97F-6AE1-41AC-817A-F6F92166D7DD}", &classId);
	if (FAILED(hr))
	{
		if (details) *details = QStringLiteral("CLSIDFromString(NetFwPolicy2) failed: %1").arg(hresultText(hr));
		return false;
	}
	hr = IIDFromString(L"{98325047-C671-4174-8D81-DEFCD3F03186}", &interfaceId);
	if (FAILED(hr))
	{
		if (details) *details = QStringLiteral("IIDFromString(INetFwPolicy2) failed: %1").arg(hresultText(hr));
		return false;
	}
	hr = CoCreateInstance(classId, nullptr, CLSCTX_INPROC_SERVER, interfaceId,
					   reinterpret_cast<void**>(policy));
	if (FAILED(hr))
	{
		if (details) *details = QStringLiteral("CoCreateInstance(NetFwPolicy2) failed: %1").arg(hresultText(hr));
		return false;
	}
	return true;
}

struct FirewallProfileState
{
	bool domain = false;
	bool standard = false; // Windows Private profile, historically named Standard.
	bool publicProfile = false;
	bool allEnabled() const { return domain && standard && publicProfile; }
	QStringList descriptions() const
	{
		return {
			QStringLiteral("Domain=%1").arg(domain ? QStringLiteral("ON") : QStringLiteral("OFF")),
			QStringLiteral("Standard/Private=%1").arg(standard ? QStringLiteral("ON") : QStringLiteral("OFF")),
			QStringLiteral("Public=%1").arg(publicProfile ? QStringLiteral("ON") : QStringLiteral("OFF"))
		};
	}
};

inline bool readFirewallProfiles(FirewallProfileState* state, QString* details)
{
	if (!state) return false;
	ComApartment apartment;
	if (!apartment.isUsable())
	{
		if (details) *details = QStringLiteral("COM initialization failed: %1").arg(hresultText(apartment.result()));
		return false;
	}
	INetFwPolicy2* policy = nullptr;
	if (!createFirewallPolicy(&policy, details)) return false;

	struct Entry { NET_FW_PROFILE_TYPE2 type; const wchar_t* name; bool* enabled; };
	Entry entries[] = {
		{NET_FW_PROFILE2_DOMAIN, L"Domain", &state->domain},
		{NET_FW_PROFILE2_PRIVATE, L"Standard/Private", &state->standard},
		{NET_FW_PROFILE2_PUBLIC, L"Public", &state->publicProfile}
	};

	bool success = true;
	for (const auto& entry : entries)
	{
		VARIANT_BOOL enabled = VARIANT_FALSE;
		const HRESULT hr = policy->get_FirewallEnabled(entry.type, &enabled);
		if (FAILED(hr))
		{
			qWarning() << "Internet Control: get_FirewallEnabled failed for"
					   << QString::fromWCharArray(entry.name) << hresultText(hr);
			if (details) *details = QStringLiteral("Cannot read profile %1: %2")
							.arg(QString::fromWCharArray(entry.name), hresultText(hr));
			success = false;
			break;
		}
		*entry.enabled = enabled == VARIANT_TRUE;
		if (!*entry.enabled)
			qWarning() << "Internet Control: Firewall OFF for profile" << QString::fromWCharArray(entry.name);
	}
	policy->Release();
	if (success && details) *details = state->descriptions().join(QStringLiteral("; "));
	return success;
}

inline bool queryRuleExists(bool* exists, QString* details)
{
	if (!exists) return false;
	*exists = false;
	ComApartment apartment;
	if (!apartment.isUsable())
	{
		if (details) *details = QStringLiteral("COM initialization failed while checking rule: %1")
							.arg(hresultText(apartment.result()));
		return false;
	}
	INetFwPolicy2* policy = nullptr;
	if (!createFirewallPolicy(&policy, details)) return false;
	INetFwRules* rules = nullptr;
	HRESULT hr = policy->get_Rules(&rules);
	policy->Release();
	if (FAILED(hr))
	{
		if (details) *details = QStringLiteral("INetFwPolicy2::get_Rules failed: %1").arg(hresultText(hr));
		return false;
	}
	BSTR name = SysAllocString(RuleName);
	if (!name)
	{
		rules->Release();
		if (details) *details = QStringLiteral("Cannot allocate firewall rule name.");
		return false;
	}
	INetFwRule* rule = nullptr;
	hr = rules->Item(name, &rule);
	SysFreeString(name);
	rules->Release();
	if (SUCCEEDED(hr))
	{
		*exists = true;
		rule->Release();
		return true;
	}
	if (hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND))
	{
		*exists = false;
		return true;
	}
	if (details) *details = QStringLiteral("INetFwRules::Item failed: %1").arg(hresultText(hr));
	return false;
}

inline bool systemNetshPath(std::wstring* path, QString* details)
{
	if (!path) return false;
	std::vector<wchar_t> buffer(32768, L'\0');
	const UINT length = GetSystemDirectoryW(buffer.data(), static_cast<UINT>(buffer.size()));
	if (length == 0 || length >= buffer.size())
	{
		const DWORD error = GetLastError();
		if (details) *details = QStringLiteral("GetSystemDirectoryW failed: Windows error %1.").arg(error);
		qWarning() << "Internet Control: GetSystemDirectoryW failed:" << error;
		return false;
	}
	*path = std::wstring(buffer.data(), length);
	if (!path->empty() && path->back() != L'\\') path->push_back(L'\\');
	*path += L"netsh.exe";
	if (GetFileAttributesW(path->c_str()) == INVALID_FILE_ATTRIBUTES)
	{
		const DWORD error = GetLastError();
		if (details) *details = QStringLiteral("System32 netsh.exe not found: Windows error %1.").arg(error);
		qWarning() << "Internet Control: netsh.exe not found:" << error;
		return false;
	}
	return true;
}

// Direct process launch: absolute System32 path, no shell, hidden window.
inline bool runNetsh(const std::wstring& arguments, DWORD* exitCode, QString* details)
{
	std::wstring executable;
	if (!systemNetshPath(&executable, details)) return false;

	std::wstring commandLine = L"\\"" + executable + L"\\" " + arguments;
	std::vector<wchar_t> mutableLine(commandLine.begin(), commandLine.end());
	mutableLine.push_back(L'\0');

	STARTUPINFOW startup{};
	startup.cb = sizeof(startup);
	startup.dwFlags = STARTF_USESHOWWINDOW;
	startup.wShowWindow = SW_HIDE;
	PROCESS_INFORMATION process{};
	if (!CreateProcessW(executable.c_str(), mutableLine.data(), nullptr, nullptr, FALSE,
						CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process))
	{
		const DWORD error = GetLastError();
		if (details) *details = QStringLiteral("CreateProcessW(netsh.exe) failed: Windows error %1.").arg(error);
		qWarning() << "Internet Control: CreateProcessW failed:" << error;
		return false;
	}
	CloseHandle(process.hThread);
	const DWORD waitResult = WaitForSingleObject(process.hProcess, 30000);
	if (waitResult != WAIT_OBJECT_0)
	{
		const DWORD error = waitResult == WAIT_FAILED ? GetLastError() : ERROR_TIMEOUT;
		TerminateProcess(process.hProcess, error);
		WaitForSingleObject(process.hProcess, 5000);
		CloseHandle(process.hProcess);
		if (details) *details = QStringLiteral("netsh.exe timed out (Windows error %1).").arg(error);
		qWarning() << "Internet Control: netsh.exe wait failed or timed out:" << error;
		return false;
	}
	DWORD code = ERROR_GEN_FAILURE;
	const BOOL gotCode = GetExitCodeProcess(process.hProcess, &code);
	CloseHandle(process.hProcess);
	if (!gotCode)
	{
		const DWORD error = GetLastError();
		if (details) *details = QStringLiteral("GetExitCodeProcess failed: Windows error %1.").arg(error);
		qWarning() << "Internet Control: GetExitCodeProcess failed:" << error;
		return false;
	}
	if (exitCode) *exitCode = code;
	return true;
}

inline bool deleteOwnedRule(QString* details)
{
	bool exists = false;
	if (!queryRuleExists(&exists, details))
	{
		qWarning() << "Internet Control: cannot query owned rule:" << (details ? *details : QString());
		return false;
	}
	if (!exists)
	{
		if (details) *details = QStringLiteral("La regola VeyonBloccoInternet era già assente.");
		return true;
	}

	DWORD exitCode = ERROR_GEN_FAILURE;
	if (!runNetsh(L"advfirewall firewall delete rule name=VeyonBloccoInternet", &exitCode, details))
		return false;

	bool remains = true;
	QString verifyDetails;
	if (!queryRuleExists(&remains, &verifyDetails))
	{
		if (details) *details += QStringLiteral(" Verifica eliminazione non riuscita: ") + verifyDetails;
		return false;
	}
	if (remains)
	{
		if (details) *details = QStringLiteral("netsh delete returned %1 but the owned rule still exists.").arg(exitCode);
		qWarning() << "Internet Control: firewall rule still exists after deletion; exit code" << exitCode;
		return false;
	}
	if (exitCode != 0)
		qWarning() << "Internet Control: delete exit code" << exitCode
				   << "but COM confirms the named rule is absent.";
	return true;
}

inline bool blockInternet(QString* details = nullptr)
{
	QString operationDetails;
	if (!deleteOwnedRule(&operationDetails))
	{
		if (details) *details = operationDetails;
		return false;
	}

	DWORD exitCode = ERROR_GEN_FAILURE;
	const std::wstring arguments =
		std::wstring(L"advfirewall firewall add rule name=VeyonBloccoInternet "
					 L"dir=out action=block remoteip=") +
		RemoteIpRanges + L" profile=any enable=yes";
	if (!runNetsh(arguments, &exitCode, &operationDetails))
	{
		if (details) *details = operationDetails;
		return false;
	}
	if (exitCode != 0)
	{
		if (details) *details = QStringLiteral("netsh add rule failed with exit code %1.").arg(exitCode);
		qWarning() << "Internet Control: netsh add rule failed; exit code" << exitCode;
		return false;
	}

	bool exists = false;
	QString verifyDetails;
	if (!queryRuleExists(&exists, &verifyDetails) || !exists)
	{
		if (details) *details = QStringLiteral("Rule creation was not verified: %1").arg(verifyDetails);
		qWarning() << "Internet Control: rule verification failed:" << verifyDetails;
		return false;
	}

	FirewallProfileState profiles;
	QString profileDetails;
	if (!readFirewallProfiles(&profiles, &profileDetails))
	{
		if (details) *details = QStringLiteral("Regola creata, ma profili non verificabili: %1").arg(profileDetails);
		return false;
	}
	if (!profiles.allEnabled())
	{
		if (details) *details = QStringLiteral("Regola creata, ma firewall non attivo in tutti i profili: %1")
							.arg(profileDetails);
		qWarning() << "Internet Control: one or more firewall profiles are OFF:" << profileDetails;
		return false;
	}
	if (details)
		*details = QStringLiteral("Regola VeyonBloccoInternet verificata. Profili: %1.").arg(profileDetails);
	qInfo() << "Internet Control: outbound Internet block rule installed and verified:" << profileDetails;
	return true;
}

inline bool restoreInternet(QString* details = nullptr)
{
	QString operationDetails;
	if (!deleteOwnedRule(&operationDetails))
	{
		if (details) *details = operationDetails;
		return false;
	}

	FirewallProfileState profiles;
	QString profileDetails;
	if (readFirewallProfiles(&profiles, &profileDetails))
		operationDetails += QStringLiteral(" Profili firewall: ") + profileDetails + QLatin1Char('.');
	else
	{
		qWarning() << "Internet Control: rule removed but firewall profiles could not be read:" << profileDetails;
		operationDetails += QStringLiteral(" Stato profili non verificabile: ") + profileDetails;
	}

	if (details)
		*details = QStringLiteral("Regola VeyonBloccoInternet rimossa. %1").arg(operationDetails);
	qInfo() << "Internet Control: owned Internet block rule removed.";
	return true;
}
} // namespace InternetControl

#endif // _WIN32
