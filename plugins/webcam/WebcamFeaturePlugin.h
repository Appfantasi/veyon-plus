// SPDX-FileCopyrightText: 2026 Veyon Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QPointer>

#include "Feature.h"
#include "FeatureProviderInterface.h"

class TeacherWebcamDialog;
class WebcamCaptureEngine;
class WebcamStreamClient;
class WebcamStreamServer;
class WebcamViewerWindow;

class WebcamFeaturePlugin : public QObject, FeatureProviderInterface, PluginInterface
{
	Q_OBJECT
	Q_PLUGIN_METADATA(IID "io.veyon.Veyon.Plugins.Webcam")
	Q_INTERFACES(PluginInterface FeatureProviderInterface)
public:
	enum class Argument {
		StreamHost,
		StreamPort,
		AccessToken,
		Fullscreen
	};
	Q_ENUM(Argument)

	explicit WebcamFeaturePlugin(QObject* parent = nullptr);
	~WebcamFeaturePlugin() override;

	Plugin::Uid uid() const override
	{
		return Plugin::Uid{QStringLiteral("c9f1a3b5-2d4e-4f6a-8b0c-1e3d5f7a9b2c")};
	}

	QVersionNumber version() const override
	{
		return QVersionNumber(1, 0);
	}

	QString name() const override
	{
		return QStringLiteral("Webcam");
	}

	QString description() const override
	{
		return tr("Stream teacher webcam video and audio to students");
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

	QStringList sensitiveArguments(Feature::Uid featureUid) const override;

	bool controlFeature(Feature::Uid featureUid, Operation operation, const QVariantMap& arguments,
						const ComputerControlInterfaceList& computerControlInterfaces) override;

	bool startFeature(VeyonMasterInterface& master, const Feature& feature,
					  const ComputerControlInterfaceList& computerControlInterfaces) override;

	bool stopFeature(VeyonMasterInterface& master, const Feature& feature,
					 const ComputerControlInterfaceList& computerControlInterfaces) override;

	bool handleFeatureMessage(VeyonServerInterface& server,
							  const MessageContext& messageContext,
							  const FeatureMessage& message) override;

	bool handleFeatureMessage(VeyonWorkerInterface& worker, const FeatureMessage& message) override;

private:
	enum class FeatureCommand {
		StartWebcamClient,
		StopWebcamClient
	};

	void stopMasterBroadcast();

	const Feature m_webcamBroadcastFeature;
	const FeatureList m_features;

	// Master-side state
	QByteArray m_accessToken;
	WebcamStreamServer* m_streamServer{nullptr};
	WebcamCaptureEngine* m_captureEngine{nullptr};
	QPointer<TeacherWebcamDialog> m_teacherDialog;
	ComputerControlInterfaceList m_activeTargets;

	// Worker-side state
	WebcamStreamClient* m_streamClient{nullptr};
	QPointer<WebcamViewerWindow> m_viewerWindow;
};
