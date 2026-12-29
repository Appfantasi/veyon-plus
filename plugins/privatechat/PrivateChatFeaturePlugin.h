// SPDX-FileCopyrightText: 2026 Veyon Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QHash>
#include <QMutex>
#include <QPointer>

#include "Feature.h"
#include "FeatureProviderInterface.h"

class ChatAttachmentClient;
class ChatAttachmentServer;
class PrivateChatWindow;

class PrivateChatFeaturePlugin : public QObject, FeatureProviderInterface, PluginInterface
{
	Q_OBJECT
	Q_PLUGIN_METADATA(IID "io.veyon.Veyon.Plugins.PrivateChat")
	Q_INTERFACES(PluginInterface FeatureProviderInterface)
public:
	enum class Argument {
		ChatId,
		ChatTitle,
		IsGroup,
		Participants,
		SenderName,
		Text,
		AttachmentId,
		FileName,
		FileSize,
		TransferHost,
		TransferPort,
		TransferToken
	};
	Q_ENUM(Argument)

	explicit PrivateChatFeaturePlugin(QObject* parent = nullptr);
	~PrivateChatFeaturePlugin() override;

	Plugin::Uid uid() const override
	{
		return Plugin::Uid{QStringLiteral("7c4a91d2-5b8e-4f1a-9d3c-6e2b0a8f4c17")};
	}

	QVersionNumber version() const override
	{
		return QVersionNumber(1, 1);
	}

	QString name() const override
	{
		return QStringLiteral("PrivateChat");
	}

	QString description() const override
	{
		return tr("Private chat between teacher and selected student or group");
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

	bool handleFeatureMessage(ComputerControlInterface::Pointer computerControlInterface,
							  const FeatureMessage& message) override;

	bool handleFeatureMessage(VeyonServerInterface& server,
							  const MessageContext& messageContext,
							  const FeatureMessage& message) override;

	bool handleFeatureMessageFromWorker(VeyonServerInterface& server,
										const FeatureMessage& message) override;

	void sendAsyncFeatureMessages(VeyonServerInterface& server, const MessageContext& messageContext) override;

	bool handleFeatureMessage(VeyonWorkerInterface& worker, const FeatureMessage& message) override;

private:
	enum class FeatureCommand {
		OpenChat,
		ChatMessage,
		CloseChat,
		StudentReply,
		AttachmentAvailable,
		UploadAttachmentRequest,
		UploadAttachmentGrant
	};

	struct MasterChatSession {
		QString chatId;
		QString title;
		bool isGroup{false};
		QStringList participants;
		ComputerControlInterfaceList targets;
	};

	struct MasterAttachmentInfo {
		QString chatId;
		QString fileName;
		QString localFilePath;
		qint64 fileSize{0};
		QString senderName;
		QString senderKey;
	};

	struct StudentAttachmentInfo {
		QString chatId;
		QString fileName;
		qint64 fileSize{0};
		QString host;
		int port{0};
		QByteArray token;
	};

	static QString studentDisplayName(const ComputerControlInterface::Pointer& cci);
	static QString studentUniqueKey(const ComputerControlInterface::Pointer& cci);
	static QString currentTeacherName();

	PrivateChatWindow* ensureTeacherWindow(QWidget* parent);
	PrivateChatWindow* ensureStudentWindow(VeyonWorkerInterface& worker);
	ChatAttachmentServer* ensureAttachmentServer();

	const Feature m_privateChatFeature;
	const FeatureList m_features;

	// Master-side state
	QPointer<PrivateChatWindow> m_teacherWindow;
	QHash<QString, MasterChatSession> m_masterChats;
	ChatAttachmentServer* m_attachmentServer{nullptr};
	QHash<QString, MasterAttachmentInfo> m_masterAttachments;

	// Server-side reply queue (worker -> server -> master)
	QMutex m_replyMutex;
	QList<FeatureMessage> m_pendingReplies;

	// Worker-side state
	QPointer<PrivateChatWindow> m_studentWindow;
	VeyonWorkerInterface* m_worker{nullptr};
	QString m_studentLocalName;
	QHash<QString, StudentAttachmentInfo> m_studentDownloads;
	QHash<QString, QString> m_studentPendingUploads; // attachmentId -> localFilePath
	ChatAttachmentClient* m_attachmentClient{nullptr};
};
