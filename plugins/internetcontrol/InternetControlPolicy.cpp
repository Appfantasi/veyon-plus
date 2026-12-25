// SPDX-License-Identifier: GPL-2.0-or-later
#ifdef _WIN32
#include "InternetControlPolicy.h"

#include <winsock2.h>
#include <windows.h>
#include <fwpmu.h>
#ifdef __MINGW32__
#include <initguid.h>
#ifndef FWPM_PROVIDER_FLAG_PERSISTENT
#define FWPM_PROVIDER_FLAG_PERSISTENT 0x00000001
#endif
#ifndef FWPM_SUBLAYER_FLAG_PERSISTENT
#define FWPM_SUBLAYER_FLAG_PERSISTENT 0x00000001
#endif
#ifndef FWPM_FILTER_FLAG_PERSISTENT
#define FWPM_FILTER_FLAG_PERSISTENT 0x00000001
#endif
DEFINE_GUID(FWPM_LAYER_ALE_AUTH_CONNECT_V4, 0xc38d57d1, 0x05a7, 0x4c33, 0x90, 0x4f, 0x7f, 0xbc, 0xee, 0xe6, 0x0e, 0x82);
DEFINE_GUID(FWPM_LAYER_ALE_AUTH_CONNECT_V6, 0x4a72393b, 0x319f, 0x44bc, 0x84, 0xc3, 0xba, 0x54, 0xdc, 0xb3, 0xb6, 0xb4);
DEFINE_GUID(FWPM_CONDITION_IP_REMOTE_ADDRESS, 0xb235ae9a, 0x1d64, 0x49b8, 0xa4, 0x4c, 0x5f, 0xf3, 0xd9, 0x09, 0x50, 0x45);
#endif
#include <ws2tcpip.h>
#include <QHostAddress>
#include <QAbstractSocket>
#include <QStringList>

#include <array>
#include <cstring>

