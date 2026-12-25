// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <QTimer>
#include <QHash>
#include <QPointer>
#include <QUuid>
#include "FeatureProviderInterface.h"

class QDialog;
class QTableWidget;

class USBStorageControlFeaturePlugin final : public QObject, FeatureProviderInterface, PluginInterface
{
	Q_OBJECT
	Q_PLUGIN_METADATA(IID "io.veyon.Veyon.Plugins.USBStorageControl")
	Q_INTERFACES(PluginInterface FeatureProviderInterface)

public:
	enum class Command { BlockStorage = 1, AllowStorage = 2, PolicyApplied = 3, PolicyFailed = 4 };
	Q_ENUM(Command)

	explicit USBStorageControlFeaturePlugin(QObject* parent = nullptr);

	Plugin::Uid uid() const override
	{
		return Plugin::Uid{QStringLiteral("8d3c7f61-0a62-4b9d-9f4e-6b9b01c9b101")};
	}
	QVersionNumber version() const override { return QVersionNumber(0, 1); }
	QString name() const override { return QStringLiteral("USBStorageControl"); }
	QString description() const override { return tr("Block USB storage devices without disabling other USB peripherals"); }
	QString vendor() const override { return QStringLiteral("Appfantasi"); }
	QString copyright() const override { return QStringLiteral("Copyright (C) Appfantasi"); }

	const FeatureList& featureList() const override { return m_features; }
	bool controlFeature(Feature::Uid featureUid, Operation operation, const QVariantMap& arguments,
						const ComputerControlInterfaceList& computerControlInterfaces) override;
	bool startFeature(VeyonMasterInterface& master, const Feature& feature,
					  const ComputerControlInterfaceList& computerControlInterfaces) override;
	bool handleFeatureMessage(VeyonServerInterface& server, const MessageContext& messageContext,
							  const FeatureMessage& message) override;
	bool handleFeatureMessage(VeyonWorkerInterface& worker, const FeatureMessage& message) override;
	bool handleFeatureMessage(ComputerControlInterface::Pointer computerControlInterface, const FeatureMessage& message) override;
	bool handleFeatureMessageFromWorker(VeyonServerInterface& server, const FeatureMessage& message) override;

private:
	void enforceWhileBlocked();
	void markMasterRequestPending(const QString& requestId, const QString& computerName);
	void updateMasterStatus(const QString& computerName, const QString& status, const QString& details);

	const Feature m_feature;
	const FeatureList m_features;
	QTimer m_enforcementTimer;
	QHash<QUuid, MessageContext> m_pendingMasterContexts;
	QHash<QString, QString> m_latestRequestByComputer;
	QPointer<QDialog> m_statusDialog;
	QPointer<QTableWidget> m_statusTable;
};
