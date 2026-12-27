// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QTimer>

#include "Feature.h"
#include "FeatureProviderInterface.h"

class UsbStorageControlPlugin final : public QObject,
									 public FeatureProviderInterface,
									 public PluginInterface
{
	Q_OBJECT
	Q_PLUGIN_METADATA(IID "io.veyon.Veyon.Plugins.UsbStorageControl")
	Q_INTERFACES(PluginInterface FeatureProviderInterface)

public:
	enum class Command
	{
		Execute = 1
	};
	Q_ENUM(Command)

	explicit UsbStorageControlPlugin(QObject* parent = nullptr);
	~UsbStorageControlPlugin() override = default;

	Plugin::Uid uid() const override
	{
		return Plugin::Uid{QStringLiteral("8d3c7f61-0a62-4b9d-9f4e-6b9b01c9b101")};
	}

	QVersionNumber version() const override
	{
		return QVersionNumber(1, 0);
	}

	QString name() const override
	{
		return QStringLiteral("UsbStorageControl");
	}

	QString description() const override
	{
		return tr("Block and restore USB storage devices on selected computers.");
	}

	QString vendor() const override
	{
		return QStringLiteral("Appfantasi");
	}

	QString copyright() const override
	{
		return QStringLiteral("Copyright (C) Appfantasi");
	}

	const FeatureList& featureList() const override;

	bool controlFeature(Feature::Uid featureUid,
						Operation operation,
						const QVariantMap& arguments,
						const ComputerControlInterfaceList& computerControlInterfaces) override;

	bool startFeature(VeyonMasterInterface& master,
					  const Feature& feature,
					  const ComputerControlInterfaceList& computerControlInterfaces) override;

	bool handleFeatureMessage(VeyonServerInterface& server,
							  const MessageContext& messageContext,
							  const FeatureMessage& message) override;

	bool handleFeatureMessage(VeyonWorkerInterface& worker,
							  const FeatureMessage& message) override;

private:
	static bool isUsbFeature(Feature::Uid featureUid);

	const Feature m_blockUsbFeature;
	const Feature m_allowUsbFeature;
	const FeatureList m_features;
	QTimer m_enforcementTimer;
};
