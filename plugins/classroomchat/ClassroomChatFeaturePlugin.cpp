// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <utility>

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTextCursor>
#include <QVBoxLayout>

#include "ClassroomChatFeaturePlugin.h"
#include "FeatureWorkerManager.h"
#include "ComputerControlInterface.h"
#include "VeyonMasterInterface.h"
#include "VeyonServerInterface.h"

namespace
{
void appendPlainText(QTextEdit* view, const QString& sender, const QString& text)
{
	if (view == nullptr)
	{
		return;
	}

	auto cursor = view->textCursor();
	cursor.movePosition(QTextCursor::End);
	cursor.insertText(QStringLiteral("[%1] %2\n").arg(sender, text));
	view->setTextCursor(cursor);
	view->ensureCursorVisible();
}

QString boundedMessage(const QString& text)
{
	return text.left(2000).trimmed();
}
}


ClassroomChatFeaturePlugin::ClassroomChatFeaturePlugin(QObject* parent) :
	QObject(parent),
	m_chatFeature(QStringLiteral("ClassroomChat"),
				  Feature::Flag::Action | Feature::Flag::AllComponents,
				  Feature::Uid("decbf2f1-5b13-4f4a-9c2c-cd3f0b5d17e1"),
				  Feature::Uid(),
				  tr("Classroom Chat"), {},
				  tr("Open a private chat with the selected student computers.")),
	m_features({m_chatFeature})
{
}


const FeatureList& ClassroomChatFeaturePlugin::featureList() const
{
	return m_features;
}


QStringList ClassroomChatFeaturePlugin::sensitiveArguments(Feature::Uid featureUid) const
{
	// Chat contents are private classroom communications and must never appear in debug logs.
	if (featureUid == m_chatFeature.uid())
	{
		return sensitiveArgumentKeys({Argument::Text});
	}

	return {};
}


bool ClassroomChatFeaturePlugin::controlFeature(Feature::Uid featureUid, Operation operation,
												const QVariantMap& arguments,
												const ComputerControlInterfaceList& computerControlInterfaces)
{
	if (featureUid != m_chatFeature.uid() || operation != Operation::Start)
	{
		return false;
	}

	const auto text = boundedMessage(arguments.value(argToString(Argument::Text)).toString());
	const auto conversationId = arguments.value(argToString(Argument::ConversationId)).toUuid();
	if (text.isEmpty() || conversationId.isNull())
	{
		return false;
	}

	sendFeatureMessage(FeatureMessage{m_chatFeature.uid(), Command::TeacherText}
						   .addArgument(Argument::ConversationId, conversationId)
						   .addArgument(Argument::Text, text)
						   .addArgument(Argument::Sender, QStringLiteral("Docente")),
					   computerControlInterfaces);
	return true;
}


