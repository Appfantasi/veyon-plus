// SPDX-FileCopyrightText: 2026 Veyon Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "Feature.h"
#include "FeatureProviderInterface.h"

class UsbStorageFeaturePlugin : public QObject, FeatureProviderInterface, PluginInterface
{
	Q_OBJECT
	Q_PLUGIN_METADATA(IID "io.veyon.Veyon.Plugins.UsbStorage")
	Q_INTERFACES(PluginInterface FeatureProviderInterface)
public:
	explicit UsbStorageFeaturePlugin(QObject* parent = nullptr);
	~UsbStorageFeaturePlugin() override = default;

	Plugin::Uid uid() const override
	{
		return Plugin::Uid{QStringLiteral("c4d5e6f7-8a9b-4012-9cde-4f5a6b7c8d9e")};
	}

	QVersionNumber version() const override
	{
		return QVersionNumber(1, 0);
	}

	QString name() const override
	{
		return QStringLiteral("UsbStorage");
	}

	QString description() const override
	{
		return tr("Disable and re-enable USB mass storage devices");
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
		DisableUsbStorage,
		EnableUsbStorage
	};

	static void setUsbStorageEnabled(bool enabled);

	const Feature m_disableUsbFeature;
	const Feature m_enableUsbFeature;
	const FeatureList m_features;
};
