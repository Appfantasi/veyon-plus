#include "ChatPlugin.h"
#include "ChatMasterDialog.h"
#include "ChatStudentDialog.h"
#include "VeyonServerInterface.h"
#include "VeyonWorkerInterface.h"
#include "FeatureWorkerManager.h"
#include <QUdpSocket>
#include <QHostInfo>
#include <QMessageBox>

ChatPlugin::ChatPlugin(QObject* parent) :
	QObject(parent),
	m_chatFeature(QStringLiteral("ChatFeature"), Feature::Flag::Action | Feature::Flag::AllComponents,
				  uid(), Feature::Uid(), tr("Sohbet (Chat)"), {}, tr("Öğrencilerle karşılıklı sohbet başlatın."), QStringLiteral(":/core/user-group-new.png")),
	m_features({m_chatFeature})
{
	if (VeyonCore::component() == VeyonCore::Component::Master) {
		m_udpSocket = new QUdpSocket(this);
		m_udpSocket->bind(11411, QUdpSocket::ShareAddress);
		connect(m_udpSocket, &QUdpSocket::readyRead, this, &ChatPlugin::processPendingDatagrams);
	}
}

ChatPlugin::~ChatPlugin()
{
	qDeleteAll(m_masterDialogs);
	m_masterDialogs.clear();
	delete m_studentDialog;
}

void ChatPlugin::processPendingDatagrams()
{
	while (m_udpSocket->hasPendingDatagrams()) {
		QByteArray datagram;
		datagram.resize(m_udpSocket->pendingDatagramSize());
		QHostAddress sender;
		m_udpSocket->readDatagram(datagram.data(), datagram.size(), &sender);

		const QString data = QString::fromUtf8(datagram);
		if (data.startsWith(QStringLiteral("HAND:"))) {
			const QString host = data.section(QStringLiteral(":"), 1);
			QMessageBox::information(nullptr, tr("El Kaldırma"),
								 tr("%1 (%2) adlı öğrenci soru sormak istiyor!").arg(host, sender.toString()));
		}
	}
}

bool ChatPlugin::controlFeature(Feature::Uid featureUid, Operation operation, const QVariantMap& arguments,
								const ComputerControlInterfaceList& computerControlInterfaces)
{
	Q_UNUSED(arguments);
	if (featureUid != m_chatFeature.uid()) return false;

	if (operation == Operation::Start) {
		if (computerControlInterfaces.isEmpty()) {
			qWarning() << "Veyon Plus chat: no selected student computers";
			if (VeyonCore::component() == VeyonCore::Component::Master) {
				QMessageBox::information(nullptr, tr("Chat docente-studente"),
					tr("Seleziona almeno un PC studente online prima di avviare la chat."));
			}
			return false;
		}

		// Create one private conversation for each selected student computer.
		// Never send a message from one student's window to the whole selection.
		for (const auto& controlInterface : computerControlInterfaces) {
			if (controlInterface.isNull()) {
				continue;
			}

			const QString computerName = controlInterface->computerName();
			ChatMasterDialog* dialog = m_masterDialogs.value(computerName, nullptr);
			ComputerControlInterfaceList singleInterface;
			singleInterface.append(controlInterface);

			if (!dialog) {
				dialog = new ChatMasterDialog(this, singleInterface);
				m_masterDialogs.insert(computerName, dialog);
			} else {
				dialog->setTargetInterfaces(singleInterface);
			}

			dialog->show();
			dialog->raise();
			dialog->activateWindow();
			dialog->receiveMessage(tr("Sistema"),
				tr("Richiesta di apertura inviata a %1. In attesa della conferma dello studente…")
					.arg(computerName));

			qInfo().noquote() << "Veyon Plus chat: sending OpenChat to" << computerName;
			FeatureMessage openMessage{featureUid, ChatCommand::OpenChat};
			sendFeatureMessage(openMessage, singleInterface);
		}
		return !computerControlInterfaces.isEmpty();
	}
	return false;
}

