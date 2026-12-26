// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QDialog>
#include <QList>
#include <QMap>
#include <QPointer>
#include <QPair>
#include <QSet>
#include <QStringList>
#include <QTextEdit>

#include "ClassroomChatAttachmentReceiver.h"
#include "ClassroomChatAttachmentSender.h"

#include <memory>
#include "FeatureProviderInterface.h"
#include "VeyonWorkerInterface.h"

class ComputerControlInterface;
class QComboBox;
class QLineEdit;
class QListWidget;
class QSystemTrayIcon;
class QTimer;
class QPushButton;
class VeyonMasterInterface;

class ClassroomChatFeaturePlugin : public QObject, FeatureProviderInterface, PluginInterface
{
	Q_OBJECT
	Q_PLUGIN_METADATA(IID "io.veyon.Veyon.Plugins.ClassroomChat")
	Q_INTERFACES(PluginInterface FeatureProviderInterface)

public:
	enum class Argument {
		ConversationId,
		Text,
		Sender,
		RequestId,
		Status,
		MessageId,
		TransferId,
		FileName,
		FileSize,
		ChunkIndex,
		Data,
		Sha256
	};
	Q_ENUM(Argument)

	enum class Command {
		OpenConversation = 1,
		TeacherText,
		StudentText,
		StudentHelpRequest,
		Initialize,
		CloseConversation,
		PauseConversation = 7,
		ResumeConversation = 8,
		HelpRequestStatus = 9,
		DismissHelpRequest = 10,
		DeliveryReceipt = 11,
		DisableClassChat = 12,
		EnableClassChat = 13,
		DisableStudentChat = 14,
		EnableStudentChat = 15,
		BlockStudentWriting = 16,
		UnblockStudentWriting = 17,
		HelpRequestReceipt = 18,
		BlockStudentReplies = 19,
		UnblockStudentReplies = 20,
		BlockTeacherMessages = 21,
		UnblockTeacherMessages = 22,
		AdministrationReceipt = 23,
		AdministrationApplied = 24,

		// Chat attachment protocol. Keep these values append-only: existing command
		// numbers are persisted in deployed Veyon Plus builds.
		TeacherAttachmentOffer = 25,
		TeacherAttachmentAccept = 26,
		TeacherAttachmentReject = 27,
		TeacherAttachmentChunk = 28,
		TeacherAttachmentFinish = 29,
		TeacherAttachmentCancel = 30,
		StudentAttachmentOffer = 31,
		StudentAttachmentAccept = 32,
		StudentAttachmentReject = 33,
		StudentAttachmentChunk = 34,
		StudentAttachmentFinish = 35,
		StudentAttachmentCancel = 36,
		AttachmentReceipt = 37,
		TeacherAttachmentChunkAck = 38,
		StudentAttachmentChunkAck = 39
	};
	Q_ENUM(Command)

	explicit ClassroomChatFeaturePlugin(QObject* parent = nullptr);
	~ClassroomChatFeaturePlugin() override = default;

	Plugin::Uid uid() const override
	{
		return Plugin::Uid{QStringLiteral("bb19f3b2-c80e-4e56-a15b-5296e2d7d1a1")};
	}

	QVersionNumber version() const override
	{
		return QVersionNumber(1, 0);
	}

	QString name() const override
	{
		return QStringLiteral("ClassroomChat");
	}

