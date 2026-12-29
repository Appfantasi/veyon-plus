// SPDX-FileCopyrightText: 2026 Veyon Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "InternetControlFeaturePlugin.h"

#include <QProcess>

#include "VeyonCore.h"

namespace
{
const QString RuleNameV4 = QStringLiteral("VeyonBlockInternet_IPv4");
const QString RuleNameV6 = QStringLiteral("VeyonBlockInternet_IPv6");

void runNetsh(const QStringList& args)
{
	QProcess proc;
	proc.start(QStringLiteral("netsh"), args);
	proc.waitForFinished(10000);
}
}

InternetControlFeaturePlugin::InternetControlFeaturePlugin(QObject* parent) :
	QObject(parent),
	m_disableInternetFeature(Feature(QStringLiteral("DisableInternet"),
									 Feature::Flag::Action | Feature::Flag::AllComponents,
									 Feature::Uid("d1b2c3a4-5e6f-4789-8abc-1d2e3f4a5b6c"),
									 Feature::Uid(),
									 tr("Disable Internet"), {},
									 tr("Disable Internet access (wired & Wi-Fi) while keeping Veyon LAN active."),
									 QStringLiteral(":/internetcontrol/internet-off.png"))),
	m_enableInternetFeature(Feature(QStringLiteral("EnableInternet"),
									Feature::Flag::Action | Feature::Flag::AllComponents,
									Feature::Uid("e2c3d4b5-6f7a-4890-9bcd-2e3f4a5b6c7d"),
									Feature::Uid(),
									tr("Enable Internet"), {},
									tr("Re-enable Internet access (wired & Wi-Fi) on selected computers."),
									QStringLiteral(":/internetcontrol/internet-on.png"))),
	m_features({m_disableInternetFeature, m_enableInternetFeature})
{
}

bool InternetControlFeaturePlugin::controlFeature(Feature::Uid featureUid,
												  Operation operation,
												  const QVariantMap& arguments,
												  const ComputerControlInterfaceList& computerControlInterfaces)
{
	Q_UNUSED(arguments)

	if (operation != Operation::Start)
	{
		return false;
	}

	if (featureUid == m_disableInternetFeature.uid())
	{
		sendFeatureMessage(FeatureMessage{featureUid, FeatureCommand::DisableInternet},
						   computerControlInterfaces);
		return true;
	}

	if (featureUid == m_enableInternetFeature.uid())
	{
		sendFeatureMessage(FeatureMessage{featureUid, FeatureCommand::EnableInternet},
						   computerControlInterfaces);
		return true;
	}

	return false;
}

bool InternetControlFeaturePlugin::handleFeatureMessage(VeyonServerInterface& server,
														const MessageContext& messageContext,
														const FeatureMessage& message)
{
	Q_UNUSED(server)
	Q_UNUSED(messageContext)

	if (message.featureUid() == m_disableInternetFeature.uid() ||
		message.featureUid() == m_enableInternetFeature.uid())
	{
		const bool enable = (message.command<FeatureCommand>() == FeatureCommand::EnableInternet);
		setInternetEnabled(enable);
		return true;
	}

	return false;
}

void InternetControlFeaturePlugin::setInternetEnabled(bool enabled)
{
#ifdef Q_OS_WIN
	// Remove any existing Veyon Internet block rules first
	runNetsh({QStringLiteral("advfirewall"), QStringLiteral("firewall"),
			  QStringLiteral("delete"), QStringLiteral("rule"),
			  QStringLiteral("name=") + RuleNameV4});
	runNetsh({QStringLiteral("advfirewall"), QStringLiteral("firewall"),
			  QStringLiteral("delete"), QStringLiteral("rule"),
			  QStringLiteral("name=") + RuleNameV6});

	if (!enabled)
	{
		// Block all public IPv4 ranges on both wired (lan) and Wi-Fi (wireless) interfaces,
		// preserving RFC1918 private LANs, loopback, and link-local so Veyon stays connected.
		const QString publicIpv4Ranges = QStringLiteral(
			"0.0.0.0-9.255.255.255,"
			"11.0.0.0-126.255.255.255,"
			"128.0.0.0-169.253.255.255,"
			"169.255.0.0-172.15.255.255,"
			"172.32.0.0-192.167.255.255,"
			"192.169.0.0-223.255.255.255");

		runNetsh({QStringLiteral("advfirewall"), QStringLiteral("firewall"),
				  QStringLiteral("add"), QStringLiteral("rule"),
				  QStringLiteral("name=") + RuleNameV4,
				  QStringLiteral("dir=out"),
				  QStringLiteral("action=block"),
				  QStringLiteral("profile=any"),
				  QStringLiteral("interfacetype=lan,wireless"),
				  QStringLiteral("remoteip=") + publicIpv4Ranges,
				  QStringLiteral("enable=yes")});

		runNetsh({QStringLiteral("advfirewall"), QStringLiteral("firewall"),
				  QStringLiteral("add"), QStringLiteral("rule"),
				  QStringLiteral("name=") + RuleNameV6,
				  QStringLiteral("dir=out"),
				  QStringLiteral("action=block"),
				  QStringLiteral("profile=any"),
				  QStringLiteral("interfacetype=lan,wireless"),
				  QStringLiteral("remoteip=2000::/3"),
				  QStringLiteral("enable=yes")});
	}
#else
	Q_UNUSED(enabled)
#endif
}
