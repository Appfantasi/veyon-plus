// SPDX-FileCopyrightText: 2026 Veyon Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "PrivateChatFeaturePlugin.h"
#include "ChatAttachmentTransfer.h"

#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QMutexLocker>
#include <QSet>
#include <QStandardPaths>
#include <QTcpSocket>
#include <QUuid>

#include "ComputerControlInterface.h"
#include "FeatureWorkerManager.h"
#include "PlatformCoreFunctions.h"
#include "PlatformUserFunctions.h"
#include "PrivateChatWindow.h"
#include "VeyonCore.h"
#include "VeyonMasterInterface.h"
#include "VeyonServerInterface.h"
#include "VeyonWorkerInterface.h"

PrivateChatFeaturePlugin::PrivateChatFeaturePlugin(QObject* parent) :
	QObject(parent),
	m_privateChatFeature(Feature(QStringLiteral("PrivateChat"),
								 Feature::Flag::Action | Feature::Flag::AllComponents,
								 Feature::Uid("4f8c9b2e-3a1d-4e7b-9c6a-8d2f1e0b5a3c"),
								 Feature::Uid(),
								 tr("Private chat"), {},
								 tr("Open a private bidirectional chat with a single selected student "
									"or a selected group of students (supports attachments up to 2 GiB)."),
								 QStringLiteral(":/privatechat/privatechat.png"))),
	m_features({m_privateChatFeature})
{
}

PrivateChatFeaturePlugin::~PrivateChatFeaturePlugin()
{
	delete m_attachmentClient;
	delete m_attachmentServer;
	delete m_teacherWindow;
	delete m_studentWindow;
}

QStringList PrivateChatFeaturePlugin::sensitiveArguments(Feature::Uid featureUid) const
{
	if (featureUid == m_privateChatFeature.uid())
	{
		return sensitiveArgumentKeys({Argument::TransferToken});
	}
	return {};
}

QString PrivateChatFeaturePlugin::studentDisplayName(const ComputerControlInterface::Pointer& cci)
{
	if (!cci)
	{
		return tr("Student");
	}
	if (!cci->userFullName().isEmpty())
	{
		return cci->userFullName();
	}
	if (!cci->userLoginName().isEmpty())
	{
		return cci->userLoginName();
	}
	if (!cci->computerName().isEmpty())
	{
		return cci->computerName();
	}
	return cci->computer().hostAddress().toString();
}

QString PrivateChatFeaturePlugin::studentUniqueKey(const ComputerControlInterface::Pointer& cci)
{
	if (!cci)
	{
		return {};
	}
	const auto uid = cci->computer().networkObjectUid();
	if (!uid.isNull())
	{
		return uid.toString(QUuid::WithoutBraces);
	}
	return cci->computer().hostAddress().toString() + QLatin1Char(':') + cci->computerName();
}

QString PrivateChatFeaturePlugin::currentTeacherName()
{
	auto user = VeyonCore::platform().userFunctions().queryCurrentUserProperty(PlatformUserFunctions::UserProperty::FullName);
	if (user.isEmpty())
	{
		user = VeyonCore::platform().userFunctions().queryCurrentUserProperty(PlatformUserFunctions::UserProperty::LoginName);
	}
	if (!user.isEmpty())
	{
		return tr("Teacher (%1)").arg(user);
	}
	return tr("Teacher");
}