namespace
{
const GUID ProviderKey =
	{0x6a9c5e11,0x9b2d,0x4e3a,{0xa1,0x72,0x42,0x91,0x7d,0x11,0x00,0x01}};
const GUID SublayerKey =
	{0x6a9c5e12,0x9b2d,0x4e3a,{0xa1,0x72,0x42,0x91,0x7d,0x11,0x00,0x02}};

struct FilterId
{
	GUID key;
	const wchar_t* name;
};

const std::array<FilterId, 12> FilterIds{{
	{{0x6a9c5e20,0x9b2d,0x4e3a,{0xa1,0x72,0x42,0x91,0x7d,0x11,0x00,0x10}}, L"Allow IPv4 loopback"},
	{{0x6a9c5e21,0x9b2d,0x4e3a,{0xa1,0x72,0x42,0x91,0x7d,0x11,0x00,0x11}}, L"Allow IPv4 private 10/8"},
	{{0x6a9c5e22,0x9b2d,0x4e3a,{0xa1,0x72,0x42,0x91,0x7d,0x11,0x00,0x12}}, L"Allow IPv4 private 172.16/12"},
	{{0x6a9c5e23,0x9b2d,0x4e3a,{0xa1,0x72,0x42,0x91,0x7d,0x11,0x00,0x13}}, L"Allow IPv4 private 192.168/16"},
	{{0x6a9c5e24,0x9b2d,0x4e3a,{0xa1,0x72,0x42,0x91,0x7d,0x11,0x00,0x14}}, L"Allow IPv4 link-local"},
	{{0x6a9c5e25,0x9b2d,0x4e3a,{0xa1,0x72,0x42,0x91,0x7d,0x11,0x00,0x15}}, L"Block other IPv4 destinations"},
	{{0x6a9c5e26,0x9b2d,0x4e3a,{0xa1,0x72,0x42,0x91,0x7d,0x11,0x00,0x16}}, L"Allow IPv6 loopback"},
	{{0x6a9c5e27,0x9b2d,0x4e3a,{0xa1,0x72,0x42,0x91,0x7d,0x11,0x00,0x17}}, L"Allow IPv6 unique-local"},
	{{0x6a9c5e28,0x9b2d,0x4e3a,{0xa1,0x72,0x42,0x91,0x7d,0x11,0x00,0x18}}, L"Allow IPv6 link-local"},
	{{0x6a9c5e29,0x9b2d,0x4e3a,{0xa1,0x72,0x42,0x91,0x7d,0x11,0x00,0x19}}, L"Block other IPv6 destinations"},
	{{0x6a9c5e2a,0x9b2d,0x4e3a,{0xa1,0x72,0x42,0x91,0x7d,0x11,0x00,0x1a}}, L"Reserved policy filter 1"},
	{{0x6a9c5e2b,0x9b2d,0x4e3a,{0xa1,0x72,0x42,0x91,0x7d,0x11,0x00,0x1b}}, L"Reserved policy filter 2"}
}};

bool addProviderAndSublayer(HANDLE engine)
{
	FWPM_PROVIDER0 provider{};
	provider.providerKey = ProviderKey;
	provider.displayData.name = const_cast<wchar_t*>(L"Veyon Plus Internet Control");
	provider.displayData.description = const_cast<wchar_t*>(L"Internet-only filtering policy managed by Veyon Plus");
	provider.flags = FWPM_PROVIDER_FLAG_PERSISTENT;
	DWORD status = FwpmProviderAdd0(engine, &provider, nullptr);
	if (status != ERROR_SUCCESS && status != static_cast<DWORD>(FWP_E_ALREADY_EXISTS))
		return false;

	FWPM_SUBLAYER0 sublayer{};
	sublayer.subLayerKey = SublayerKey;
	sublayer.displayData.name = const_cast<wchar_t*>(L"Veyon Plus Internet Control");
	sublayer.displayData.description = const_cast<wchar_t*>(L"Veyon Plus managed allow-LAN/block-Internet sublayer");
	sublayer.flags = FWPM_SUBLAYER_FLAG_PERSISTENT;
	sublayer.providerKey = const_cast<GUID*>(&ProviderKey);
	sublayer.weight = 0x7fff;
	status = FwpmSubLayerAdd0(engine, &sublayer, nullptr);
	return status == ERROR_SUCCESS || status == static_cast<DWORD>(FWP_E_ALREADY_EXISTS);
}

GUID customFilterKey(bool ipv6, unsigned int index)
{
	GUID key{0x6a9c5e40,0x9b2d,0x4e3a,{0xa1,0x72,0x42,0x91,0x7d,0x11,0x01,0x00}};
	key.Data4[5] = ipv6 ? 1 : 0;
	key.Data4[6] = static_cast<BYTE>((index >> 8) & 0xff);
	key.Data4[7] = static_cast<BYTE>(index & 0xff);
	return key;
}

bool deleteFilter(HANDLE engine, const GUID& key)
{
	const DWORD status = FwpmFilterDeleteByKey0(engine, &key);
	return status == ERROR_SUCCESS || status == static_cast<DWORD>(FWP_E_FILTER_NOT_FOUND);
}

bool removeOwnedFilters(HANDLE engine)
{
	bool success = true;
	for (const auto& id : FilterIds)
		success = deleteFilter(engine, id.key) && success;
	for (unsigned int i = 0; i < 32; ++i)
	{
		const auto v4 = customFilterKey(false, i);
		const auto v6 = customFilterKey(true, i);
		success = deleteFilter(engine, v4) && success;
		success = deleteFilter(engine, v6) && success;
	}
	return success;
}

bool removeOwnedProviderAndSublayer(HANDLE engine)
{
	const DWORD sublayerStatus = FwpmSubLayerDeleteByKey0(engine, &SublayerKey);
	if (sublayerStatus != ERROR_SUCCESS && sublayerStatus != static_cast<DWORD>(FWP_E_SUBLAYER_NOT_FOUND))
		return false;

	const DWORD providerStatus = FwpmProviderDeleteByKey0(engine, &ProviderKey);
	return providerStatus == ERROR_SUCCESS || providerStatus == static_cast<DWORD>(FWP_E_PROVIDER_NOT_FOUND);
}

bool filterExists(HANDLE engine, const GUID& key, bool expected)
{
	FWPM_FILTER0* filter = nullptr;
	const DWORD status = FwpmFilterGetByKey0(engine, &key, &filter);
	if (filter)
		FwpmFreeMemory0(reinterpret_cast<void**>(&filter));
	return expected ? status == ERROR_SUCCESS : status == static_cast<DWORD>(FWP_E_FILTER_NOT_FOUND);
}

bool verifyOwnedPolicy(HANDLE engine, bool blocked, int customCount)
{
	for (size_t i = 0; i < 10; ++i)
	{
		if (!filterExists(engine, FilterIds[i].key, blocked))
			return false;
	}
	for (size_t i = 10; i < FilterIds.size(); ++i)
	{
		if (!filterExists(engine, FilterIds[i].key, false))
			return false;
	}
	for (unsigned int i = 0; i < 32; ++i)
	{
		const auto v4 = customFilterKey(false, i);
		const auto v6 = customFilterKey(true, i);
		if (i < static_cast<unsigned int>(customCount))
		{
			if (blocked && !filterExists(engine, v4, true) && !filterExists(engine, v6, true))
				return false;
		}
		else if (!filterExists(engine, v4, false) || !filterExists(engine, v6, false))
			return false;
	}
	return true;
}

bool addCustomSubnet(HANDLE engine, const QString& cidr, unsigned int index)
{
	const auto parsed = QHostAddress::parseSubnet(cidr);
	if (parsed.first.isNull() || parsed.second <= 0)
		return false;

	FWPM_FILTER0 filter{};
	filter.flags = FWPM_FILTER_FLAG_PERSISTENT;
	filter.providerKey = const_cast<GUID*>(&ProviderKey);
	filter.subLayerKey = SublayerKey;
	filter.weight.type = FWP_UINT8;
	filter.weight.uint8 = 15;
	filter.action.type = FWP_ACTION_PERMIT;
	filter.displayData.name = const_cast<wchar_t*>(L"Veyon Plus trusted laboratory subnet");

	if (parsed.first.protocol() == QAbstractSocket::IPv4Protocol)
	{
		if (parsed.second > 32)
			return false;
		bool ok = false;
		const quint32 address = parsed.first.toIPv4Address(&ok);
		if (!ok)
			return false;
		FWP_V4_ADDR_AND_MASK subnet{};
		const quint32 mask = parsed.second == 0 ? 0u : (0xffffffffu << (32 - parsed.second));
		subnet.addr = htonl(address & mask);
		subnet.mask = htonl(mask);
		FWP_CONDITION_VALUE0 value{};
		value.type = FWP_V4_ADDR_MASK;
		value.v4AddrMask = &subnet;
		FWPM_FILTER_CONDITION0 condition{};
		condition.fieldKey = FWPM_CONDITION_IP_REMOTE_ADDRESS;
		condition.matchType = FWP_MATCH_EQUAL;
		condition.conditionValue = value;
		filter.filterKey = customFilterKey(false, index);
		filter.layerKey = FWPM_LAYER_ALE_AUTH_CONNECT_V4;
		filter.numFilterConditions = 1;
		filter.filterCondition = &condition;
	}
	else if (parsed.first.protocol() == QAbstractSocket::IPv6Protocol)
	{
		if (parsed.second > 128)
			return false;
		FWP_V6_ADDR_AND_MASK subnet{};
		auto address = parsed.first.toIPv6Address();
		int remainingBits = parsed.second;
		for (int byte = 0; byte < 16; ++byte)
		{
			if (remainingBits >= 8)
				remainingBits -= 8;
			else if (remainingBits > 0)
			{
				address.c[byte] &= static_cast<unsigned char>(0xffu << (8 - remainingBits));
				remainingBits = 0;
			}
			else
				address.c[byte] = 0;
		}
		memcpy(subnet.addr, address.c, sizeof(subnet.addr));
		subnet.prefixLength = static_cast<UINT8>(parsed.second);
		FWP_CONDITION_VALUE0 value{};
		value.type = FWP_V6_ADDR_MASK;
		value.v6AddrMask = &subnet;
		FWPM_FILTER_CONDITION0 condition{};
		condition.fieldKey = FWPM_CONDITION_IP_REMOTE_ADDRESS;
		condition.matchType = FWP_MATCH_EQUAL;
		condition.conditionValue = value;
		filter.filterKey = customFilterKey(true, index);
		filter.layerKey = FWPM_LAYER_ALE_AUTH_CONNECT_V6;
		filter.numFilterConditions = 1;
		filter.filterCondition = &condition;
	}
	else
		return false;

	return FwpmFilterAdd0(engine, &filter, nullptr, nullptr) == ERROR_SUCCESS;
}

bool addV4(HANDLE engine, size_t index, const char* address, const char* mask, bool block)
{
	FWP_V4_ADDR_AND_MASK subnet{};
	subnet.addr = inet_addr(address);
	subnet.mask = inet_addr(mask);
	FWP_CONDITION_VALUE0 value{};
	value.type = FWP_V4_ADDR_MASK;
	value.v4AddrMask = &subnet;
	FWPM_FILTER_CONDITION0 condition{};
	condition.fieldKey = FWPM_CONDITION_IP_REMOTE_ADDRESS;
	condition.matchType = FWP_MATCH_EQUAL;
	condition.conditionValue = value;
	FWPM_FILTER0 filter{};
	filter.filterKey = FilterIds[index].key;
	filter.displayData.name = const_cast<wchar_t*>(FilterIds[index].name);
	filter.flags = FWPM_FILTER_FLAG_PERSISTENT;
	filter.providerKey = const_cast<GUID*>(&ProviderKey);
	filter.layerKey = FWPM_LAYER_ALE_AUTH_CONNECT_V4;
	filter.subLayerKey = SublayerKey;
	filter.weight.type = FWP_UINT8;
	filter.weight.uint8 = block ? 1 : 15;
	filter.action.type = block ? FWP_ACTION_BLOCK : FWP_ACTION_PERMIT;
	if (!block)
	{
		filter.numFilterConditions = 1;
		filter.filterCondition = &condition;
	}
	return FwpmFilterAdd0(engine, &filter, nullptr, nullptr) == ERROR_SUCCESS;
}

bool addV6(HANDLE engine, size_t index, const wchar_t* address, UINT8 prefix, bool block)
{
	FWP_V6_ADDR_AND_MASK subnet{};
	if (InetPtonW(AF_INET6, address, subnet.addr) != 1)
		return false;
	subnet.prefixLength = prefix;
	FWP_CONDITION_VALUE0 value{};
	value.type = FWP_V6_ADDR_MASK;
	value.v6AddrMask = &subnet;
	FWPM_FILTER_CONDITION0 condition{};
	condition.fieldKey = FWPM_CONDITION_IP_REMOTE_ADDRESS;
	condition.matchType = FWP_MATCH_EQUAL;
	condition.conditionValue = value;
	FWPM_FILTER0 filter{};
	filter.filterKey = FilterIds[index].key;
	filter.displayData.name = const_cast<wchar_t*>(FilterIds[index].name);
	filter.flags = FWPM_FILTER_FLAG_PERSISTENT;
	filter.providerKey = const_cast<GUID*>(&ProviderKey);
	filter.layerKey = FWPM_LAYER_ALE_AUTH_CONNECT_V6;
	filter.subLayerKey = SublayerKey;
	filter.weight.type = FWP_UINT8;
	filter.weight.uint8 = block ? 1 : 15;
	filter.action.type = block ? FWP_ACTION_BLOCK : FWP_ACTION_PERMIT;
	if (!block)
	{
		filter.numFilterConditions = 1;
		filter.filterCondition = &condition;
	}
	return FwpmFilterAdd0(engine, &filter, nullptr, nullptr) == ERROR_SUCCESS;
}

bool addBlockAll(HANDLE engine, size_t index, const GUID& layer)
{
	FWPM_FILTER0 filter{};
	filter.filterKey = FilterIds[index].key;
	filter.displayData.name = const_cast<wchar_t*>(FilterIds[index].name);
	filter.flags = FWPM_FILTER_FLAG_PERSISTENT;
	filter.providerKey = const_cast<GUID*>(&ProviderKey);
	filter.layerKey = layer;
	filter.subLayerKey = SublayerKey;
	filter.weight.type = FWP_UINT8;
	filter.weight.uint8 = 1;
	filter.action.type = FWP_ACTION_BLOCK;
	return FwpmFilterAdd0(engine, &filter, nullptr, nullptr) == ERROR_SUCCESS;
}
}