bool ClassroomChatFeaturePlugin::startFeature(VeyonMasterInterface& master, const Feature& feature,
											  const ComputerControlInterfaceList& computerControlInterfaces)
{
	if (feature.uid() != m_chatFeature.uid())
	{
		return false;
	}

	if (m_masterDialog)
	{
		m_masterDialog->show();
		m_masterDialog->raise();
		m_masterDialog->activateWindow();
		return true;
	}

	m_masterConversationIds.clear();
	m_masterComputerInterfaces = computerControlInterfaces;

	auto dialog = new QDialog(master.mainWindow());
	dialog->setWindowTitle(tr("Veyon Plus - Classroom Chat"));
	dialog->setMinimumSize(520, 360);
	dialog->setAttribute(Qt::WA_DeleteOnClose);

	auto layout = new QVBoxLayout(dialog);
	layout->addWidget(new QLabel(tr("Seleziona lo studente per aprire una chat privata"), dialog));
	auto studentSelector = new QComboBox(dialog);
	layout->addWidget(studentSelector);
	m_masterStudentSelector = studentSelector;

	auto transcript = new QTextEdit(dialog);
	transcript->setReadOnly(true);
	layout->addWidget(transcript, 1);

	auto inputLayout = new QHBoxLayout;
	auto input = new QLineEdit(dialog);
	input->setMaxLength(MaximumMessageLength);
	input->setPlaceholderText(tr("Scrivi un messaggio..."));
	auto sendButton = new QPushButton(tr("Invia"), dialog);
	inputLayout->addWidget(input, 1);
	inputLayout->addWidget(sendButton);
	layout->addLayout(inputLayout);

	m_masterDialog = dialog;
	m_masterTranscript = transcript;
	m_masterInput = input;

	connect(sendButton, &QPushButton::clicked, this, &ClassroomChatFeaturePlugin::sendTeacherMessage);
	connect(input, &QLineEdit::returnPressed, this, &ClassroomChatFeaturePlugin::sendTeacherMessage);
	connect(dialog, &QDialog::finished, this, [this](int) {
		for (auto it = m_masterConversationIds.cbegin(); it != m_masterConversationIds.cend(); ++it)
		{
			for (const auto& controlInterface : std::as_const(m_masterComputerInterfaces))
			{
				if (controlInterface && controlInterface->computerName() == it.key())
				{
					controlInterface->sendFeatureMessage(FeatureMessage{m_chatFeature.uid(), Command::CloseConversation}
																	.addArgument(Argument::ConversationId, it.value()));
					break;
				}
			}
		}
		m_masterDialog = nullptr;
		m_masterTranscript = nullptr;
		m_masterInput = nullptr;
		m_masterStudentSelector = nullptr;
		m_masterConversationIds.clear();
		m_masterComputerInterfaces.clear();
	});

	appendMasterMessage(tr("Sistema"), tr("Chat pronta. Ogni studente dispone di una conversazione separata."));
	for (const auto& controlInterface : m_masterComputerInterfaces)
	{
		if (controlInterface == nullptr)
		{
			continue;
		}
		const auto computerName = controlInterface->computerName();
		if (computerName.isEmpty() || m_masterConversationIds.contains(computerName))
		{
			continue;
		}
		const auto conversationId = QUuid::createUuid();
		m_masterConversationIds.insert(computerName, conversationId);
		m_masterStudentSelector->addItem(computerName, computerName);
		controlInterface->sendFeatureMessage(FeatureMessage{m_chatFeature.uid(), Command::OpenConversation}
													.addArgument(Argument::ConversationId, conversationId)
													.addArgument(Argument::Sender, QStringLiteral("Docente")));
	}
	if (m_masterStudentSelector->count() == 0)
	{
		sendButton->setEnabled(false);
		input->setEnabled(false);
		appendMasterMessage(tr("Sistema"), tr("Nessun computer studente disponibile."));
	}

	dialog->show();
	input->setFocus();
	return true;
}


void ClassroomChatFeaturePlugin::sendTeacherMessage()
{
	if (m_masterInput == nullptr || m_masterStudentSelector == nullptr)
	{
		return;
	}

	const auto text = boundedMessage(m_masterInput->text());
	if (text.isEmpty())
	{
		return;
	}

	const auto selectedComputer = m_masterStudentSelector->currentData().toString();
	const auto conversationId = m_masterConversationIds.value(selectedComputer);
	if (selectedComputer.isEmpty() || conversationId.isNull())
	{
		return;
	}

	for (const auto& controlInterface : m_masterComputerInterfaces)
	{
		if (controlInterface && controlInterface->computerName() == selectedComputer)
		{
			controlInterface->sendFeatureMessage(FeatureMessage{m_chatFeature.uid(), Command::TeacherText}
													.addArgument(Argument::ConversationId, conversationId)
													.addArgument(Argument::Text, text)
													.addArgument(Argument::Sender, QStringLiteral("Docente")));
			appendMasterMessage(selectedComputer + QStringLiteral(" - ") + tr("Docente"), text);
			break;
		}
	}

	m_masterInput->clear();
}


void ClassroomChatFeaturePlugin::sendStudentMessage()
{
	if (m_studentInput == nullptr || m_worker == nullptr)
	{
		return;
	}

	const auto text = boundedMessage(m_studentInput->text());
	if (text.isEmpty())
	{
		return;
	}

	if (m_studentConversationId.isNull())
	{
		FeatureMessage helpRequest{m_chatFeature.uid(), Command::StudentHelpRequest};
		helpRequest.addArgument(Argument::Text, text)
			.addArgument(Argument::Sender, QStringLiteral("Studente"));
		if (m_worker->sendFeatureMessageReply(helpRequest))
		{
			appendStudentMessage(tr("Tu"), text);
			m_studentInput->clear();
		}
		return;
	}

	FeatureMessage reply{m_chatFeature.uid(), Command::StudentText};
	reply.addArgument(Argument::ConversationId, m_studentConversationId)
		.addArgument(Argument::Text, text)
		.addArgument(Argument::Sender, QStringLiteral("Studente"));

	if (m_worker->sendFeatureMessageReply(reply))
	{
		appendStudentMessage(tr("Tu"), text);
		m_studentInput->clear();
	}
}


void ClassroomChatFeaturePlugin::appendMasterMessage(const QString& sender, const QString& text)
{
	appendPlainText(m_masterTranscript, sender, text);
}


void ClassroomChatFeaturePlugin::appendStudentMessage(const QString& sender, const QString& text)
{
	appendPlainText(m_studentTranscript, sender, text);
}


