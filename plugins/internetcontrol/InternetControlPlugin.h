// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "Feature.h"
#include "FeatureProviderInterface.h"

#include <QHash>
#include <QPointer>
#include <QUuid>

class QDialog;
class QTableWidget;

class InternetControlPlugin final : public QObject,
									 public FeatureProviderInterface,
									 public PluginInterface
{
	Q_OBJECT
	Q_PLUGIN_METADATA(IID "io.veyon.Veyon.Plugins.InternetControl")
	Q_INTERFACES(PluginInterface FeatureProviderInterface)

public:
	enum class Command { Execute = 1, Applied = 2, Failed = 3 };
	Q_ENUM(Command)

	explicit InternetControlPlugin(QObject* parent = nullptr);
	~InternetControlPlugin() override = default;

	Plugin::Uid uid() const override
	{
		return Plugin::Uid{QStringLiteral("8d3c7f61-0a62-4b9d-9f4e-6b9b01c9a101")};
	}
	QVersionNumber version() const override { return QVersionNumber(1, 0); }
	QString name() const override { return QStringLiteral("InternetControl"); }
	QString description() const override { return tr("Block Internet access while keeping the local Veyon network available."); }
	QString vendor() const override { return QStringLiteral("Appfantasi"); }
	QString copyright() const override { return QStringLiteral("Copyright (C) Appfantasi"); }

	const FeatureList& featureList() const override;
	bool controlFeature(Feature::Uid featureUid, Operation operation, const QVariantMap& arguments,
						const ComputerControlInterfaceList& computerControlInterfaces) override;
	bool startFeature(VeyonMasterInterface& master, const Feature& feature,
					  const ComputerControlInterfaceList& computerControlInterfaces) override;
	bool handleFeatureMessage(VeyonServerInterface& server, const MessageContext& messageContext,
							  const FeatureMessage& message) override;
	bool handleFeatureMessageFromWorker(VeyonServerInterface& server,
											const FeatureMessage& message) override;
	bool handleFeatureMessage(VeyonWorkerInterface& worker, const FeatureMessage& message) override;
	bool handleFeatureMessage(ComputerControlInterface::Pointer computerControlInterface,
							  const FeatureMessage& message) override;

private:
	static bool isInternetFeature(Feature::Uid featureUid);
	void markMasterRequestPending(const QString& requestId, const QString& computerName);
	void updateMasterStatus(const QString& computerName, const QString& status, const QString& details);

	const Feature m_blockInternetFeature;
	const Feature m_restoreInternetFeature;
	const FeatureList m_features;
	QHash<QUuid, MessageContext> m_pendingMasterContexts;
	QHash<QString, QString> m_latestRequestByComputer;
	QPointer<QDialog> m_statusDialog;
	QPointer<QTableWidget> m_statusTable;
};
