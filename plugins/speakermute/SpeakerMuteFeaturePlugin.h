// SPDX-FileCopyrightText: 2026 Veyon Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "Feature.h"
#include "FeatureProviderInterface.h"

class SpeakerMuteFeaturePlugin : public QObject, FeatureProviderInterface, PluginInterface
{
	Q_OBJECT
	Q_PLUGIN_METADATA(IID "io.veyon.Veyon.Plugins.SpeakerMute")
	Q_INTERFACES(PluginInterface FeatureProviderInterface)
public:
	explicit SpeakerMuteFeaturePlugin(QObject* parent = nullptr);
	~SpeakerMuteFeaturePlugin() override = default;

	Plugin::Uid uid() const override
	{
		return Plugin::Uid{QStringLiteral("f3a4b5c6-7d8e-4901-8abc-3e4f5a6b7c8d")};
	}

	QVersionNumber version() const override
	{
		return QVersionNumber(1, 0);
	}

	QString name() const override
	{
		return QStringLiteral("SpeakerMute");
	}

	QString description() const override
	{
		return tr("Mute and unmute PC speakers without affecting headphones");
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

	bool handleFeatureMessage(VeyonWorkerInterface& worker, const FeatureMessage& message) override;

private:
	enum class FeatureCommand {
		DisableSpeakers,
		EnableSpeakers
	};

	static void setSpeakersMuted(bool muted);

	const Feature m_disableSpeakersFeature;
	const Feature m_enableSpeakersFeature;
	const FeatureList m_features;
};
