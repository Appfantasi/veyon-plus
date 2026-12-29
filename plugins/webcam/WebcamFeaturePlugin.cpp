// SPDX-FileCopyrightText: 2026 Veyon Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "WebcamFeaturePlugin.h"

#include <QMessageBox>
#include <QTcpSocket>
#include <QUuid>

#include "ComputerControlInterface.h"
#include "FeatureWorkerManager.h"
#include "PlatformCoreFunctions.h"
#include "TeacherWebcamDialog.h"
#include "VeyonCore.h"
#include "VeyonMasterInterface.h"
#include "VeyonServerInterface.h"
#include "WebcamCaptureEngine.h"
#include "WebcamStreamClient.h"
#include "WebcamStreamServer.h"
#include "WebcamViewerWindow.h"

WebcamFeaturePlugin::WebcamFeaturePlugin(QObject* parent) :
	QObject(parent),
	m_webcamBroadcastFeature(Feature(QStringLiteral("WebcamBroadcast"),
									 Feature::Flag::Mode | Feature::Flag::AllComponents,
									 Feature::Uid("b2e7c3d1-8a45-4c9f-a123-7e6d5c4b3a90"),
									 Feature::Uid(),
									 tr("Teacher webcam"), {},
									 tr("Capture and stream high-quality webcam video and audio to selected students."),
									 QStringLiteral(":/webcam/webcam.png"))),
	m_features({m_webcamBroadcastFeature})
{
}

WebcamFeaturePlugin::~WebcamFeaturePlugin()
{
	stopMasterBroadcast();

	if (m_streamClient)
	{
		m_streamClient->stop();
		delete m_streamClient;
		m_streamClient = nullptr;
	}
	delete m_viewerWindow;
}

QStringList WebcamFeaturePlugin::sensitiveArguments(Feature::Uid featureUid) const
{
	if (featureUid == m_webcamBroadcastFeature.uid())
	{
		return sensitiveArgumentKeys({Argument::AccessToken});
	}
	return {};
}

bool WebcamFeaturePlugin::controlFeature(Feature::Uid featureUid,
										 Operation operation,
										 const QVariantMap& arguments,
										 const ComputerControlInterfaceList& computerControlInterfaces)
{
	if (featureUid != m_webcamBroadcastFeature.uid())
	{
		return false;
	}

	if (operation == Operation::Start)
	{
		const auto host = arguments.value(argToString(Argument::StreamHost)).toString();
		const auto port = arguments.value(argToString(Argument::StreamPort)).toInt();
		const auto token = arguments.value(argToString(Argument::AccessToken), m_accessToken).toByteArray();
		const auto fullscreen = arguments.value(argToString(Argument::Fullscreen), false).toBool();

		sendFeatureMessage(FeatureMessage{featureUid, FeatureCommand::StartWebcamClient}
							   .addArgument(Argument::StreamHost, host)
							   .addArgument(Argument::StreamPort, port)
							   .addArgument(Argument::AccessToken, token)
							   .addArgument(Argument::Fullscreen, fullscreen),
						   computerControlInterfaces);
		return true;
	}

	if (operation == Operation::Stop)
	{
		sendFeatureMessage(FeatureMessage{featureUid, FeatureCommand::StopWebcamClient},
						   computerControlInterfaces);
		return true;
	}

	return false;
}

bool WebcamFeaturePlugin::startFeature(VeyonMasterInterface& master,
									   const Feature& feature,
									   const ComputerControlInterfaceList& computerControlInterfaces)
{
	if (feature.uid() != m_webcamBroadcastFeature.uid())
	{
		return false;
	}

	stopMasterBroadcast();

	m_accessToken = QUuid::createUuid().toByteArray(QUuid::WithoutBraces);
	m_streamServer = new WebcamStreamServer(m_accessToken, this);
	if (!m_streamServer->startServer())
	{
		QMessageBox::critical(master.mainWindow(),
							  tr("Teacher webcam"),
							  tr("Failed to start webcam streaming server."));
		stopMasterBroadcast();
		return false;
	}

	m_captureEngine = new WebcamCaptureEngine(this);

	connect(m_captureEngine, &WebcamCaptureEngine::videoFrameCaptured,
			m_streamServer, &WebcamStreamServer::broadcastVideoFrame);
	connect(m_captureEngine, &WebcamCaptureEngine::audioChunkCaptured,
			m_streamServer, &WebcamStreamServer::broadcastAudioChunk);

	const auto devices = WebcamCaptureEngine::availableVideoDevices();
	m_teacherDialog = new TeacherWebcamDialog(devices, master.mainWindow());

	connect(m_captureEngine, &WebcamCaptureEngine::previewFrameReady,
			m_teacherDialog, &TeacherWebcamDialog::setPreviewFrame);
	connect(m_captureEngine, &WebcamCaptureEngine::captureError,
			m_teacherDialog, &TeacherWebcamDialog::setStatusMessage);
	connect(m_streamServer, &WebcamStreamServer::clientCountChanged,
			m_teacherDialog, &TeacherWebcamDialog::setConnectedStudents);
	connect(m_teacherDialog, &TeacherWebcamDialog::micMuteToggled,
			m_captureEngine, &WebcamCaptureEngine::setAudioMuted);
	connect(m_teacherDialog, &TeacherWebcamDialog::cameraChanged,
			this, [this](int index) {
		if (m_captureEngine)
		{
			m_captureEngine->stop();
			m_captureEngine->start(index);
		}
	});
	connect(m_teacherDialog, &TeacherWebcamDialog::stopRequested,
			this, [this]() {
		if (!m_activeTargets.isEmpty())
		{
			controlFeature(m_webcamBroadcastFeature.uid(), Operation::Stop, {}, m_activeTargets);
		}
		stopMasterBroadcast();
	});

	m_teacherDialog->show();
	m_captureEngine->start(0);

	m_activeTargets = computerControlInterfaces;
	controlFeature(m_webcamBroadcastFeature.uid(),
				   Operation::Start,
				   {{argToString(Argument::StreamPort), static_cast<int>(m_streamServer->serverPort())},
					{argToString(Argument::AccessToken), m_accessToken},
					{argToString(Argument::Fullscreen), false}},
				   m_activeTargets);

	return true;
}