bool ChatPlugin::handleFeatureMessage(ComputerControlInterface::Pointer computerControlInterface,
									  const FeatureMessage& message)
{
	if (message.featureUid() != m_chatFeature.uid() || computerControlInterface.isNull()) {
		return false;
	}

	const auto command = message.command<ChatCommand>();
	if (command != ChatCommand::StudentMessage && command != ChatCommand::StudentStatus) {
		return false;
	}

	const QString computerName = computerControlInterface->computerName();
	ChatMasterDialog* dialog = m_masterDialogs.value(computerName, nullptr);
	if (!dialog) {
		ComputerControlInterfaceList singleInterface;
		singleInterface.append(computerControlInterface);
		dialog = new ChatMasterDialog(this, singleInterface);
		m_masterDialogs.insert(computerName, dialog);
	}

	if (command == ChatCommand::StudentStatus) {
		const QString status = message.argument(ChatArgument::StatusText).toString();
		dialog->receiveMessage(computerName, tr("Stato chat: %1").arg(status));
	} else {
		const QString msg = message.argument(ChatArgument::Message).toString();
		dialog->receiveMessage(computerName, msg);
	}
	dialog->show();
	dialog->raise();
	dialog->activateWindow();
	return true;
}

bool ChatPlugin::handleFeatureMessage(VeyonServerInterface& server,
									  const MessageContext& messageContext,
									  const FeatureMessage& message)
{
	if (message.featureUid() != m_chatFeature.uid()) return false;

	// Remember the authenticated Master connection for this computer. Replies
	// from the local student worker will be delivered only to this connection.
	m_masterConnection = messageContext.connection();
	qInfo() << "Veyon Plus chat: server forwarding command"
			<< static_cast<int>(message.command<ChatCommand>());
	server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(message);
	return true;
}

bool ChatPlugin::handleFeatureMessageFromWorker(VeyonServerInterface& server,
											const FeatureMessage& message)
{
	Q_UNUSED(server);
	if (message.featureUid() != m_chatFeature.uid()) {
		return false;
	}

	const auto command = message.command<ChatCommand>();
	if (command != ChatCommand::StudentMessage && command != ChatCommand::StudentStatus) {
		return false;
	}

	m_pendingStudentMessages.enqueue(message);
	return true;
}

void ChatPlugin::sendAsyncFeatureMessages(VeyonServerInterface& server,
										  const MessageContext& messageContext)
{
	if (m_masterConnection.isNull() ||
		messageContext.connection() != m_masterConnection.data()) {
		return;
	}

	while (!m_pendingStudentMessages.isEmpty()) {
		const FeatureMessage message(m_pendingStudentMessages.head());
		if (!server.sendFeatureMessageReply(messageContext, message)) {
			break;
		}
		m_pendingStudentMessages.removeFirst();
	}
}

bool ChatPlugin::handleFeatureMessage(VeyonWorkerInterface& worker, const FeatureMessage& message)
{
	if (message.featureUid() != m_chatFeature.uid()) return false;

	m_worker = &worker;
	const auto cmd = message.command<ChatCommand>();
	qInfo() << "Veyon Plus chat: worker received command" << static_cast<int>(cmd);

	if (cmd == ChatCommand::OpenChat) {
		if (!m_studentDialog) {
			m_studentDialog = new ChatStudentDialog(this);
		}
		m_studentDialog->showNormal();
		m_studentDialog->raise();
		m_studentDialog->activateWindow();
		m_studentDialog->setFocus();

		// Confirm that the command reached the interactive student worker and
		// that the chat window was created and shown.
		FeatureMessage statusReply(m_chatFeature.uid(), ChatCommand::StudentStatus);
		statusReply.addArgument(ChatArgument::StatusText, tr("Finestra aperta sul PC studente"));
		worker.sendFeatureMessageReply(statusReply);
		qInfo().noquote() << "Veyon Plus chat: student window opened on" << QHostInfo::localHostName();
		return true;
	}
	else if (cmd == ChatCommand::MasterMessage) {
		if (!m_studentDialog) {
			m_studentDialog = new ChatStudentDialog(this);
		}
		m_studentDialog->receiveMessage(message.argument(ChatArgument::Message).toString());
		return true;
	}

	return false;
}

void ChatPlugin::sendMasterMessage(const QString& msg, const ComputerControlInterfaceList& interfaces)
{
	FeatureMessage fmsg(m_chatFeature.uid(), ChatCommand::MasterMessage);
	fmsg.addArgument(ChatArgument::Message, msg);
	sendFeatureMessage(fmsg, interfaces);
}

void ChatPlugin::sendStudentMessage(const QString& msg)
{
	if (!m_worker) {
		return;
	}

	FeatureMessage reply(m_chatFeature.uid(), ChatCommand::StudentMessage);
	reply.addArgument(ChatArgument::Message, msg);
	reply.addArgument(ChatArgument::Sender, QHostInfo::localHostName());
	m_worker->sendFeatureMessageReply(reply);
}
