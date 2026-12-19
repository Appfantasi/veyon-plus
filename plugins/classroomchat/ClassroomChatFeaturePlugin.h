// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QDialog>
#include <QMap>
#include <QPointer>
#include <QTextEdit>

#include "FeatureProviderInterface.h"
#include "VeyonWorkerInterface.h"

class QComboBox;
class QLineEdit;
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
		Sender
	};
	Q_ENUM(Argument)

	enum class Command {
		OpenConversation = 1,
		TeacherText,
		StudentText,
		StudentHelpRequest,
		Initialize,
		CloseConversation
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
	static constexpr int MaximumMessageLength = 2000;

	void appendMasterMessage(const QString& sender, const QString& text);
	void appendStudentMessage(const QString& sender, const QString& text);
	void sendTeacherMessage();
	void sendStudentMessage();
	void showStudentDialog();

	const Feature m_chatFeature;
	const FeatureList m_features;

	QPointer<QDialog> m_masterDialog;
	QPointer<QTextEdit> m_masterTranscript;
	QPointer<QComboBox> m_masterStudentSelector;
	QPointer<QLineEdit> m_masterInput;
	QMap<QString, QUuid> m_masterConversationIds;
	ComputerControlInterfaceList m_masterComputerInterfaces;

	QPointer<QDialog> m_studentDialog;
	QPointer<QTextEdit> m_studentTranscript;
	QPointer<QLineEdit> m_studentInput;
	QUuid m_studentConversationId;
	VeyonWorkerInterface* m_worker{nullptr};

	// A separate service instance stores the authenticated master connection for each chat session.
	QMap<QUuid, MessageContext> m_conversationContexts;
	QList<MessageContext> m_masterContexts;
	QList<FeatureMessage> m_pendingHelpRequests;
};