ChatAttachmentServer* PrivateChatFeaturePlugin::ensureAttachmentServer()
{
	if (!m_attachmentServer)
	{
		m_attachmentServer = new ChatAttachmentServer(this);
		m_attachmentServer->ensureStarted();

		connect(m_attachmentServer, &ChatAttachmentServer::uploadCompleted,
				this, [this](const QString& attachmentId, const QString& savedFilePath, qint64 fileSize) {
			const auto infoIt = m_masterAttachments.find(attachmentId);
			if (infoIt == m_masterAttachments.end())
			{
				return;
			}
			infoIt->localFilePath = savedFilePath;
			infoIt->fileSize = fileSize;

			const auto chatIt = m_masterChats.constFind(infoIt->chatId);
			if (chatIt == m_masterChats.constEnd())
			{
				return;
			}

			auto* window = ensureTeacherWindow(nullptr);
			window->ensureConversation(chatIt->chatId, chatIt->title, chatIt->isGroup, chatIt->participants);
			window->appendAttachment(chatIt->chatId,
									 infoIt->senderName,
									 attachmentId,
									 infoIt->fileName,
									 fileSize,
									 false);
			window->show();
			window->raise();

			// If this is a group chat, share the uploaded attachment with the other group members
			if (chatIt->isGroup)
			{
				ComputerControlInterfaceList otherTargets;
				for (const auto& target : chatIt->targets)
				{
					if (studentUniqueKey(target) != infoIt->senderKey)
					{
						otherTargets.append(target);
					}
				}
				if (!otherTargets.isEmpty())
				{
					const QByteArray dlToken = QUuid::createUuid().toByteArray(QUuid::WithoutBraces);
					m_attachmentServer->registerDownload(attachmentId, savedFilePath, fileSize, dlToken);

					FeatureMessage relayMsg{m_privateChatFeature.uid(), FeatureCommand::AttachmentAvailable};
					relayMsg.addArgument(Argument::ChatId, chatIt->chatId);
					relayMsg.addArgument(Argument::ChatTitle, chatIt->title);
					relayMsg.addArgument(Argument::IsGroup, true);
					relayMsg.addArgument(Argument::Participants, chatIt->participants);
					relayMsg.addArgument(Argument::SenderName, infoIt->senderName);
					relayMsg.addArgument(Argument::AttachmentId, attachmentId);
					relayMsg.addArgument(Argument::FileName, infoIt->fileName);
					relayMsg.addArgument(Argument::FileSize, static_cast<qint64>(fileSize));
					relayMsg.addArgument(Argument::TransferHost, QString());
					relayMsg.addArgument(Argument::TransferPort, static_cast<int>(m_attachmentServer->serverPort()));
					relayMsg.addArgument(Argument::TransferToken, dlToken);
					sendFeatureMessage(relayMsg, otherTargets);
				}
			}
		});

		connect(m_attachmentServer, &ChatAttachmentServer::uploadFailed,
				this, [this](const QString& attachmentId, const QString& reason) {
			const auto infoIt = m_masterAttachments.constFind(attachmentId);
			if (infoIt != m_masterAttachments.constEnd() && m_teacherWindow)
			{
				m_teacherWindow->appendSystemNotice(infoIt->chatId,
													tr("Attachment upload failed (%1): %2")
														.arg(infoIt->fileName, reason));
			}
			m_masterAttachments.remove(attachmentId);
		});
	}
	else if (!m_attachmentServer->isListening())
	{
		m_attachmentServer->ensureStarted();
	}
	return m_attachmentServer;
}

