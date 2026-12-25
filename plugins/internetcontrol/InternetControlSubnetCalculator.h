// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QString>

class InternetControlSubnetCalculator
{
public:
	struct Result
	{
		QString network;
		QString cidr;
		QString broadcast;
		QString firstHost;
		QString lastHost;
		quint64 totalAddresses = 0;
		quint64 usableHosts = 0;
		int prefixLength = 0;
	};

	// Accepts an IPv4 address and either a dotted-decimal mask or /prefix.
	static bool calculateIPv4(const QString& address, const QString& maskOrPrefix,
							 Result* result, QString* error = nullptr);
};