bool WebcamFeaturePlugin::stopFeature(VeyonMasterInterface& master,
									  const Feature& feature,
									  const ComputerControlInterfaceList& computerControlInterfaces)
{
	Q_UNUSED(master)

	if (feature.uid() != m_webcamBroadcastFeature.uid())
	{
		return false;
	}

	controlFeature(feature.uid(), Operation::Stop, {}, computerControlInterfaces);
	stopMasterBroadcast();
	return true;
}

void WebcamFeaturePlugin::stopMasterBroadcast()
{
	if (m_captureEngine)
	{
		m_captureEngine->stop();
		delete m_captureEngine;
		m_captureEngine = nullptr;
	}

	if (m_streamServer)
	{
		m_streamServer->stopServer();
		delete m_streamServer;
		m_streamServer = nullptr;
	}

	if (m_teacherDialog)
	{
		m_teacherDialog->disconnect(this);
		m_teacherDialog->close();
		m_teacherDialog->deleteLater();
		m_teacherDialog = nullptr;
	}

	m_activeTargets.clear();
}

bool WebcamFeaturePlugin::handleFeatureMessage(VeyonServerInterface& server,
												 const MessageContext& messageContext,
												 const FeatureMessage& message)
{
	if (message.featureUid() != m_webcamBroadcastFeature.uid())
	{
		return false;
	}

	auto* socket = qobject_cast<QTcpSocket*>(messageContext.ioDevice());
	if (message.command<FeatureCommand>() == FeatureCommand::StartWebcamClient &&
		message.argument(Argument::StreamHost).toString().isEmpty() &&
		socket != nullptr)
	{
		FeatureMessage forwarded{message};
		forwarded.addArgument(Argument::StreamHost, socket->peerAddress().toString());
		server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(forwarded);
	}
	else
	{
		server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(message);
	}

	return true;
}

bool WebcamFeaturePlugin::handleFeatureMessage(VeyonWorkerInterface& worker, const FeatureMessage& message)
{
	Q_UNUSED(worker)

	if (message.featureUid() != m_webcamBroadcastFeature.uid())
	{
		return false;
	}

	switch (message.command<FeatureCommand>())
	{
	case FeatureCommand::StartWebcamClient:
	{
		if (m_streamClient)
		{
			m_streamClient->stop();
			delete m_streamClient;
			m_streamClient = nullptr;
		}
		if (m_viewerWindow)
		{
			m_viewerWindow->close();
			delete m_viewerWindow;
			m_viewerWindow = nullptr;
		}

		const auto host = message.argument(Argument::StreamHost).toString();
		const auto port = message.argument(Argument::StreamPort).toInt();
		const auto token = message.argument(Argument::AccessToken).toByteArray();
		const auto fullscreen = message.argument(Argument::Fullscreen).toBool();

		m_viewerWindow = new WebcamViewerWindow(fullscreen);
		m_streamClient = new WebcamStreamClient(host, port, token, this);

		connect(m_streamClient, &WebcamStreamClient::videoFrameReceived,
				m_viewerWindow, &WebcamViewerWindow::setFrame);
		connect(m_streamClient, &WebcamStreamClient::disconnectedFromServer,
				m_viewerWindow, [this]() {
			if (m_viewerWindow)
			{
				m_viewerWindow->setStatusText(tr("Webcam broadcast ended."));
			}
		});
		connect(m_viewerWindow, &WebcamViewerWindow::muteToggled,
				m_streamClient, &WebcamStreamClient::setAudioMuted);

		m_viewerWindow->show();
		VeyonCore::platform().coreFunctions().raiseWindow(m_viewerWindow, true);
		m_streamClient->start();
		return true;
	}

	case FeatureCommand::StopWebcamClient:
		if (m_streamClient)
		{
			m_streamClient->stop();
			delete m_streamClient;
			m_streamClient = nullptr;
		}
		if (m_viewerWindow)
		{
			m_viewerWindow->close();
			m_viewerWindow->deleteLater();
			m_viewerWindow = nullptr;
		}
		return true;

	default:
		break;
	}

	return false;
}