	QString description() const override
	{
		return tr("Bidirectional teacher-student classroom chat");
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
	QStringList sensitiveArguments(Feature::Uid featureUid) const override;
	bool controlFeature(Feature::Uid featureUid, Operation operation, const QVariantMap& arguments,
						const ComputerControlInterfaceList& computerControlInterfaces) override;

	bool startFeature(VeyonMasterInterface& master, const Feature& feature,
					  const ComputerControlInterfaceList& computerControlInterfaces) override;

	bool handleFeatureMessage(ComputerControlInterface::Pointer computerControlInterface,
							  const FeatureMessage& message) override;
	bool handleFeatureMessage(VeyonServerInterface& server, const MessageContext& messageContext,
							  const FeatureMessage& message) override;
	bool handleFeatureMessageFromWorker(VeyonServerInterface& server, const FeatureMessage& message) override;
	bool handleFeatureMessage(VeyonWorkerInterface& worker, const FeatureMessage& message) override;
	void sendAsyncFeatureMessages(VeyonServerInterface& server, const MessageContext& messageContext) override;
	bool isFeatureActive(VeyonServerInterface& server, Feature::Uid featureUid) const override;

private:
	// Attachment transport limits. Chunks are intentionally much smaller than the
	// Veyon feature-message transport limit; transfer state is bounded per session.
	static constexpr qint64 MaximumAttachmentSize = 2LL * 1024 * 1024 * 1024;
	static constexpr int AttachmentChunkSize = 64 * 1024;
	static constexpr int MaximumActiveAttachmentTransfers = 2;
	static constexpr int MaximumQueuedStudentAttachmentTransfers = 30;
	static constexpr int MaximumMessageLength = 2000;
	static constexpr int MaximumActiveConversations = 128;
	static constexpr int MaximumMasterContexts = 32;
	static constexpr int MaximumPendingHelpRequests = 64;
	static constexpr int MaximumMessagesPerWindow = 20;
	static constexpr qint64 MessageRateWindowMs = 10000;
	static constexpr int MaximumHelpRequestsPerWindow = 5;
	static constexpr qint64 HelpRateWindowMs = 60000;

	bool setMasterGlobalChatDisabled(bool disabled);
	void sendGlobalClassChatStateToComputer(ComputerControlInterface* computerInterface, const QString& status);
	void observeMasterComputerInterface(ComputerControlInterface* computerInterface);
	void appendMasterMessage(const QString& computerName, const QString& sender, const QString& text,
							 const QUuid& deliveryMessageId = QUuid{}, const QString& deliveryStatus = QString());
	void updateMasterMessageDeliveryStatus(const QString& computerName, const QUuid& messageId,
										   const QString& deliveryStatus);
	void refreshMasterTranscript();
	void exportMasterTranscript();
	bool persistMasterConversationAdministration();
	void setMasterConversationSuspended(bool suspended);
	void setMasterConversationClosed(bool closed);
	bool addMasterHelpRequest(const QString& computerName, const QString& text, const QUuid& requestId);
	void updateSelectedHelpRequestStatus(const QString& status);
	bool persistMasterHelpRequests();
	bool persistStudentHelpRequestIds();
	bool removeStudentHelpRequestId(const QUuid& requestId);
	void appendStudentMessage(const QString& sender, const QString& text,
							 const QUuid& deliveryMessageId = QUuid{}, const QString& deliveryStatus = QString());
	void refreshStudentTranscript();
	void updateStudentMessageDeliveryStatus(const QUuid& messageId, const QString& deliveryStatus);
	void sendTeacherMessage();
	void sendTeacherAttachment();
	void sendNextTeacherAttachmentChunk(const QUuid& transferId);
	void sendTeacherMessageToComputer(const QString& computerName, const QUuid& conversationId,
									 const QString& text, const QString& label);
	void sendStudentMessage();
	void sendStudentAttachment();
	void sendNextStudentAttachmentChunk(const QUuid& transferId);
	void startNextQueuedStudentAttachment();
	void refreshAttachmentMonitor();
	void sendStudentHelpRequest();
	void showStudentDialog();
	void observeMasterConnection(QObject* connection);
	bool allowConversationMessage(const QUuid& conversationId);
	bool allowHelpRequest();

	const Feature m_chatFeature;
	const Feature m_disableClassChatFeature;
	const Feature m_enableClassChatFeature;
	const FeatureList m_features;

	QPointer<QDialog> m_masterDialog;
	QPointer<QTextEdit> m_masterTranscript;
	QPointer<QLineEdit> m_masterHistorySearch;
	QPointer<QLineEdit> m_masterHistoryDate;
	QPointer<QPushButton> m_masterClearTranscriptButton;
	QPointer<QPushButton> m_masterShowHistoryButton;
	QPointer<QComboBox> m_masterStudentSelector;
	QPointer<QListWidget> m_masterRoster;
	QPointer<QListWidget> m_masterHelpQueue;
	QPointer<QLineEdit> m_masterInput;
	QPointer<QPushButton> m_masterSendButton;
	QPointer<QPushButton> m_masterPauseButton;
	QPointer<QPushButton> m_masterResumeButton;
	QPointer<QPushButton> m_masterCloseButton;
	QPointer<QPushButton> m_masterReopenButton;
	QPointer<QPushButton> m_masterExportButton;
	QPointer<QPushButton> m_masterOpenAttachmentFolderButton;
	QString m_masterLastReceivedAttachmentDirectory;
	QPointer<QPushButton> m_masterDisableClassChatButton;
	QPointer<QPushButton> m_masterEnableClassChatButton;
	QPointer<QListWidget> m_masterAttachmentMonitor;
	QPointer<QTimer> m_masterAttachmentMonitorTimer;
	QMap<QString, QStringList> m_masterStudentTranscripts;
	// Entries shown after a teacher clears one student's transcript window.
	// This map is transient and never persisted; saved history stays intact.
	QMap<QString, QStringList> m_masterLiveTranscriptsAfterClear;
	QMap<QUuid, QPair<QString, QString>> m_masterHelpRequestDetails;
	QMap<QUuid, QString> m_masterHelpRequestStatuses;
	QMap<QString, QUuid> m_masterConversationIds;
	QMap<QUuid, QString> m_pendingDeliveryReceipts;
	QMap<QUuid, std::shared_ptr<ClassroomChatAttachmentSender>> m_masterAttachmentSenders;
	QMap<QUuid, QString> m_masterAttachmentComputers;
	QMap<QUuid, QUuid> m_masterAttachmentConversations;
	QMap<QUuid, quint32> m_masterAttachmentAwaitingChunkAcks;
	QMap<QUuid, QString> m_masterStudentAttachmentComputers;
	QList<QUuid> m_masterStudentAttachmentQueue;
	QMap<QUuid, FeatureMessage> m_masterQueuedStudentAttachmentOffers;
	QMap<QUuid, QString> m_masterQueuedStudentAttachmentComputers;
	struct AttachmentProgressSample
	{
		qint64 bytes{0};
		qint64 timestampMs{0};
		double bytesPerSecond{0.0};
	};
	QMap<QUuid, AttachmentProgressSample> m_masterAttachmentProgressSamples;
	ClassroomChatAttachmentReceiver m_masterAttachmentReceiver;
	QSet<QUuid> m_masterAttachmentLastChunkSent;
	QSet<QUuid> m_masterAcceptedAttachmentTransfers;
	QSet<QUuid> m_pendingStudentDeliveryReceipts;
	ComputerControlInterfaceList m_masterComputerInterfaces;
	ComputerControlInterfaceList m_masterAllComputerInterfaces;
	QSet<ComputerControlInterface*> m_observedMasterComputerInterfaces;

	QPointer<QDialog> m_studentDialog;
	QPointer<QTextEdit> m_studentTranscript;
	// Number of persisted student-history entries hidden by the view-only clear action.
	int m_studentTranscriptHiddenHistoryEntries{0};
	QPointer<QLineEdit> m_studentInput;
	QPointer<QPushButton> m_studentSendButton;
	QPointer<QPushButton> m_studentHelpButton;
	QPointer<QPushButton> m_studentAttachButton;
	QPointer<QPushButton> m_studentOpenAttachmentFolderButton;
	QString m_studentLastReceivedAttachmentDirectory;
	QUuid m_studentConversationId;
	VeyonWorkerInterface* m_worker{nullptr};
	QSystemTrayIcon* m_studentTrayIcon{nullptr};

	// A separate service instance stores the authenticated master connection for each chat session.
	QMap<QUuid, MessageContext> m_conversationContexts;
	QList<MessageContext> m_masterContexts;
	QMap<QUuid, MessageContext> m_pendingAdministrationContexts;
	QMap<QUuid, QUuid> m_teacherAttachmentTransfers;
	QSet<QUuid> m_acceptedTeacherAttachmentTransfers;
	QMap<QUuid, QUuid> m_studentAttachmentTransfers;
	QSet<QUuid> m_acceptedStudentAttachmentTransfers;
	QMap<QUuid, std::shared_ptr<ClassroomChatAttachmentSender>> m_studentAttachmentSenders;
	QMap<QUuid, quint32> m_studentAttachmentAwaitingChunkAcks;
	QSet<QUuid> m_studentAttachmentLastChunkSent;
	QSet<QUuid> m_studentAcceptedAttachmentTransfers;
	ClassroomChatAttachmentReceiver m_attachmentReceiver;
	QList<FeatureMessage> m_pendingHelpRequests;
	QSet<QUuid> m_pendingHelpRequestIds;
	QMap<QUuid, QString> m_serverHelpRequestStatuses;
	bool m_serverHelpQueuePersistenceHealthy{true};
	QSet<QUuid> m_studentHelpRequestIds;
	QSet<QObject*> m_observedMasterConnections;
	QSet<QUuid> m_suspendedConversations;
	QSet<QString> m_masterSuspendedComputers;
	QSet<QString> m_masterClosedComputers;
	bool m_studentConversationSuspended{false};
	bool m_studentChatGloballyDisabled{false};
	bool m_serverChatGloballyDisabled{false};
	bool m_masterChatGloballyDisabled{false};
	bool m_serverStudentChatDisabled{false};
	bool m_serverStudentWritingBlocked{false};
	bool m_serverStudentRepliesBlocked{false};
	bool m_serverTeacherMessagesBlocked{false};
	bool m_studentTeacherMessagesBlocked{false};
	bool m_studentWritingBlocked{false};
	bool m_studentRepliesBlocked{false};
	bool m_studentChatIndividuallyDisabled{false};
	QSet<QString> m_masterStudentChatDisabled;
	QSet<QString> m_masterStudentWritingBlocked;
	QSet<QString> m_masterStudentRepliesBlocked;
	QSet<QString> m_masterTeacherMessagesBlocked;
	QMap<QUuid, QList<qint64>> m_conversationMessageTimes;
	QList<qint64> m_helpRequestTimes;
};