void ClassroomChatFeaturePlugin::showStudentDialog()
{
	if (m_studentDialog)
	{
		m_studentDialog->show();
		return;
	}

	auto dialog = new QDialog;
	dialog->setWindowTitle(tr("Veyon Plus - Chat dello studente"));
	dialog->setMinimumSize(420, 300);
	dialog->setAttribute(Qt::WA_DeleteOnClose);

	auto layout = new QVBoxLayout(dialog);
	layout->addWidget(new QLabel(tr("Chat con il docente - puoi chiedere aiuto in qualsiasi momento."), dialog));
	auto transcript = new QTextEdit(dialog);
	transcript->setReadOnly(true);
	layout->addWidget(transcript, 1);

	auto inputLayout = new QHBoxLayout;
	auto input = new QLineEdit(dialog);
	input->setMaxLength(MaximumMessageLength);
	input->setPlaceholderText(tr("Scrivi al docente..."));
	auto sendButton = new QPushButton(tr("Invia"), dialog);
	auto helpButton = new QPushButton(tr("Chiedi aiuto"), dialog);
	inputLayout->addWidget(input, 1);
	inputLayout->addWidget(sendButton);
	inputLayout->addWidget(helpButton);
	layout->addLayout(inputLayout);

	m_studentDialog = dialog;
	m_studentTranscript = transcript;
	m_studentInput = input;

	connect(sendButton, &QPushButton::clicked, this, &ClassroomChatFeaturePlugin::sendStudentMessage);
	connect(input, &QLineEdit::returnPressed, this, &ClassroomChatFeaturePlugin::sendStudentMessage);
	connect(helpButton, &QPushButton::clicked, this, [this]() {
		if (m_studentInput)
		{
			m_studentInput->setText(tr("Ho bisogno di aiuto."));
			sendStudentMessage();
		}
	});
	connect(dialog, &QDialog::finished, this, [this](int) {
		if (m_worker && m_studentConversationId.isNull() == false)
		{
			FeatureMessage closeMessage{m_chatFeature.uid(), Command::CloseConversation};
			closeMessage.addArgument(Argument::ConversationId, m_studentConversationId);
			m_worker->sendFeatureMessageReply(closeMessage);
		}
		m_studentDialog = nullptr;
		m_studentTranscript = nullptr;
		m_studentInput = nullptr;
		m_studentConversationId = QUuid{};
	});

	appendStudentMessage(tr("Sistema"), tr("Chat disponibile. Puoi inviare un messaggio o chiedere aiuto."));
	dialog->show();
}


bool ClassroomChatFeaturePlugin::handleFeatureMessage(ComputerControlInterface::Pointer computerControlInterface,
													   const FeatureMessage& message)
{
	if (message.featureUid() != m_chatFeature.uid())
	{
		return false;
	}

	const auto computerName = computerControlInterface ? computerControlInterface->computerName() : tr("Studente");
	const auto command = message.command<Command>();

	if (command == Command::StudentText &&
		m_masterConversationIds.value(computerName) == message.argument(Argument::ConversationId).toUuid())
	{
		appendMasterMessage(computerName, boundedMessage(message.argument(Argument::Text).toString()));
	}
	else if (command == Command::StudentHelpRequest)
	{
		const auto text = boundedMessage(message.argument(Argument::Text).toString());
		if (m_masterDialog)
		{
			appendMasterMessage(computerName, tr("RICHIESTA DI AIUTO: %1").arg(text));
		}
		else
		{
			auto notification = new QMessageBox(QMessageBox::Information,
												tr("Richiesta di aiuto"),
												tr("%1 chiede aiuto: %2").arg(computerName, text));
			notification->setAttribute(Qt::WA_DeleteOnClose);
			notification->show();
			notification->raise();
		}
	}
	return true;
}


bool ClassroomChatFeaturePlugin::handleFeatureMessage(VeyonServerInterface& server,
													  const MessageContext& messageContext,
													  const FeatureMessage& message)
{
	if (message.featureUid() != m_chatFeature.uid())
	{
		return false;
	}

	const auto conversationId = message.argument(Argument::ConversationId).toUuid();
	if (conversationId.isNull())
	{
		return true;
	}

	const auto command = message.command<Command>();
	if (command == Command::CloseConversation)
	{
		if (server.featureWorkerManager().isWorkerRunning(m_chatFeature.uid()))
		{
			server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(message);
		}
		m_conversationContexts.remove(conversationId);
		return true;
	}

	if (command != Command::OpenConversation && command != Command::TeacherText)
	{
		return true;
	}

	m_conversationContexts.insert(conversationId, messageContext);
	server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(message);
	return true;
}


