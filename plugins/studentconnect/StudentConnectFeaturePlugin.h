// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMap>
#include <QPointer>
#include <QSet>
#include <QStringList>
#include <QTextEdit>

#include "FeatureProviderInterface.h"
#include "VeyonWorkerInterface.h"

class QPushButton;
class QSystemTrayIcon;

class StudentConnectFeaturePlugin final : public QObject, FeatureProviderInterface, PluginInterface
{
	Q_OBJECT
	Q_PLUGIN_METADATA(IID "io.veyon.Veyon.Plugins.StudentConnect")
	Q_INTERFACES(PluginInterface FeatureProviderInterface)

public:
	enum class Argument { Enabled, VisiblePeers, OnlinePeers, AllowedRecipients, AllowedSenders, Recipients, Sender, Text, MessageId, PolicyVersion };
	Q_ENUM(Argument)

	enum class Command { Initialize = 1, ApplyPolicy, StudentMessage, DeliverMessage, PolicyApplied };
	Q_ENUM(Command)

	explicit StudentConnectFeaturePlugin(QObject* parent = nullptr);

	Plugin::Uid uid() const override
	{
		return Plugin::Uid{QStringLiteral("0e5a56b3-2d42-4a56-a49c-2a7ea8e771b4")};
	}
	QVersionNumber version() const override { return QVersionNumber(1, 0); }
	QString name() const override { return QStringLiteral("StudentConnect"); }
	QString description() const override { return tr("Teacher-controlled student-to-student messaging"); }
	QString vendor() const override { return QStringLiteral("Appfantasi"); }
	QString copyright() const override { return QStringLiteral("Copyright (C) Appfantasi"); }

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
	static constexpr int MaximumRecipientsPerMessage = 28;
	static constexpr int MaximumStudents = 128;
	static constexpr int MaximumMessagesPerWindow = 15;
	static constexpr qint64 MessageRateWindowMs = 10000;

	static QString canonicalName(const QString& name);
	static QString pairKey(const QString& sender, const QString& recipient);
	static QString boundedMessage(const QString& text);
	static QStringList sortedValues(const QSet<QString>& values);
	static bool validNameList(const QStringList& names);

	void loadMasterPolicy();
	bool persistMasterPolicy();
	void loadServicePolicy();
	bool persistServicePolicy();
	void showMasterDialog(VeyonMasterInterface& master);
	void refreshMasterView();
	void refreshGroupSelector();
	void rebuildAllowedPairsFromSources();
	void syncAllPolicies();
	void setGlobalEnabled(bool enabled);
	void syncPolicyToComputer(const ComputerControlInterface::Pointer& computer);
	QStringList visiblePeersFor(const QString& student) const;
	QStringList onlinePeersFor(const QString& student) const;
	QStringList allowedRecipientsFor(const QString& student) const;
	QStringList allowedSendersFor(const QString& student) const;
	void setStatus(const QString& status);
	void sendTeacherMessage();
	void saveSelectedGroup();
	void applySelectedGroup();
	void deleteSelectedGroup();
	void updatePairPermission(bool allow, bool block);
	void handleStudentMessage(ComputerControlInterface::Pointer source, const FeatureMessage& message);
	void showStudentDialog();
	void refreshStudentControls();
	void sendStudentMessage();
	void appendStudentText(const QString& sender, const QString& text);
	void refreshStudentConversation();
	bool allowStudentMessage();

	const Feature m_studentConnectFeature;
	const FeatureList m_features;

	QPointer<QDialog> m_masterDialog;
	QPointer<QListWidget> m_masterRoster;
	QPointer<QComboBox> m_senderSelector;
	QPointer<QComboBox> m_recipientSelector;
	QPointer<QComboBox> m_groupSelector;
	QPointer<QLabel> m_masterStatus;
	QPointer<QLabel> m_globalStatus;
	QPointer<QTextEdit> m_masterTranscript;
	QPointer<QLineEdit> m_masterTeacherMessageInput;
	QPointer<QPushButton> m_masterTeacherMessageButton;

	ComputerControlInterfaceList m_masterComputerInterfaces;
	QMap<QString, ComputerControlInterface::Pointer> m_computersByName;
	QMap<QString, QString> m_computerDisplayNames;
	QSet<QString> m_enabledStudents;
	QSet<QString> m_allowedPairs; // Effective union of individual and group grants.
	QSet<QString> m_individualAllowedPairs;
	QMap<QString, QSet<QString>> m_groupAllowedPairs;
	QSet<QString> m_blockedPairs;
	QMap<QString, QStringList> m_groups;
	QSet<QObject*> m_observedComputerInterfaces;
	bool m_masterPolicyLoaded{false};
	bool m_masterGlobalEnabled{false};
	qint64 m_masterPolicyVersion{0};
	QMap<QString, qint64> m_policyAcknowledgements;

	QPointer<QDialog> m_studentDialog;
	QPointer<QListWidget> m_studentRoster;
	QPointer<QTextEdit> m_studentTranscript;
	QPointer<QLineEdit> m_studentInput;
	QPointer<QLabel> m_studentStatus;
	QPointer<QPushButton> m_studentSendButton;
	QPointer<QPushButton> m_studentPauseButton;
	QPointer<QLabel> m_studentConversationTitle;
	QString m_studentActivePeer;
	QMap<QString, QStringList> m_studentConversations;
	bool m_studentPaused{false};
	QPointer<QSystemTrayIcon> m_studentTrayIcon;
	VeyonWorkerInterface* m_worker{nullptr};
	bool m_studentEnabled{false};
	QSet<QString> m_studentVisiblePeers;
	QSet<QString> m_studentOnlinePeers;
	QMap<QString, QString> m_studentPeerDisplayNames;
	QSet<QString> m_studentAllowedRecipients;
	QSet<QString> m_studentAllowedSenders;

	bool m_serviceEnabled{false};
	qint64 m_servicePolicyVersion{0};
	QSet<QString> m_serviceVisiblePeers;
	QSet<QString> m_serviceOnlinePeers;
	QSet<QString> m_serviceAllowedRecipients;
	QSet<QString> m_serviceAllowedSenders;
	QList<MessageContext> m_masterContexts;
	QList<qint64> m_studentMessageTimes;
};