PrivateChatWindow* PrivateChatFeaturePlugin::ensureTeacherWindow(QWidget* parent)
{
	if (!m_teacherWindow)
	{
		m_teacherWindow = new PrivateChatWindow(PrivateChatWindow::Role::Teacher, parent);
		connect(m_teacherWindow, &PrivateChatWindow::messageSubmitted,
				this, [this](const QString& chatId, const QString& text) {
			const auto it = m_masterChats.constFind(chatId);
			if (it == m_masterChats.constEnd())
			{
				return;
			}

			const auto senderName = currentTeacherName();
			m_teacherWindow->appendMessage(chatId, senderName, text, true);

			FeatureMessage msg{m_privateChatFeature.uid(), FeatureCommand::ChatMessage};
			msg.addArgument(Argument::ChatId, it->chatId);
			msg.addArgument(Argument::ChatTitle, it->title);
			msg.addArgument(Argument::IsGroup, it->isGroup);
			msg.addArgument(Argument::Participants, it->participants);
			msg.addArgument(Argument::SenderName, senderName);
			msg.addArgument(Argument::Text, text);
			sendFeatureMessage(msg, it->targets);
		});

		connect(m_teacherWindow, &PrivateChatWindow::attachmentSelected,
				this, [this](const QString& chatId, const QString& filePath) {
			const auto it = m_masterChats.constFind(chatId);
			if (it == m_masterChats.constEnd())
			{
				return;
			}

			const QFileInfo fi(filePath);
			if (!fi.exists() || !fi.isFile() || fi.size() > ChatAttachmentProtocol::MaxAttachmentSize)
			{
				return;
			}

			auto* server = ensureAttachmentServer();
			if (!server->isListening())
			{
				QMessageBox::warning(m_teacherWindow, tr("Attachment"), tr("Unable to start attachment transfer server."));
				return;
			}

			const QString attachmentId = QUuid::createUuid().toString(QUuid::WithoutBraces);
			const QString fileName = ChatAttachmentProtocol::sanitizeFileName(fi.fileName());
			const qint64 fileSize = fi.size();
			const QByteArray token = QUuid::createUuid().toByteArray(QUuid::WithoutBraces);
			const QString senderName = currentTeacherName();

			server->registerDownload(attachmentId, filePath, fileSize, token);

			MasterAttachmentInfo info;
			info.chatId = chatId;
			info.fileName = fileName;
			info.localFilePath = filePath;
			info.fileSize = fileSize;
			info.senderName = senderName;
			m_masterAttachments.insert(attachmentId, info);

			m_teacherWindow->appendAttachment(chatId, senderName, attachmentId, fileName, fileSize, true);

			FeatureMessage msg{m_privateChatFeature.uid(), FeatureCommand::AttachmentAvailable};
			msg.addArgument(Argument::ChatId, it->chatId);
			msg.addArgument(Argument::ChatTitle, it->title);
			msg.addArgument(Argument::IsGroup, it->isGroup);
			msg.addArgument(Argument::Participants, it->participants);
			msg.addArgument(Argument::SenderName, senderName);
			msg.addArgument(Argument::AttachmentId, attachmentId);
			msg.addArgument(Argument::FileName, fileName);
			msg.addArgument(Argument::FileSize, fileSize);
			msg.addArgument(Argument::TransferHost, QString());
			msg.addArgument(Argument::TransferPort, static_cast<int>(server->serverPort()));
			msg.addArgument(Argument::TransferToken, token);
			sendFeatureMessage(msg, it->targets);
		});

		connect(m_teacherWindow, &PrivateChatWindow::attachmentClicked,
				this, [this](const QString&, const QString& attachmentId) {
			const auto it = m_masterAttachments.constFind(attachmentId);
			if (it == m_masterAttachments.constEnd() || it->localFilePath.isEmpty())
			{
				return;
			}

			const QString savePath = QFileDialog::getSaveFileName(m_teacherWindow,
																  tr("Save attachment"),
																  it->fileName);
			if (savePath.isEmpty())
			{
				return;
			}

			if (QFileInfo(savePath).absoluteFilePath() == QFileInfo(it->localFilePath).absoluteFilePath())
			{
				return;
			}

			QFile::remove(savePath);
			if (!QFile::copy(it->localFilePath, savePath))
			{
				QMessageBox::warning(m_teacherWindow, tr("Attachment"), tr("Failed to save attachment."));
			}
		});

		connect(m_teacherWindow, &PrivateChatWindow::conversationClosed,
				this, [this](const QString& chatId) {
			const auto it = m_masterChats.find(chatId);
			if (it == m_masterChats.end())
			{
				return;
			}

			FeatureMessage msg{m_privateChatFeature.uid(), FeatureCommand::CloseChat};
			msg.addArgument(Argument::ChatId, chatId);
			sendFeatureMessage(msg, it->targets);
			m_masterChats.erase(it);
		});
	}
	return m_teacherWindow;
}

