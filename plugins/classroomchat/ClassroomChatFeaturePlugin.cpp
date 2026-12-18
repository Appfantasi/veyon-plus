// SPDX-License-Identifier: GPL-2.0-or-later

#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTextCursor>
#include <QVBoxLayout>

#include "ClassroomChatFeaturePlugin.h"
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


bool ClassroomChatFeaturePlugin::controlFeature(Feature::Uid featureUid, Operation operation,
												const QVariantMap& arguments,
												const ComputerControlInterfaceList& computerControlInterfaces)
{
	if (featureUid != m_chatFeature.uid() || operation != Operation::Start)
	{
		return false;
	}

	const auto text = boundedMessage(arguments.value(argToString(Argument::Text)).toString());
	if (text.isEmpty())
	{
		return false;
	}

	const auto conversationId = arguments.value(argToString(Argument::ConversationId)).toUuid();
	if (conversationId.isNull())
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

	m_masterConversationId = QUuid::createUuid();
	m_masterComputerInterfaces = computerControlInterfaces;

	auto dialog = new QDialog(master.mainWindow());
	dialog->setWindowTitle(tr("Veyon Plus - Classroom Chat"));
	dialog->setMinimumSize(520, 360);
	dialog->setAttribute(Qt::WA_DeleteOnClose);

	auto layout = new QVBoxLayout(dialog);
	layout->addWidget(new QLabel(tr("Conversazione con i computer selezionati"), dialog));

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
		if (m_masterConversationId.isNull() == false)
		{
			sendFeatureMessage(FeatureMessage{m_chatFeature.uid(), Command::CloseConversation}
								   .addArgument(Argument::ConversationId, m_masterConversationId),
							   m_masterComputerInterfaces);
		}
		m_masterDialog = nullptr;
		m_masterTranscript = nullptr;
		m_masterInput = nullptr;
		m_masterConversationId = {};
		m_masterComputerInterfaces.clear();
	});

	appendMasterMessage(tr("Sistema"), tr("Chat pronta."));
	sendFeatureMessage(FeatureMessage{m_chatFeature.uid(), Command::OpenConversation}
						   .addArgument(Argument::ConversationId, m_masterConversationId)
						   .addArgument(Argument::Sender, QStringLiteral("Docente")),
					   m_masterComputerInterfaces);

	dialog->show();
	input->setFocus();
	return true;
}


void ClassroomChatFeaturePlugin::sendTeacherMessage()
{
	if (m_masterInput == nullptr || m_masterConversationId.isNull())
	{
		return;
	}

	const auto text = boundedMessage(m_masterInput->text());
	if (text.isEmpty())
	{
		return;
	}

	sendFeatureMessage(FeatureMessage{m_chatFeature.uid(), Command::TeacherText}
						   .addArgument(Argument::ConversationId, m_masterConversationId)
						   .addArgument(Argument::Text, text)
						   .addArgument(Argument::Sender, QStringLiteral("Docente")),
					   m_masterComputerInterfaces);

	appendMasterMessage(tr("Docente"), text);
	m_masterInput->clear();
}


void ClassroomChatFeaturePlugin::sendStudentMessage()
{
	if (m_studentInput == nullptr || m_studentConversationId.isNull() || m_worker == nullptr)
	{
		return;
	}

	const auto text = boundedMessage(m_studentInput->text());
	if (text.isEmpty())
	{
		return;
	}

	const FeatureMessage message{m_chatFeature.uid(), Command::StudentText};
	auto reply = message;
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


bool ClassroomChatFeaturePlugin::handleFeatureMessage(ComputerControlInterface::Pointer computerControlInterface,
													   const FeatureMessage& message)
{
	if (message.featureUid() != m_chatFeature.uid())
	{
		return false;
	}

	if (message.command<Command>() == Command::StudentText &&
		message.argument(Argument::ConversationId).toUuid() == m_masterConversationId)
	{
		const auto computerName = computerControlInterface ? computerControlInterface->computerName() : tr("Studente");
		appendMasterMessage(computerName, boundedMessage(message.argument(Argument::Text).toString()));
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

	const auto conversationId = message.argument(Argument::ConversationId).toUuid();
	if (conversationId.isNull())
	{
		return true;
	}

	if (message.command<Command>() == Command::CloseConversation)
	{
		m_conversationContexts.remove(conversationId);
		return true;
	}

	if (message.command<Command>() == Command::StudentText)
	{
		const auto context = m_conversationContexts.value(conversationId);
		if (context.ioDevice())
		{
			return server.sendFeatureMessageReply(context, message);
		}
	}
	return true;
}


bool ClassroomChatFeaturePlugin::handleFeatureMessage(VeyonWorkerInterface& worker,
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

	switch (message.command<Command>())
	{
	case Command::OpenConversation:
		m_worker = &worker;
		m_studentConversationId = conversationId;
		if (m_studentDialog == nullptr)
		{
			auto dialog = new QDialog;
			dialog->setWindowTitle(tr("Veyon Plus - Chat con il docente"));
			dialog->setMinimumSize(420, 300);
			dialog->setAttribute(Qt::WA_DeleteOnClose);

			auto layout = new QVBoxLayout(dialog);
			layout->addWidget(new QLabel(tr("Chat con il docente"), dialog));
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
				m_studentConversationId = {};
			});
		}
		m_studentDialog->show();
		m_studentDialog->raise();
		m_studentDialog->activateWindow();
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
		if (conversationId == m_studentConversationId && m_studentDialog)
		{
			m_studentDialog->close();
		}
		return true;

	default:
		return true;
	}
}
