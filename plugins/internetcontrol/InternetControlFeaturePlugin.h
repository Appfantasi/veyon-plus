// SPDX-FileCopyrightText: 2026 Veyon Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "Feature.h"
#include "FeatureProviderInterface.h"

class InternetControlFeaturePlugin : public QObject, FeatureProviderInterface, PluginInterface
{
	Q_OBJECT
	Q_PLUGIN_METADATA(IID "io.veyon.Veyon.Plugins.InternetControl")
	Q_INTERFACES(PluginInterface FeatureProviderInterface)
public:
	explicit InternetControlFeaturePlugin(QObject* parent = nullptr);
	~InternetControlFeaturePlugin() override = default;

	Plugin::Uid uid() const override
	{
		return Plugin::Uid{QStringLiteral("8a1e4d2c-9b3f-4c7a-a6d1-5f8e2c4b9a01")};
	}

	QVersionNumber version() const override
	{
		return QVersionNumber(1, 0);
	}

	QString name() const override
	{
		return QStringLiteral("InternetControl");
	}

	QString description() const override
	{
		return tr("Disable and re-enable Internet access for wired and Wi-Fi connections");
	}

	QString vendor() const override
	{
		return QStringLiteral("Veyon Community");
	}

	QString copyright() const override
	{
		return QStringLiteral("Veyon Contributors");
	}

	const FeatureList& featureList() const override
	{
		return m_features;
	}

	bool controlFeature(Feature::Uid featureUid, Operation operation, const QVariantMap& arguments,
						const ComputerControlInterfaceList& computerControlInterfaces) override;

	bool handleFeatureMessage(VeyonServerInterface& server,
							  const MessageContext& messageContext,
							  const FeatureMessage& message) override;

private:
	enum class FeatureCommand {
		DisableInternet,
		EnableInternet
	};

	static void setInternetEnabled(bool enabled);

	const Feature m_disableInternetFeature;
	const Feature m_enableInternetFeature;
	const FeatureList m_features;
};