PrivateChatWindow* PrivateChatFeaturePlugin::ensureStudentWindow(VeyonWorkerInterface& worker)
{
	m_worker = &worker;
	if (m_studentLocalName.isEmpty())
	{
		m_studentLocalName = VeyonCore::platform().userFunctions().queryCurrentUserProperty(PlatformUserFunctions::UserProperty::FullName);
		if (m_studentLocalName.isEmpty())
		{
			m_studentLocalName = VeyonCore::platform().userFunctions().queryCurrentUserProperty(PlatformUserFunctions::UserProperty::LoginName);
		}
		if (m_studentLocalName.isEmpty())
		{
			m_studentLocalName = tr("Student");
		}
	}

	if (!m_studentWindow)
	{
		m_studentWindow = new PrivateChatWindow(PrivateChatWindow::Role::Student);
		m_attachmentClient = new ChatAttachmentClient(this);

		connect(m_attachmentClient, &ChatAttachmentClient::progressChanged,
				this, [this](const QString& attachmentId, qint64 transferred, qint64 total) {
			if (m_studentWindow)
			{
				const QString label = m_studentPendingUploads.contains(attachmentId)
										  ? tr("Uploading attachment...")
										  : tr("Downloading attachment...");
				m_studentWindow->setTransferProgress(label, transferred, total);
			}
		});

		connect(m_attachmentClient, &ChatAttachmentClient::finished,
				this, [this](const QString& attachmentId, bool success, const QString& errorMessage) {
			if (m_studentWindow)
			{
				m_studentWindow->clearTransferProgress();
				if (!success)
				{
					QMessageBox::warning(m_studentWindow, tr("Attachment"), errorMessage);
				}
			}
			m_studentPendingUploads.remove(attachmentId);
		});

		connect(m_studentWindow, &PrivateChatWindow::messageSubmitted,
				this, [this](const QString& chatId, const QString& text) {
			if (!m_worker)
			{
				return;
			}

			m_studentWindow->appendMessage(chatId, m_studentLocalName, text, true);

			FeatureMessage reply{m_privateChatFeature.uid(), FeatureCommand::StudentReply};
			reply.addArgument(Argument::ChatId, chatId);
			reply.addArgument(Argument::SenderName, m_studentLocalName);
			reply.addArgument(Argument::Text, text);
			m_worker->sendFeatureMessageReply(reply);
		});

		connect(m_studentWindow, &PrivateChatWindow::attachmentSelected,
				this, [this](const QString& chatId, const QString& filePath) {
			if (!m_worker)
			{
				return;
			}

			const QFileInfo fi(filePath);
			if (!fi.exists() || !fi.isFile() || fi.size() > ChatAttachmentProtocol::MaxAttachmentSize)
			{
				return;
			}

			const QString attachmentId = QUuid::createUuid().toString(QUuid::WithoutBraces);
			const QString fileName = ChatAttachmentProtocol::sanitizeFileName(fi.fileName());
			const qint64 fileSize = fi.size();

			m_studentPendingUploads.insert(attachmentId, filePath);
			m_studentWindow->appendAttachment(chatId, m_studentLocalName, attachmentId, fileName, fileSize, true);

			FeatureMessage req{m_privateChatFeature.uid(), FeatureCommand::UploadAttachmentRequest};
			req.addArgument(Argument::ChatId, chatId);
			req.addArgument(Argument::AttachmentId, attachmentId);
			req.addArgument(Argument::FileName, fileName);
			req.addArgument(Argument::FileSize, fileSize);
			req.addArgument(Argument::SenderName, m_studentLocalName);
			m_worker->sendFeatureMessageReply(req);
		});

		connect(m_studentWindow, &PrivateChatWindow::attachmentClicked,
				this, [this](const QString&, const QString& attachmentId) {
			const auto dlIt = m_studentDownloads.constFind(attachmentId);
			if (dlIt == m_studentDownloads.constEnd())
			{
				return;
			}

			const QString savePath = QFileDialog::getSaveFileName(m_studentWindow,
																  tr("Save attachment"),
																  dlIt->fileName);
			if (savePath.isEmpty())
			{
				return;
			}

			m_attachmentClient->startDownload(dlIt->host,
											  dlIt->port,
											  dlIt->token,
											  attachmentId,
											  savePath);
		});
	}
	return m_studentWindow;
}

bool PrivateChatFeaturePlugin::controlFeature(Feature::Uid featureUid,
											  Operation operation,
											  const QVariantMap& arguments,
											  const ComputerControlInterfaceList& computerControlInterfaces)
{
	if (featureUid != m_privateChatFeature.uid() || operation != Operation::Start)
	{
		return false;
	}

	const auto text = arguments.value(argToString(Argument::Text)).toString();
	if (text.isEmpty() || computerControlInterfaces.isEmpty())
	{
		return false;
	}

	const bool isGroup = computerControlInterfaces.size() > 1;
	const auto chatId = isGroup
							? QUuid::createUuid().toString(QUuid::WithoutBraces)
							: QStringLiteral("direct:") + studentUniqueKey(computerControlInterfaces.first());

	QStringList participants;
	participants.reserve(computerControlInterfaces.size());
	for (const auto& cci : computerControlInterfaces)
	{
		participants.append(studentDisplayName(cci));
	}

	const auto title = isGroup
						   ? tr("Group (%1)").arg(participants.size())
						   : participants.first();

	FeatureMessage msg{m_privateChatFeature.uid(), FeatureCommand::ChatMessage};
	msg.addArgument(Argument::ChatId, chatId);
	msg.addArgument(Argument::ChatTitle, title);
	msg.addArgument(Argument::IsGroup, isGroup);
	msg.addArgument(Argument::Participants, participants);
	msg.addArgument(Argument::SenderName, currentTeacherName());
	msg.addArgument(Argument::Text, text);
	sendFeatureMessage(msg, computerControlInterfaces);

	return true;
}