bool ClassroomChatFeaturePlugin::handleFeatureMessageFromWorker(VeyonServerInterface& server,
																const FeatureMessage& message)
{
	if (message.featureUid() != m_chatFeature.uid())
	{
		return false;
	}

	const auto command = message.command<Command>();
	if (command == Command::StudentHelpRequest)
	{
		FeatureMessage safeMessage(message);
		safeMessage.addArgument(Argument::Text, boundedMessage(message.argument(Argument::Text).toString()));
		bool delivered = false;
		for (auto it = m_masterContexts.begin(); it != m_masterContexts.end();)
		{
			if (it->ioDevice() == nullptr)
			{
				it = m_masterContexts.erase(it);
				continue;
			}
			delivered = server.sendFeatureMessageReply(*it, safeMessage) || delivered;
			++it;
		}

		if (delivered == false)
		{
			if (m_pendingHelpRequests.size() >= 64)
			{
				m_pendingHelpRequests.removeFirst();
			}
			m_pendingHelpRequests.append(safeMessage);
		}
		return true;
	}

	const auto conversationId = message.argument(Argument::ConversationId).toUuid();
	if (conversationId.isNull())
	{
		return true;
	}

	if (command == Command::CloseConversation)
	{
		m_conversationContexts.remove(conversationId);
		return true;
	}

	if (command == Command::StudentText)
	{
		const auto context = m_conversationContexts.value(conversationId);
		if (context.ioDevice())
		{
			FeatureMessage safeMessage(message);
			safeMessage.addArgument(Argument::Text, boundedMessage(message.argument(Argument::Text).toString()));
			return server.sendFeatureMessageReply(context, safeMessage);
		}
	}
	return true;
}


void ClassroomChatFeaturePlugin::sendAsyncFeatureMessages(VeyonServerInterface& server,
														  const MessageContext& messageContext)
{
	if (messageContext.ioDevice() == nullptr)
	{
		return;
	}

	const auto alreadyKnown = std::any_of(m_masterContexts.cbegin(), m_masterContexts.cend(),
										  [&messageContext](const MessageContext& context) {
		return context.ioDevice() == messageContext.ioDevice();
	});
	if (alreadyKnown == false)
	{
		m_masterContexts.append(messageContext);
	}

	for (const auto& pendingMessage : std::as_const(m_pendingHelpRequests))
	{
		server.sendFeatureMessageReply(messageContext, pendingMessage);
	}
	m_pendingHelpRequests.clear();
}


bool ClassroomChatFeaturePlugin::isFeatureActive(VeyonServerInterface& server, Feature::Uid featureUid) const
{
	if (featureUid != m_chatFeature.uid())
	{
		return false;
	}

	// Start a session worker as soon as a Master client synchronizes with this computer.
	// This makes the student's chat/help window available before the teacher opens a conversation.
	if (server.featureWorkerManager().isWorkerRunning(m_chatFeature.uid()) == false)
	{
		server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(
			FeatureMessage{m_chatFeature.uid(), Command::Initialize});
	}
	return server.featureWorkerManager().isWorkerRunning(m_chatFeature.uid());
}


bool ClassroomChatFeaturePlugin::handleFeatureMessage(VeyonWorkerInterface& worker,
													  const FeatureMessage& message)
{
	if (message.featureUid() != m_chatFeature.uid())
	{
		return false;
	}

	const auto command = message.command<Command>();
	if (command == Command::Initialize)
	{
		m_worker = &worker;
		showStudentDialog();
		return true;
	}

	const auto conversationId = message.argument(Argument::ConversationId).toUuid();
	if (conversationId.isNull())
	{
		return true;
	}

	switch (command)
	{
	case Command::OpenConversation:
		m_worker = &worker;
		m_studentConversationId = conversationId;
		showStudentDialog();
		appendStudentMessage(tr("Sistema"), tr("Chat collegata al docente."));
		return true;

	case Command::TeacherText:
		if (conversationId == m_studentConversationId)
		{
			appendStudentMessage(tr("Docente"), boundedMessage(message.argument(Argument::Text).toString()));
			if (m_studentDialog)
			{
				m_studentDialog->show();
				m_studentDialog->raise();
				m_studentDialog->activateWindow();
			}
		}
		return true;

	case Command::CloseConversation:
		if (conversationId == m_studentConversationId)
		{
			m_studentConversationId = QUuid{};
			appendStudentMessage(tr("Sistema"), tr("Conversazione terminata. Puoi chiedere aiuto quando vuoi."));
		}
		return true;

	default:
		return true;
	}
}
