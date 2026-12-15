#pragma once

#include "FeatureProviderInterface.h"
#include <QPointer>
#include <QIODevice>
#include <QQueue>
#include <QHash>
#include <QVariantMap>

class ChatMasterDialog;
class ChatStudentDialog;
class QUdpSocket;

enum class ChatCommand {
	OpenChat = 0,
	MasterMessage = 1,
	StudentMessage = 2,
	StudentStatus = 3
};

enum class ChatArgument {
	Message = 0,
	Sender = 1,
	StatusText = 2
};

class ChatPlugin : public QObject, public FeatureProviderInterface, public PluginInterface
{
	Q_OBJECT
	Q_PLUGIN_METADATA(IID PluginInterface_iid)
	Q_INTERFACES(FeatureProviderInterface PluginInterface)
public:
	explicit ChatPlugin(QObject* parent = nullptr);
	~ChatPlugin() override;

	Plugin::Uid uid() const override { return Plugin::Uid{QStringLiteral("e0b8d6e3-1234-4bc5-a67b-123456789abc")}; }
	QVersionNumber version() const override { return QVersionNumber(1, 0); }
	QString name() const override { return QStringLiteral("chat"); }
	QString description() const override { return tr("2-Way Chat Plugin"); }
	QString vendor() const override { return QStringLiteral("Veyon Plus"); }
	QString copyright() const override { return QStringLiteral("Veyon Plus"); }
	const FeatureList& featureList() const override { return m_features; }

	bool controlFeature(Feature::Uid featureUid, Operation operation, const QVariantMap& arguments,
						const ComputerControlInterfaceList& computerControlInterfaces) override;

	bool handleFeatureMessage(ComputerControlInterface::Pointer computerControlInterface,
							  const FeatureMessage& message) override;

	bool handleFeatureMessage(VeyonServerInterface& server,
							  const MessageContext& messageContext,
							  const FeatureMessage& message) override;

	bool handleFeatureMessageFromWorker(VeyonServerInterface& server,
										const FeatureMessage& message) override;

	void sendAsyncFeatureMessages(VeyonServerInterface& server,
								  const MessageContext& messageContext) override;

	bool handleFeatureMessage(VeyonWorkerInterface& worker, const FeatureMessage& message) override;

public Q_SLOTS:
	void sendMasterMessage(const QString& msg, const ComputerControlInterfaceList& interfaces);
	void sendStudentMessage(const QString& msg);
	void processPendingDatagrams();

private:
	const Feature m_chatFeature;
	const FeatureList m_features;

	QHash<QString, ChatMasterDialog*> m_masterDialogs;
	ChatStudentDialog* m_studentDialog = nullptr;
	VeyonWorkerInterface* m_worker = nullptr;
	QUdpSocket* m_udpSocket = nullptr;

	// Server-side routing: keep student replies on the same authenticated
	// Master connection that opened the chat on this computer.
	QPointer<QIODevice> m_masterSocket;
	QQueue<FeatureMessage> m_pendingStudentMessages;
};