bool PrivateChatFeaturePlugin::startFeature(VeyonMasterInterface& master,
											const Feature& feature,
											const ComputerControlInterfaceList& computerControlInterfaces)
{
	if (feature.uid() != m_privateChatFeature.uid())
	{
		return false;
	}

	if (computerControlInterfaces.isEmpty())
	{
		QMessageBox::information(master.mainWindow(),
								 tr("Private chat"),
								 tr("Please select at least one student to start a private chat."));
		return true;
	}

	const bool isGroup = computerControlInterfaces.size() > 1;
	QStringList participants;
	QSet<QString> targetKeys;
	participants.reserve(computerControlInterfaces.size());
	for (const auto& cci : computerControlInterfaces)
	{
		participants.append(studentDisplayName(cci));
		targetKeys.insert(studentUniqueKey(cci));
	}

	QString chatId;
	QString title;

	if (!isGroup)
	{
		chatId = QStringLiteral("direct:") + studentUniqueKey(computerControlInterfaces.first());
		title = participants.first();
	}
	else
	{
		for (auto it = m_masterChats.constBegin(); it != m_masterChats.constEnd(); ++it)
		{
			if (!it->isGroup || it->targets.size() != computerControlInterfaces.size())
			{
				continue;
			}
			QSet<QString> existingKeys;
			for (const auto& t : it->targets)
			{
				existingKeys.insert(studentUniqueKey(t));
			}
			if (existingKeys == targetKeys)
			{
				chatId = it.key();
				title = it->title;
				break;
			}
		}

		if (chatId.isEmpty())
		{
			chatId = QStringLiteral("group:") + QUuid::createUuid().toString(QUuid::WithoutBraces);
			title = tr("Group (%1 students)").arg(participants.size());
		}
	}

	MasterChatSession session;
	session.chatId = chatId;
	session.title = title;
	session.isGroup = isGroup;
	session.participants = participants;
	session.targets = computerControlInterfaces;
	m_masterChats.insert(chatId, session);

	auto* window = ensureTeacherWindow(master.mainWindow());
	window->ensureConversation(chatId, title, isGroup, participants);
	window->selectConversation(chatId);
	window->show();
	window->raise();
	window->activateWindow();

	FeatureMessage openMsg{m_privateChatFeature.uid(), FeatureCommand::OpenChat};
	openMsg.addArgument(Argument::ChatId, chatId);
	openMsg.addArgument(Argument::ChatTitle, title);
	openMsg.addArgument(Argument::IsGroup, isGroup);
	openMsg.addArgument(Argument::Participants, participants);
	sendFeatureMessage(openMsg, computerControlInterfaces);

	return true;
}