bool InternetControlPolicy::setInternetBlocked(bool blocked, const QStringList& trustedSubnets)
{
	HANDLE engine = nullptr;
	if (FwpmEngineOpen0(nullptr, RPC_C_AUTHN_WINNT, nullptr, nullptr, &engine) != ERROR_SUCCESS)
		return false;

	bool success = FwpmTransactionBegin0(engine, 0) == ERROR_SUCCESS;
	if (success)
	{
		success = removeOwnedFilters(engine);
		if (success && blocked)
		{
			success = addProviderAndSublayer(engine)
				&& addV4(engine, 0, "127.0.0.0", "255.0.0.0", false)
				&& addV4(engine, 1, "10.0.0.0", "255.0.0.0", false)
				&& addV4(engine, 2, "172.16.0.0", "255.240.0.0", false)
				&& addV4(engine, 3, "192.168.0.0", "255.255.0.0", false)
				&& addV4(engine, 4, "169.254.0.0", "255.255.0.0", false)
				&& addBlockAll(engine, 5, FWPM_LAYER_ALE_AUTH_CONNECT_V4)
				&& addV6(engine, 6, L"::1", 128, false)
				&& addV6(engine, 7, L"fc00::", 7, false)
				&& addV6(engine, 8, L"fe80::", 10, false)
				&& addBlockAll(engine, 9, FWPM_LAYER_ALE_AUTH_CONNECT_V6);
			if (success)
			{
				if (trustedSubnets.size() > 32)
					success = false;
				for (int i = 0; success && i < trustedSubnets.size(); ++i)
					success = addCustomSubnet(engine, trustedSubnets.at(i), static_cast<unsigned int>(i));
			}
		}
		if (success && !blocked)
			success = removeOwnedProviderAndSublayer(engine);
		if (success)
			success = verifyOwnedPolicy(engine, blocked, blocked ? trustedSubnets.size() : 0);
		if (success)
		{
			if (FwpmTransactionCommit0(engine) != ERROR_SUCCESS)
			{
				FwpmTransactionAbort0(engine);
				success = false;
			}
		}
		else
			FwpmTransactionAbort0(engine);
	}
	FwpmEngineClose0(engine);
	return success;
}
#endif
