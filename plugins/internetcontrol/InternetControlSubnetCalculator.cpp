// SPDX-License-Identifier: GPL-2.0-or-later
#include "InternetControlSubnetCalculator.h"

#include <QStringList>

namespace
{
bool parseIPv4(const QString& text, quint32* value)
{
	const QStringList parts = text.trimmed().split(QLatin1Char('.'));
	if (parts.size() != 4)
		return false;

	quint32 parsed = 0;
	for (const QString& part : parts)
	{
		bool ok = false;
		const uint octet = part.toUInt(&ok, 10);
		if (!ok || octet > 255 || part.isEmpty())
			return false;
		parsed = (parsed << 8) | octet;
	}
	*value = parsed;
	return true;
}

QString formatIPv4(quint32 value)
{
	return QStringLiteral("%1.%2.%3.%4")
		.arg((value >> 24) & 0xff)
		.arg((value >> 16) & 0xff)
		.arg((value >> 8) & 0xff)
		.arg(value & 0xff);
}

bool parseMask(const QString& text, int* prefix)
{
	const QString value = text.trimmed();
	if (value.startsWith(QLatin1Char('/')))
	{
		bool ok = false;
		const int length = value.mid(1).toInt(&ok);
		if (!ok || length < 0 || length > 32)
			return false;
		*prefix = length;
		return true;
	}

	bool ok = false;
	const int length = value.toInt(&ok);
	if (ok)
	{
		if (length < 0 || length > 32)
			return false;
		*prefix = length;
		return true;
	}

	quint32 mask = 0;
	if (!parseIPv4(value, &mask))
		return false;

	bool zeroSeen = false;
	int bits = 0;
	for (int bit = 31; bit >= 0; --bit)
	{
		const bool set = (mask & (quint32(1) << bit)) != 0;
		if (set && zeroSeen)
			return false;
		if (set)
			++bits;
		else
			zeroSeen = true;
	}
	*prefix = bits;
	return true;
}
}

bool InternetControlSubnetCalculator::calculateIPv4(const QString& address,
													 const QString& maskOrPrefix,
													 Result* result,
													 QString* error)
{
	if (!result)
	{
		if (error) *error = QStringLiteral("Risultato non disponibile.");
		return false;
	}

	quint32 ip = 0;
	int prefix = 0;
	if (!parseIPv4(address, &ip))
	{
		if (error) *error = QStringLiteral("Indirizzo IPv4 non valido.");
		return false;
	}
	if (!parseMask(maskOrPrefix, &prefix))
	{
		if (error) *error = QStringLiteral("Maschera non valida: usa una maschera continua o un prefisso da 0 a 32.");
		return false;
	}

	const quint32 mask = prefix == 0 ? 0u : (0xffffffffu << (32 - prefix));
	const quint32 network = ip & mask;
	const quint32 broadcast = network | ~mask;
	const quint64 total = quint64(1) << (32 - prefix);

	Result calculated;
	calculated.network = formatIPv4(network);
	calculated.cidr = QStringLiteral("%1/%2").arg(calculated.network).arg(prefix);
	calculated.broadcast = formatIPv4(broadcast);
	calculated.prefixLength = prefix;
	calculated.totalAddresses = total;

	if (prefix <= 30)
	{
		calculated.firstHost = formatIPv4(network + 1);
		calculated.lastHost = formatIPv4(broadcast - 1);
		calculated.usableHosts = total - 2;
	}
	else if (prefix == 31)
	{
		calculated.firstHost = formatIPv4(network);
		calculated.lastHost = formatIPv4(broadcast);
		calculated.usableHosts = 2;
	}
	else
	{
		calculated.firstHost = formatIPv4(network);
		calculated.lastHost = formatIPv4(network);
		calculated.usableHosts = 1;
	}

	*result = calculated;
	if (error) error->clear();
	return true;
}