bool PrivateChatFeaturePlugin::handleFeatureMessage(ComputerControlInterface::Pointer computerControlInterface,
													const FeatureMessage& message)
{
	if (message.featureUid() != m_privateChatFeature.uid())
	{
		return false;
	}

	const auto cmd = message.command<FeatureCommand>();

	if (cmd == FeatureCommand::StudentReply)
	{
		auto chatId = message.argument(Argument::ChatId).toString();
		auto senderName = message.argument(Argument::SenderName).toString();
		const auto text = message.argument(Argument::Text).toString();

		if (senderName.isEmpty())
		{
			senderName = studentDisplayName(computerControlInterface);
		}

		if (chatId.isEmpty())
		{
			chatId = QStringLiteral("direct:") + studentUniqueKey(computerControlInterface);
		}

		if (!m_masterChats.contains(chatId))
		{
			MasterChatSession session;
			session.chatId = chatId;
			session.title = studentDisplayName(computerControlInterface);
			session.isGroup = false;
			session.participants = {session.title};
			session.targets = {computerControlInterface};
			m_masterChats.insert(chatId, session);
		}

		const auto& session = m_masterChats.value(chatId);
		auto* window = ensureTeacherWindow(nullptr);
		window->ensureConversation(session.chatId, session.title, session.isGroup, session.participants);
		window->appendMessage(session.chatId, senderName, text, false);
		window->show();
		window->raise();

		if (session.isGroup)
		{
			ComputerControlInterfaceList otherTargets;
			const auto senderKey = studentUniqueKey(computerControlInterface);
			for (const auto& target : session.targets)
			{
				if (studentUniqueKey(target) != senderKey)
				{
					otherTargets.append(target);
				}
			}
			if (!otherTargets.isEmpty())
			{
				FeatureMessage relayMsg{m_privateChatFeature.uid(), FeatureCommand::ChatMessage};
				relayMsg.addArgument(Argument::ChatId, session.chatId);
				relayMsg.addArgument(Argument::ChatTitle, session.title);
				relayMsg.addArgument(Argument::IsGroup, true);
				relayMsg.addArgument(Argument::Participants, session.participants);
				relayMsg.addArgument(Argument::SenderName, senderName);
				relayMsg.addArgument(Argument::Text, text);
				sendFeatureMessage(relayMsg, otherTargets);
			}
		}

		return true;
	}

	if (cmd == FeatureCommand::UploadAttachmentRequest)
	{
		auto chatId = message.argument(Argument::ChatId).toString();
		const auto attachmentId = message.argument(Argument::AttachmentId).toString();
		const auto fileName = ChatAttachmentProtocol::sanitizeFileName(message.argument(Argument::FileName).toString());
		const qint64 fileSize = message.argument(Argument::FileSize).toLongLong();
		auto senderName = message.argument(Argument::SenderName).toString();

		if (senderName.isEmpty())
		{
			senderName = studentDisplayName(computerControlInterface);
		}
		if (chatId.isEmpty())
		{
			chatId = QStringLiteral("direct:") + studentUniqueKey(computerControlInterface);
		}

		if (fileSize < 0 || fileSize > ChatAttachmentProtocol::MaxAttachmentSize || attachmentId.isEmpty())
		{
			return true;
		}

		if (!m_masterChats.contains(chatId))
		{
			MasterChatSession session;
			session.chatId = chatId;
			session.title = studentDisplayName(computerControlInterface);
			session.isGroup = false;
			session.participants = {session.title};
			session.targets = {computerControlInterface};
			m_masterChats.insert(chatId, session);
		}

		auto* server = ensureAttachmentServer();
		if (!server->isListening())
		{
			return true;
		}

		const QString baseTemp = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
		const QString savePath = QDir(baseTemp).filePath(
			QStringLiteral("VeyonChatAttachments/%1_%2").arg(attachmentId, fileName));
		const QByteArray token = QUuid::createUuid().toByteArray(QUuid::WithoutBraces);

		server->registerExpectedUpload(attachmentId, savePath, fileSize, token);

		MasterAttachmentInfo info;
		info.chatId = chatId;
		info.fileName = fileName;
		info.localFilePath = savePath;
		info.fileSize = fileSize;
		info.senderName = senderName;
		info.senderKey = studentUniqueKey(computerControlInterface);
		m_masterAttachments.insert(attachmentId, info);

		FeatureMessage grant{m_privateChatFeature.uid(), FeatureCommand::UploadAttachmentGrant};
		grant.addArgument(Argument::ChatId, chatId);
		grant.addArgument(Argument::AttachmentId, attachmentId);
		grant.addArgument(Argument::TransferHost, QString());
		grant.addArgument(Argument::TransferPort, static_cast<int>(server->serverPort()));
		grant.addArgument(Argument::TransferToken, token);
		sendFeatureMessage(grant, {computerControlInterface});

		return true;
	}

	return false;
}

bool PrivateChatFeaturePlugin::handleFeatureMessage(VeyonServerInterface& server,
													const MessageContext& messageContext,
													const FeatureMessage& message)
{
	if (message.featureUid() != m_privateChatFeature.uid())
	{
		return false;
	}

	const auto cmd = message.command<FeatureCommand>();
	auto* socket = qobject_cast<QTcpSocket*>(messageContext.ioDevice());
	if ((cmd == FeatureCommand::AttachmentAvailable || cmd == FeatureCommand::UploadAttachmentGrant) &&
		message.argument(Argument::TransferHost).toString().isEmpty() &&
		socket != nullptr)
	{
		FeatureMessage forwarded{message};
		forwarded.addArgument(Argument::TransferHost, socket->peerAddress().toString());
		server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(forwarded);
	}
	else
	{
		server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(message);
	}

	return true;
}

bool PrivateChatFeaturePlugin::handleFeatureMessageFromWorker(VeyonServerInterface& server,
															  const FeatureMessage& message)
{
	Q_UNUSED(server)

	if (message.featureUid() == m_privateChatFeature.uid())
	{
		QMutexLocker locker(&m_replyMutex);
		m_pendingReplies.append(message);
		return true;
	}

	return false;
}

void PrivateChatFeaturePlugin::sendAsyncFeatureMessages(VeyonServerInterface& server,
														const MessageContext& messageContext)
{
	QList<FeatureMessage> toSend;
	{
		QMutexLocker locker(&m_replyMutex);
		if (m_pendingReplies.isEmpty())
		{
			return;
		}
		toSend.swap(m_pendingReplies);
	}

	for (const auto& msg : std::as_const(toSend))
	{
		server.sendFeatureMessageReply(messageContext, msg);
	}
}

bool PrivateChatFeaturePlugin::handleFeatureMessage(VeyonWorkerInterface& worker, const FeatureMessage& message)
{
	if (message.featureUid() != m_privateChatFeature.uid())
	{
		return false;
	}

	auto* window = ensureStudentWindow(worker);
	const auto chatId = message.argument(Argument::ChatId).toString();
	const auto chatTitle = message.argument(Argument::ChatTitle).toString();
	const auto isGroup = message.argument(Argument::IsGroup).toBool();
	const auto participants = message.argument(Argument::Participants).toStringList();

	switch (message.command<FeatureCommand>())
	{
	case FeatureCommand::OpenChat:
		window->ensureConversation(chatId,
								   chatTitle.isEmpty() ? tr("Teacher") : chatTitle,
								   isGroup,
								   participants);
		window->selectConversation(chatId);
		window->show();
		VeyonCore::platform().coreFunctions().raiseWindow(window, true);
		return true;

	case FeatureCommand::ChatMessage:
	{
		const auto senderName = message.argument(Argument::SenderName).toString();
		const auto text = message.argument(Argument::Text).toString();
		window->ensureConversation(chatId,
								   chatTitle.isEmpty() ? tr("Teacher") : chatTitle,
								   isGroup,
								   participants);
		window->appendMessage(chatId,
							  senderName.isEmpty() ? tr("Teacher") : senderName,
							  text,
							  false);
		window->show();
		VeyonCore::platform().coreFunctions().raiseWindow(window, true);
		return true;
	}

	case FeatureCommand::AttachmentAvailable:
	{
		const auto senderName = message.argument(Argument::SenderName).toString();
		const auto attachmentId = message.argument(Argument::AttachmentId).toString();
		const auto fileName = ChatAttachmentProtocol::sanitizeFileName(message.argument(Argument::FileName).toString());
		const qint64 fileSize = message.argument(Argument::FileSize).toLongLong();
		const auto host = message.argument(Argument::TransferHost).toString();
		const int port = message.argument(Argument::TransferPort).toInt();
		const auto token = message.argument(Argument::TransferToken).toByteArray();

		StudentAttachmentInfo info;
		info.chatId = chatId;
		info.fileName = fileName;
		info.fileSize = fileSize;
		info.host = host;
		info.port = port;
		info.token = token;
		m_studentDownloads.insert(attachmentId, info);

		window->ensureConversation(chatId,
								   chatTitle.isEmpty() ? tr("Teacher") : chatTitle,
								   isGroup,
								   participants);
		window->appendAttachment(chatId,
								 senderName.isEmpty() ? tr("Teacher") : senderName,
								 attachmentId,
								 fileName,
								 fileSize,
								 false);
		window->show();
		VeyonCore::platform().coreFunctions().raiseWindow(window, true);
		return true;
	}

	case FeatureCommand::UploadAttachmentGrant:
	{
		const auto attachmentId = message.argument(Argument::AttachmentId).toString();
		const auto host = message.argument(Argument::TransferHost).toString();
		const int port = message.argument(Argument::TransferPort).toInt();
		const auto token = message.argument(Argument::TransferToken).toByteArray();

		const QString localPath = m_studentPendingUploads.value(attachmentId);
		if (!localPath.isEmpty() && m_attachmentClient)
		{
			m_attachmentClient->startUpload(host, port, token, attachmentId, localPath);
		}
		return true;
	}

	case FeatureCommand::CloseChat:
		window->markConversationClosed(chatId);
		return true;

	default:
		break;
	}

	return false;
}
