// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <utility>

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDateTime>
#include <QDate>
#include <QTimer>
#include <QCryptographicHash>
#include <QDebug>
#include <QSysInfo>
#include <QFile>
#include <QFileInfo>
#include <QFileDialog>
#include <QApplication>
#include <QAbstractItemView>
#include <QCloseEvent>

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMenu>
#include <QStyle>
#include <QSettings>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>
#include <QSet>
#include <QSignalBlocker>
#include <QSystemTrayIcon>
#include <QPushButton>
#include <QTextCursor>
#include <QToolButton>
#include <QVBoxLayout>
#include <QUrl>
#include <QStandardPaths>

#include "ClassroomChatFeaturePlugin.h"
#include "FeatureWorkerManager.h"
#include "ComputerControlInterface.h"
#include "VeyonMasterInterface.h"
#include "VeyonServerInterface.h"

namespace
{
class StudentChatDialog final : public QDialog
{
public:
	using QDialog::QDialog;

protected:
	void closeEvent(QCloseEvent* event) override
	{
		// Closing the window hides it; the worker and conversation remain active.
		hide();
		event->ignore();
	}

public:
	void reject() override
	{
		// Escape must not terminate the student's chat session either.
		hide();
	}
};

class TeacherChatDialog final : public QDialog
{
public:
	using QDialog::QDialog;

protected:
	void closeEvent(QCloseEvent* event) override
	{
		// Keep the teacher console and conversations alive; the Veyon toolbar reopens it.
		hide();
		event->ignore();
	}

public:
	void reject() override
	{
		// Escape has the same non-destructive behavior as the window close button.
		hide();
	}
};

QString studentHistorySettingsKey()
{
	// Keep local transcripts separate when multiple student PCs or Windows users
	// share the same QSettings organization/application namespace.
	const auto hostName = QSysInfo::machineHostName().trimmed().toCaseFolded();
	const auto userName = qEnvironmentVariable("USERNAME").trimmed().toCaseFolded();
	const auto identity = hostName + QLatin1Char('|') + userName;
	const auto digest = QCryptographicHash::hash(identity.toUtf8(), QCryptographicHash::Sha256).toHex();
	return QStringLiteral("classroomChat/studentHistoryByIdentity/") + QString::fromLatin1(digest);
}

QString studentHelpRequestIdsSettingsKey()
{
	return studentHistorySettingsKey() + QStringLiteral("/helpRequestIds");
}


QString formatChatHistoryEntry(const QString& timestamp, const QString& sender, const QString& text)
{
	return QStringLiteral("[%1] [%2] %3").arg(timestamp, sender, text);
}


void refreshClassroomChatRoster(QListWidget* roster,
								const QSet<QString>& disabledChats,
								const QSet<QString>& blockedWriting,
								const QSet<QString>& blockedReplies,
								const QSet<QString>& blockedTeacherMessages,
								const QSet<QString>& suspended,
								const QSet<QString>& closed)
{
	if (roster == nullptr)
	{
		return;
	}

	for (int row = 0; row < roster->count(); ++row)
	{
		auto* item = roster->item(row);
		if (item == nullptr)
		{
			continue;
		}
		const auto computerName = item->data(Qt::UserRole).toString();
		QStringList statuses;
		if (disabledChats.contains(computerName))
		{
			statuses.append(QCoreApplication::translate("ClassroomChatFeaturePlugin", "CHAT DISABILITATA"));
		}
		if (blockedWriting.contains(computerName))
		{
			statuses.append(QCoreApplication::translate("ClassroomChatFeaturePlugin", "SCRITTURA BLOCCATA"));
		}
		if (blockedReplies.contains(computerName))
		{
			statuses.append(QCoreApplication::translate("ClassroomChatFeaturePlugin", "RISPOSTE BLOCCATE"));
		}
		if (blockedTeacherMessages.contains(computerName))
		{
			statuses.append(QCoreApplication::translate("ClassroomChatFeaturePlugin", "RICEZIONE DOCENTE BLOCCATA"));
		}
		if (suspended.contains(computerName))
		{
			statuses.append(QCoreApplication::translate("ClassroomChatFeaturePlugin", "SOSPESA"));
		}
		if (closed.contains(computerName))
		{
			statuses.append(QCoreApplication::translate("ClassroomChatFeaturePlugin", "CHIUSA"));
		}
		if (statuses.isEmpty())
		{
			statuses.append(QCoreApplication::translate("ClassroomChatFeaturePlugin", "ATTIVA"));
		}
		item->setText(QStringLiteral("%1 — %2").arg(computerName, statuses.join(QStringLiteral(" · "))));
	}
}



QString boundedMessage(const QString& text)
{
	return text.left(2000).trimmed();
}

bool isValidMessage(const QString& text)
{
	const auto normalizedText = text.trimmed();
	return normalizedText.isEmpty() == false && normalizedText.size() <= 2000;
}


bool persistServerHelpQueue(const QList<FeatureMessage>& pendingRequests,
							const QSet<QUuid>& activeRequestIds,
							const QMap<QUuid, QString>& requestStatuses)
{
	QVariantList savedQueue;
	for (const auto& pending : pendingRequests)
	{
		QVariantMap request;
		request.insert(QStringLiteral("id"), pending.argument(ClassroomChatFeaturePlugin::Argument::RequestId).toUuid().toString(QUuid::WithoutBraces));
		request.insert(QStringLiteral("text"), pending.argument(ClassroomChatFeaturePlugin::Argument::Text).toString());
		savedQueue.append(request);
	}
	QStringList savedIds;
	for (const auto& requestId : activeRequestIds)
	{
		if (requestId.isNull() == false)
		{
			savedIds.append(requestId.toString(QUuid::WithoutBraces));
		}
	}
	QSettings settings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-ClassroomChat"));
	QVariantMap savedStatuses;
	for (auto it = requestStatuses.cbegin(); it != requestStatuses.cend(); ++it)
	{
		if (it.key().isNull() == false && activeRequestIds.contains(it.key()))
		{
			savedStatuses.insert(it.key().toString(QUuid::WithoutBraces), it.value());
		}
	}
	settings.setValue(QStringLiteral("classroomChat/serverPendingHelpQueue"), savedQueue);
	settings.setValue(QStringLiteral("classroomChat/serverActiveHelpRequestIds"), savedIds);
	settings.setValue(QStringLiteral("classroomChat/serverHelpRequestStatuses"), savedStatuses);
	settings.sync();
	if (settings.status() != QSettings::NoError)
	{
		qWarning() << "Classroom Chat: unable to persist server help requests.";
		return false;
	}
	return true;
}
}


ClassroomChatFeaturePlugin::ClassroomChatFeaturePlugin(QObject* parent) :
	QObject(parent),
	m_chatFeature(QStringLiteral("ClassroomChat"),
				  Feature::Flag::Action | Feature::Flag::AllComponents,
				  Feature::Uid("decbf2f1-5b13-4f4a-9c2c-cd3f0b5d17e1"),
				  Feature::Uid(),
				  tr("Classroom Chat"), {},
				  tr("Open a private chat with the selected student computers."),
				  QStringLiteral(":/classroomchat/ClassroomChatLogo.png")),
	m_disableClassChatFeature(QStringLiteral("ClassroomChatDisableAll"),
							 Feature::Flag::Action | Feature::Flag::Master,
							 Feature::Uid("7e5d1f6c-bd5a-4b6c-8e51-a7de3c0e1201"),
							 m_chatFeature.uid(),
							 tr("Disattiva Classroom Chat per tutti"), {},
							 tr("Blocca Classroom Chat su tutti i PC studenti."),
							 QStringLiteral(":/classroomchat/ClassroomChatLogo.png")),
	m_enableClassChatFeature(QStringLiteral("ClassroomChatEnableAll"),
							 Feature::Flag::Action | Feature::Flag::Master,
							 Feature::Uid("7e5d1f6c-bd5a-4b6c-8e51-a7de3c0e1202"),
							 m_chatFeature.uid(),
							 tr("Riattiva Classroom Chat per tutti"), {},
							 tr("Riattiva Classroom Chat su tutti i PC studenti."),
							 QStringLiteral(":/classroomchat/ClassroomChatLogo.png")),
	m_features({m_chatFeature, m_disableClassChatFeature, m_enableClassChatFeature})
{
	// Keep a bounded local transcript across Veyon restarts. Master and student
	// histories use separate settings keys and remain local to the Windows user.
	QSettings settings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-ClassroomChat"));
	const auto savedStudentHelpRequestIds = settings.value(studentHelpRequestIdsSettingsKey()).toStringList();
	for (const auto& requestIdText : savedStudentHelpRequestIds)
	{
		const auto requestId = QUuid(requestIdText);
		if (requestId.isNull() == false)
		{
			m_studentHelpRequestIds.insert(requestId);
		}
	}
	const auto savedHistories = settings.value(QStringLiteral("classroomChat/masterHistory")).toMap();
	for (auto it = savedHistories.cbegin(); it != savedHistories.cend(); ++it)
	{
		auto history = it.value().toStringList();
		history.erase(std::remove_if(history.begin(), history.end(), [](const QString& line) {
			return line.contains(QStringLiteral("RICHIESTA DI AIUTO"), Qt::CaseInsensitive);
		}), history.end());
		while (history.size() > 500)
		{
			history.removeFirst();
		}
		m_masterStudentTranscripts.insert(it.key(), history);
	}

	// Restore the teacher's help-request queue and its administrative statuses.
	m_serverChatGloballyDisabled = settings.value(QStringLiteral("classroomChat/serverGlobalDisabled"), false).toBool();
	m_serverStudentChatDisabled = false;
	settings.remove(QStringLiteral("classroomChat/serverStudentChatDisabled"));
	m_serverStudentWritingBlocked = false;
	settings.remove(QStringLiteral("classroomChat/serverStudentWritingBlocked"));
	m_serverStudentRepliesBlocked = false;
	settings.remove(QStringLiteral("classroomChat/serverStudentRepliesBlocked"));
	m_serverTeacherMessagesBlocked = false;
	settings.remove(QStringLiteral("classroomChat/serverTeacherMessagesBlocked"));
	const auto savedHelpRequests = settings.value(QStringLiteral("classroomChat/masterHelpRequests")).toMap();
	for (auto it = savedHelpRequests.cbegin(); it != savedHelpRequests.cend(); ++it)
	{
		const auto request = it.value().toMap();
		const auto requestId = QUuid(it.key());
		const auto computerName = request.value(QStringLiteral("computer")).toString();
		const auto requestText = request.value(QStringLiteral("text")).toString();
		const auto status = request.value(QStringLiteral("status"), QStringLiteral("IN ATTESA")).toString();
		if (requestId.isNull() || computerName.isEmpty() || requestText.isEmpty())
		{
			continue;
		}
		m_masterHelpRequestDetails.insert(requestId, qMakePair(computerName, requestText));
		m_masterHelpRequestStatuses.insert(requestId, status);
	}
	while (m_masterHelpRequestDetails.size() > MaximumPendingHelpRequests)
	{
		const auto oldestId = m_masterHelpRequestDetails.firstKey();
		m_masterHelpRequestDetails.remove(oldestId);
		m_masterHelpRequestStatuses.remove(oldestId);
	}

	// Restore server-side help requests that had not yet reached a Master connection.
	const auto savedServerQueue = settings.value(QStringLiteral("classroomChat/serverPendingHelpQueue")).toList();
	for (const auto& value : savedServerQueue)
	{
		const auto request = value.toMap();
		const auto requestId = QUuid(request.value(QStringLiteral("id")).toString());
		const auto requestText = request.value(QStringLiteral("text")).toString();
		if (requestId.isNull() || requestText.isEmpty() ||
			m_pendingHelpRequestIds.contains(requestId) ||
			m_pendingHelpRequests.size() >= MaximumPendingHelpRequests)
		{
			continue;
		}
		m_pendingHelpRequestIds.insert(requestId);
		m_pendingHelpRequests.append(FeatureMessage{m_chatFeature.uid(), Command::StudentHelpRequest}
			.addArgument(Argument::RequestId, requestId)
			.addArgument(Argument::Text, boundedMessage(requestText))
			.addArgument(Argument::Sender, QStringLiteral("Studente")));
	}
	const auto savedActiveRequestIds = settings.value(QStringLiteral("classroomChat/serverActiveHelpRequestIds")).toStringList();
	for (const auto& requestIdText : savedActiveRequestIds)
	{
		const auto requestId = QUuid(requestIdText);
		if (requestId.isNull() == false)
		{
			m_pendingHelpRequestIds.insert(requestId);
		}
	}
	while (m_pendingHelpRequestIds.size() > MaximumPendingHelpRequests)
	{
		m_pendingHelpRequestIds.erase(m_pendingHelpRequestIds.begin());
	}
	const auto savedServerStatuses = settings.value(QStringLiteral("classroomChat/serverHelpRequestStatuses")).toMap();
	static const QSet<QString> allowedHelpStatuses{
		QStringLiteral("IN ATTESA"), QStringLiteral("PRESA IN CARICO"), QStringLiteral("RISOLTA")
	};
	for (auto it = savedServerStatuses.cbegin(); it != savedServerStatuses.cend(); ++it)
	{
		const auto requestId = QUuid(it.key());
		const auto status = it.value().toString();
		if (requestId.isNull() == false && m_pendingHelpRequestIds.contains(requestId) &&
			allowedHelpStatuses.contains(status))
		{
			m_serverHelpRequestStatuses.insert(requestId, status);
		}
	}
	m_masterHelpRequestDetails.clear();
	m_masterHelpRequestStatuses.clear();
	m_pendingHelpRequests.clear();
	m_pendingHelpRequestIds.clear();
	m_serverHelpRequestStatuses.clear();
	m_studentHelpRequestIds.clear();
	settings.remove(QStringLiteral("classroomChat/masterHelpRequests"));
	settings.remove(QStringLiteral("classroomChat/serverPendingHelpQueue"));
	settings.remove(QStringLiteral("classroomChat/serverActiveHelpRequestIds"));
	settings.remove(QStringLiteral("classroomChat/serverHelpRequestStatuses"));
	settings.remove(studentHelpRequestIdsSettingsKey());
	settings.sync();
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
	Q_UNUSED(featureUid)
	Q_UNUSED(operation)
	Q_UNUSED(arguments)
	Q_UNUSED(computerControlInterfaces)

	// Classroom Chat conversations are bound to a specific authenticated VNC connection.
	// Never use the generic control path, which could broadcast one conversation ID to several PCs.
	return false;
}


void ClassroomChatFeaturePlugin::sendGlobalClassChatStateToComputer(ComputerControlInterface* computerInterface,
															 const QString& status)
{
	if (computerInterface == nullptr || computerInterface->state() != ComputerControlInterface::State::Connected)
	{
		return;
	}

	const auto command = m_masterChatGloballyDisabled ? Command::DisableClassChat : Command::EnableClassChat;
	computerInterface->sendFeatureMessage(FeatureMessage{m_chatFeature.uid(), command}
		.addArgument(Argument::Status, status));
}


void ClassroomChatFeaturePlugin::observeMasterComputerInterface(ComputerControlInterface* computerInterface)
{
	if (computerInterface == nullptr || m_observedMasterComputerInterfaces.contains(computerInterface))
	{
		return;
	}

	m_observedMasterComputerInterfaces.insert(computerInterface);
	connect(computerInterface, &ComputerControlInterface::stateChanged, this, [this, computerInterface]() {
		if (computerInterface->state() == ComputerControlInterface::State::Connected)
		{
			// Synchronize a PC that was offline during the class-wide policy change.
			sendGlobalClassChatStateToComputer(computerInterface, QStringLiteral("REQUEST"));
		}
	});
	connect(computerInterface, &QObject::destroyed, this, [this, computerInterface]() {
		m_observedMasterComputerInterfaces.remove(computerInterface);
	});
}


bool ClassroomChatFeaturePlugin::setMasterGlobalChatDisabled(bool disabled)
{
	QSettings settings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-ClassroomChat"));
	const auto previousState = settings.value(QStringLiteral("classroomChat/masterGlobalDisabled"), m_masterChatGloballyDisabled).toBool();
	settings.setValue(QStringLiteral("classroomChat/masterGlobalDisabled"), disabled);
	settings.sync();
	if (settings.status() != QSettings::NoError)
	{
		settings.setValue(QStringLiteral("classroomChat/masterGlobalDisabled"), previousState);
		settings.sync();
		m_masterChatGloballyDisabled = previousState;
		QMessageBox::warning(m_masterDialog, tr("Classroom Chat"),
			tr("Impossibile salvare lo stato generale. Nessun comando è stato inviato agli studenti."));
		return false;
	}

	m_masterChatGloballyDisabled = disabled;
	int connectedComputers = 0;
	int offlineComputers = 0;
	for (const auto& controlInterface : std::as_const(m_masterAllComputerInterfaces))
	{
		if (controlInterface == nullptr)
		{
			continue;
		}
		observeMasterComputerInterface(controlInterface.data());
		if (controlInterface->state() == ComputerControlInterface::State::Connected)
		{
			const auto command = disabled ? Command::DisableClassChat : Command::EnableClassChat;
			controlInterface->sendFeatureMessage(FeatureMessage{m_chatFeature.uid(), command}
				.addArgument(Argument::Status, QStringLiteral("REQUEST")));
			++connectedComputers;
		}
		else
		{
			++offlineComputers;
		}
	}

	if (m_masterDisableClassChatButton)
	{
		m_masterDisableClassChatButton->setEnabled(disabled == false);
	}
	if (m_masterEnableClassChatButton)
	{
		m_masterEnableClassChatButton->setEnabled(disabled);
	}

	const auto action = disabled ? tr("disattivazione") : tr("riattivazione");
	appendMasterMessage(QStringLiteral("Classe"), tr("Amministrazione"),
		tr("%1 generale di Classroom Chat: richiesta inviata a %2 PC; %3 PC non collegati verranno sincronizzati alla prossima connessione.")
			.arg(action).arg(connectedComputers).arg(offlineComputers));
	return true;
}


bool ClassroomChatFeaturePlugin::startFeature(VeyonMasterInterface& master, const Feature& feature,
											  const ComputerControlInterfaceList& computerControlInterfaces)
{
	if (feature.uid() != m_chatFeature.uid() &&
		feature.uid() != m_disableClassChatFeature.uid() &&
		feature.uid() != m_enableClassChatFeature.uid())
	{
		return false;
	}

	m_masterAllComputerInterfaces = master.allComputerControlInterfaces();
	m_masterAllComputerInterfaces.removeLocalHostInterfaces();
	QSettings masterSettings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-ClassroomChat"));
	m_masterChatGloballyDisabled = masterSettings.value(QStringLiteral("classroomChat/masterGlobalDisabled"), false).toBool();
	for (const auto& controlInterface : std::as_const(m_masterAllComputerInterfaces))
	{
		if (controlInterface)
		{
			observeMasterComputerInterface(controlInterface.data());
		}
	}

	if (feature.uid() == m_disableClassChatFeature.uid())
	{
		if (QMessageBox::question(master.mainWindow(), tr("Disattiva Classroom Chat per tutti"),
			tr("Impedire a tutti gli studenti di usare Classroom Chat?"),
			QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
		{
			setMasterGlobalChatDisabled(true);
		}
		return true;
	}
	if (feature.uid() == m_enableClassChatFeature.uid())
	{
		setMasterGlobalChatDisabled(false);
		return true;
	}
	if (feature.uid() != m_chatFeature.uid())
	{
		return false;
	}

	m_masterComputerInterfaces = computerControlInterfaces;
	for (const auto& controlInterface : std::as_const(m_masterAllComputerInterfaces))
	{
		if (controlInterface)
		{
			sendGlobalClassChatStateToComputer(controlInterface.data(), QStringLiteral("REQUEST"));
		}
	}

	if (m_masterDialog)
	{
		m_masterDialog->showNormal();
		m_masterDialog->raise();
		m_masterDialog->activateWindow();
		return true;
	}

	m_masterConversationIds.clear();
	m_masterSuspendedComputers.clear();
	m_masterClosedComputers.clear();
	m_masterStudentChatDisabled.clear();
	m_masterStudentWritingBlocked.clear();
	m_masterStudentRepliesBlocked.clear();
	m_masterTeacherMessagesBlocked.clear();
	masterSettings.remove(QStringLiteral("classroomChat/masterStudentChatDisabled"));
	masterSettings.remove(QStringLiteral("classroomChat/masterStudentWritingBlocked"));
	masterSettings.remove(QStringLiteral("classroomChat/masterStudentRepliesBlocked"));
	masterSettings.remove(QStringLiteral("classroomChat/masterTeacherMessagesBlocked"));
	m_masterSuspendedComputers.clear();
	m_masterClosedComputers.clear();
	masterSettings.remove(QStringLiteral("classroomChat/masterSuspendedComputers"));
	masterSettings.remove(QStringLiteral("classroomChat/masterClosedComputers"));
	masterSettings.sync();
	auto dialog = new TeacherChatDialog(master.mainWindow());
	dialog->setWindowTitle(tr("Veyon Plus - Classroom Chat"));
	dialog->setMinimumSize(520, 360);
	dialog->setWindowFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowSystemMenuHint |
						   Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);

	auto layout = new QVBoxLayout(dialog);

	// Keep the dialog header crisp and lightweight; the logo remains in the Veyon toolbar.
	auto titleLabel = new QLabel(tr("Classroom Chat"), dialog);
	auto titleFont = titleLabel->font();
	titleFont.setBold(true);
	titleFont.setPointSize(titleFont.pointSize() + 2);
	titleLabel->setFont(titleFont);
	titleLabel->setAlignment(Qt::AlignCenter);
	layout->addWidget(titleLabel);

	layout->addWidget(new QLabel(tr("Seleziona lo studente per aprire una chat privata"), dialog));
	auto studentSelector = new QComboBox(dialog);
	layout->addWidget(studentSelector);
	m_masterStudentSelector = studentSelector;
	layout->addWidget(new QLabel(tr("Stato dei computer — seleziona uno o più PC per le azioni di gruppo"), dialog));
	auto roster = new QListWidget(dialog);
	roster->setSelectionMode(QAbstractItemView::ExtendedSelection);
	roster->setMinimumHeight(110);
	layout->addWidget(roster);
	m_masterRoster = roster;

	// Keep advanced classroom controls out of the way during normal chat use,
	// but expose them through a clearly labelled, expandable administration panel.
	auto administrationToggle = new QToolButton(dialog);
	administrationToggle->setText(tr("Gestione studenti"));
	administrationToggle->setCheckable(true);
	administrationToggle->setChecked(false);
	administrationToggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	administrationToggle->setArrowType(Qt::RightArrow);
	layout->addWidget(administrationToggle);
	auto administrationPanel = new QWidget(dialog);
	auto administrationLayout = new QVBoxLayout(administrationPanel);
	administrationLayout->setContentsMargins(0, 0, 0, 0);

	auto rosterControls = new QHBoxLayout;
	auto pauseSelectedButton = new QPushButton(tr("Sospendi selezionati"), dialog);
	auto resumeSelectedButton = new QPushButton(tr("Riprendi selezionati"), dialog);
	auto disableStudentChatButton = new QPushButton(tr("Disabilita chat selezionati"), dialog);
	auto enableStudentChatButton = new QPushButton(tr("Riabilita chat selezionati"), dialog);
	auto blockStudentWritingButton = new QPushButton(tr("Blocca scrittura selezionati"), dialog);
	auto unblockStudentWritingButton = new QPushButton(tr("Sblocca scrittura selezionati"), dialog);
	auto blockStudentRepliesButton = new QPushButton(tr("Blocca risposte selezionati"), dialog);
	auto unblockStudentRepliesButton = new QPushButton(tr("Consenti risposte selezionati"), dialog);
	auto blockTeacherMessagesButton = new QPushButton(tr("Blocca ricezione docente"), dialog);
	auto unblockTeacherMessagesButton = new QPushButton(tr("Consenti ricezione docente"), dialog);
	auto resetStudentPermissionsButton = new QPushButton(tr("Ripristina autorizzazioni selezionati"), dialog);
	auto closeSelectedButton = new QPushButton(tr("Chiudi selezionati"), dialog);
	auto reopenSelectedButton = new QPushButton(tr("Riapri selezionati"), dialog);
	rosterControls->addWidget(pauseSelectedButton);
	rosterControls->addWidget(resumeSelectedButton);
	rosterControls->addWidget(closeSelectedButton);
	rosterControls->addWidget(reopenSelectedButton);
	administrationLayout->addLayout(rosterControls);

	auto studentAdminControls = new QHBoxLayout;
	studentAdminControls->addWidget(disableStudentChatButton);
	studentAdminControls->addWidget(enableStudentChatButton);
	studentAdminControls->addWidget(blockStudentWritingButton);
	studentAdminControls->addWidget(unblockStudentWritingButton);
	auto studentReplyControls = new QHBoxLayout;
	studentReplyControls->addWidget(blockStudentRepliesButton);
	studentReplyControls->addWidget(unblockStudentRepliesButton);
	studentReplyControls->addWidget(blockTeacherMessagesButton);
	studentReplyControls->addWidget(unblockTeacherMessagesButton);
	studentReplyControls->addWidget(resetStudentPermissionsButton);
	administrationLayout->addWidget(new QLabel(tr("Abilitazioni e autorizzazioni"), administrationPanel));
	administrationLayout->addLayout(studentAdminControls);
	administrationLayout->addLayout(studentReplyControls);

	auto groupControls = new QHBoxLayout;
	auto groupSelector = new QComboBox(dialog);
	groupSelector->addItem(tr("Gruppi salvati"), QString());
	auto saveGroupButton = new QPushButton(tr("Salva selezione come gruppo"), dialog);
	auto updateGroupButton = new QPushButton(tr("Aggiorna gruppo selezionato"), dialog);
	auto renameGroupButton = new QPushButton(tr("Rinomina gruppo"), dialog);
	auto deleteGroupButton = new QPushButton(tr("Elimina gruppo"), dialog);
	groupControls->addWidget(groupSelector, 1);
	groupControls->addWidget(saveGroupButton);
	groupControls->addWidget(updateGroupButton);
	groupControls->addWidget(renameGroupButton);
	groupControls->addWidget(deleteGroupButton);
	administrationLayout->addWidget(new QLabel(tr("Gruppi di studenti"), administrationPanel));
	administrationLayout->addLayout(groupControls);
	auto groupTransferControls = new QHBoxLayout;
	auto exportGroupsButton = new QPushButton(tr("Esporta gruppi"), dialog);
	auto importGroupsButton = new QPushButton(tr("Importa gruppi"), dialog);
	groupTransferControls->addWidget(exportGroupsButton);
	groupTransferControls->addWidget(importGroupsButton);
	groupTransferControls->addStretch(1);
	administrationLayout->addLayout(groupTransferControls);

	auto globalChatControls = new QHBoxLayout;
	auto disableClassChatButton = new QPushButton(tr("Disattiva chat per la classe"), dialog);
	auto enableClassChatButton = new QPushButton(tr("Riattiva chat per la classe"), dialog);
	globalChatControls->addWidget(disableClassChatButton);
	globalChatControls->addWidget(enableClassChatButton);
	globalChatControls->addStretch(1);
	administrationLayout->addWidget(new QLabel(tr("Controllo generale della classe"), administrationPanel));
	administrationLayout->addLayout(globalChatControls);
	administrationPanel->setVisible(false);
	layout->addWidget(administrationPanel);
	connect(administrationToggle, &QToolButton::toggled, this,
			[administrationPanel, administrationToggle](bool expanded) {
				administrationPanel->setVisible(expanded);
				administrationToggle->setArrowType(expanded ? Qt::DownArrow : Qt::RightArrow);
			});

	auto historyFilterLayout = new QHBoxLayout;
	auto historySearch = new QLineEdit(dialog);
	historySearch->setPlaceholderText(tr("Cerca nella cronologia per testo o studente..."));
	historySearch->setClearButtonEnabled(true);
	auto historyDate = new QLineEdit(dialog);
	historyDate->setMaximumWidth(130);
	historyDate->setPlaceholderText(tr("Data AAAA-MM-GG"));
	historyDate->setClearButtonEnabled(true);
	auto clearHistoryFiltersButton = new QPushButton(tr("Azzera filtri"), dialog);
	historyFilterLayout->addWidget(historySearch, 1);
	historyFilterLayout->addWidget(historyDate);
	historyFilterLayout->addWidget(clearHistoryFiltersButton);
	layout->addLayout(historyFilterLayout);

	auto transcriptControls = new QHBoxLayout;
	auto clearTranscriptButton = new QPushButton(tr("Pulisci finestra"), dialog);
	// This is a one-shot command, never a persistent/toggle state.
	clearTranscriptButton->setCheckable(false);
	clearTranscriptButton->setAutoDefault(false);
	clearTranscriptButton->setDefault(false);
	clearTranscriptButton->setToolTip(tr("Nasconde i messaggi visualizzati senza eliminare la cronologia salvata."));
	auto showHistoryButton = new QPushButton(tr("Cronologia per questa chat"), dialog);
	showHistoryButton->setToolTip(tr("Mostra di nuovo tutta la cronologia salvata dello studente selezionato."));
	transcriptControls->addWidget(clearTranscriptButton);
	transcriptControls->addWidget(showHistoryButton);
	transcriptControls->addStretch(1);
	layout->addLayout(transcriptControls);

	auto conversationLayout = new QHBoxLayout;
	auto transcript = new QTextEdit(dialog);
	transcript->setReadOnly(true);
	conversationLayout->addWidget(transcript, 1);

	auto helpLayout = new QVBoxLayout;
	auto helpTitle = new QLabel(tr("Richieste di aiuto"), dialog);
	helpLayout->addWidget(helpTitle);
	auto helpQueue = new QListWidget(dialog);
	helpQueue->setMinimumWidth(190);
	helpLayout->addWidget(helpQueue, 1);
	helpLayout->addWidget(new QLabel(tr("Trasferimenti file"), dialog));
	auto attachmentMonitor = new QListWidget(dialog);
	attachmentMonitor->setMinimumWidth(210);
	attachmentMonitor->setMinimumHeight(100);
	helpLayout->addWidget(attachmentMonitor, 1);
	auto takeHelpButton = new QPushButton(tr("Prendi in carico"), dialog);
	auto resolveHelpButton = new QPushButton(tr("Segna risolta"), dialog);
	auto reopenHelpButton = new QPushButton(tr("Rimetti in attesa"), dialog);
	auto removeHelpButton = new QPushButton(tr("Rimuovi richiesta"), dialog);
	helpLayout->addWidget(takeHelpButton);
	helpLayout->addWidget(resolveHelpButton);
	helpLayout->addWidget(reopenHelpButton);
	helpLayout->addWidget(removeHelpButton);
	helpTitle->hide(); helpQueue->hide();
	takeHelpButton->hide(); resolveHelpButton->hide();
	reopenHelpButton->hide(); removeHelpButton->hide();
	conversationLayout->addLayout(helpLayout);
	layout->addLayout(conversationLayout, 1);

	auto inputLayout = new QHBoxLayout;
	auto input = new QLineEdit(dialog);
	input->setMaxLength(MaximumMessageLength);
	input->setPlaceholderText(tr("Scrivi un messaggio..."));
	auto sendButton = new QPushButton(tr("Invia"), dialog);
	auto attachmentButton = new QPushButton(tr("Allega"), dialog);
	attachmentButton->setToolTip(tr("Invia un file al PC studente o ai PC selezionati"));
	auto openAttachmentFolderButton = new QPushButton(tr("Apri cartella file"), dialog);
	openAttachmentFolderButton->setIcon(QApplication::style()->standardIcon(QStyle::SP_DirOpenIcon));
	openAttachmentFolderButton->setEnabled(true);
	inputLayout->addWidget(input, 1);
	inputLayout->addWidget(attachmentButton);
	inputLayout->addWidget(openAttachmentFolderButton);
	inputLayout->addWidget(sendButton);
	layout->addLayout(inputLayout);

	auto conversationControls = new QHBoxLayout;
	auto pauseButton = new QPushButton(tr("Sospendi chat"), dialog);
	auto resumeButton = new QPushButton(tr("Riprendi chat"), dialog);
	auto closeButton = new QPushButton(tr("Chiudi chat"), dialog);
	auto reopenButton = new QPushButton(tr("Riapri chat"), dialog);
	conversationControls->addWidget(pauseButton);
	conversationControls->addWidget(resumeButton);
	conversationControls->addWidget(closeButton);
	conversationControls->addWidget(reopenButton);
	auto exportButton = new QPushButton(tr("Esporta conversazione"), dialog);
	conversationControls->addWidget(exportButton);
	auto exportArchiveButton = new QPushButton(tr("Esporta archivio completo"), dialog);
	conversationControls->addWidget(exportArchiveButton);
	conversationControls->addStretch(1);
	administrationLayout->addWidget(new QLabel(tr("Gestione conversazione selezionata"), administrationPanel));
	administrationLayout->addLayout(conversationControls);

	m_masterDialog = dialog;
	m_masterTranscript = transcript;
	m_masterHistorySearch = historySearch;
	m_masterHistoryDate = historyDate;
	m_masterClearTranscriptButton = clearTranscriptButton;
	m_masterShowHistoryButton = showHistoryButton;
	m_masterHelpQueue = helpQueue;
	m_masterAttachmentMonitor = attachmentMonitor;
	m_masterInput = input;
	m_masterSendButton = sendButton;
	m_masterOpenAttachmentFolderButton = openAttachmentFolderButton;
	m_masterPauseButton = pauseButton;
	m_masterResumeButton = resumeButton;
	m_masterCloseButton = closeButton;
	m_masterReopenButton = reopenButton;
	m_masterExportButton = exportButton;
	m_masterDisableClassChatButton = disableClassChatButton;
	m_masterEnableClassChatButton = enableClassChatButton;
	m_masterEnableClassChatButton->setEnabled(m_masterChatGloballyDisabled);
	m_masterDisableClassChatButton->setEnabled(m_masterChatGloballyDisabled == false);
	auto attachmentMonitorTimer = new QTimer(this);
	connect(attachmentMonitorTimer, &QTimer::timeout, this, &ClassroomChatFeaturePlugin::refreshAttachmentMonitor);
	attachmentMonitorTimer->start(1000);
	m_masterAttachmentMonitorTimer = attachmentMonitorTimer;
	refreshAttachmentMonitor();

	connect(disableClassChatButton, &QPushButton::clicked, this, [this]() {
		if (QMessageBox::question(m_masterDialog, tr("Disattiva chat per la classe"),
			tr("Impedire agli studenti di inviare messaggi e richieste di aiuto?"),
			QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
		setMasterGlobalChatDisabled(true);
	});
	const auto persistStudentAdministration = [this]() {
		QSettings settings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-ClassroomChat"));
		settings.setValue(QStringLiteral("classroomChat/masterStudentChatDisabled"), QStringList(m_masterStudentChatDisabled.begin(), m_masterStudentChatDisabled.end()));
		settings.setValue(QStringLiteral("classroomChat/masterStudentWritingBlocked"), QStringList(m_masterStudentWritingBlocked.begin(), m_masterStudentWritingBlocked.end()));
		settings.setValue(QStringLiteral("classroomChat/masterStudentRepliesBlocked"), QStringList(m_masterStudentRepliesBlocked.begin(), m_masterStudentRepliesBlocked.end()));
		settings.setValue(QStringLiteral("classroomChat/masterTeacherMessagesBlocked"), QStringList(m_masterTeacherMessagesBlocked.begin(), m_masterTeacherMessagesBlocked.end()));
		settings.sync();
		return settings.status() == QSettings::NoError;
	};
	const auto applyStudentAdministration = [this, roster, persistStudentAdministration](Command command) {
		const auto selectedItems = roster->selectedItems();
		if (selectedItems.isEmpty()) {
			QMessageBox::information(m_masterDialog, tr("Gestione studenti"),
				tr("Seleziona uno o più studenti per modificare le autorizzazioni."));
			return;
		}
		const auto previousDisabledStudents = m_masterStudentChatDisabled;
		const auto previousBlockedStudents = m_masterStudentWritingBlocked;
		const auto previousBlockedReplyStudents = m_masterStudentRepliesBlocked;
		const auto previousBlockedTeacherMessageStudents = m_masterTeacherMessagesBlocked;
		const bool disablingChat = command == Command::DisableStudentChat;
		const bool enablingChat = command == Command::EnableStudentChat;
		const bool blockingWriting = command == Command::BlockStudentWriting;
		const bool blockingReplies = command == Command::BlockStudentReplies;
		const bool blockingTeacherMessages = command == Command::BlockTeacherMessages;
		QStringList affectedComputers;
		for (auto* item : selectedItems)
		{
			const auto computerName = item ? item->data(Qt::UserRole).toString() : QString();
			if (computerName.isEmpty() || affectedComputers.contains(computerName)) continue;
			affectedComputers.append(computerName);
			if (disablingChat) m_masterStudentChatDisabled.insert(computerName);
			if (enablingChat) m_masterStudentChatDisabled.remove(computerName);
			if (blockingWriting) m_masterStudentWritingBlocked.insert(computerName);
			if (command == Command::UnblockStudentWriting) m_masterStudentWritingBlocked.remove(computerName);
			if (blockingReplies) m_masterStudentRepliesBlocked.insert(computerName);
			if (command == Command::UnblockStudentReplies) m_masterStudentRepliesBlocked.remove(computerName);
			if (blockingTeacherMessages) m_masterTeacherMessagesBlocked.insert(computerName);
			if (command == Command::UnblockTeacherMessages) m_masterTeacherMessagesBlocked.remove(computerName);
		}
		if (affectedComputers.isEmpty()) return;
		if (persistStudentAdministration() == false)
		{
			m_masterStudentChatDisabled = previousDisabledStudents;
			m_masterStudentWritingBlocked = previousBlockedStudents;
			m_masterStudentRepliesBlocked = previousBlockedReplyStudents;
			m_masterTeacherMessagesBlocked = previousBlockedTeacherMessageStudents;
			QMessageBox::warning(m_masterDialog, tr("Gestione studenti"),
				tr("Impossibile salvare le autorizzazioni. Nessun comando è stato inviato."));
			return;
		}
		for (const auto& computerName : affectedComputers)
		{
			for (const auto& controlInterface : std::as_const(m_masterComputerInterfaces))
			{
				if (controlInterface && controlInterface->computerName() == computerName)
				{
					controlInterface->sendFeatureMessage(FeatureMessage{m_chatFeature.uid(), command}
					.addArgument(Argument::Status, QStringLiteral("REQUEST")));
					break;
				}
			}
		}
		for (auto* item : selectedItems)
		{
			if (item == nullptr) continue;
			const auto computerName = item->data(Qt::UserRole).toString();
			QStringList statuses;
			if (m_masterStudentChatDisabled.contains(computerName)) statuses.append(tr("CHAT DISABILITATA"));
			if (m_masterStudentWritingBlocked.contains(computerName)) statuses.append(tr("SCRITTURA BLOCCATA"));
			if (m_masterStudentRepliesBlocked.contains(computerName)) statuses.append(tr("RISPOSTE BLOCCATE"));
			if (m_masterTeacherMessagesBlocked.contains(computerName)) statuses.append(tr("RICEZIONE DOCENTE BLOCCATA"));
			if (m_masterSuspendedComputers.contains(computerName)) statuses.append(tr("SOSPESA"));
			if (m_masterClosedComputers.contains(computerName)) statuses.append(tr("CHIUSA"));
			if (statuses.isEmpty()) statuses.append(tr("ATTIVA"));
			item->setText(QStringLiteral("%1 — %2").arg(computerName, statuses.join(QStringLiteral(" · "))));
		}
		refreshMasterTranscript();
	};
	connect(disableStudentChatButton, &QPushButton::clicked, this, [applyStudentAdministration]() { applyStudentAdministration(Command::DisableStudentChat); });
	connect(enableStudentChatButton, &QPushButton::clicked, this, [applyStudentAdministration]() { applyStudentAdministration(Command::EnableStudentChat); });
	connect(blockStudentWritingButton, &QPushButton::clicked, this, [applyStudentAdministration]() { applyStudentAdministration(Command::BlockStudentWriting); });
	connect(unblockStudentWritingButton, &QPushButton::clicked, this, [applyStudentAdministration]() { applyStudentAdministration(Command::UnblockStudentWriting); });
	connect(blockStudentRepliesButton, &QPushButton::clicked, this, [applyStudentAdministration]() { applyStudentAdministration(Command::BlockStudentReplies); });
	connect(unblockStudentRepliesButton, &QPushButton::clicked, this, [applyStudentAdministration]() { applyStudentAdministration(Command::UnblockStudentReplies); });
	connect(blockTeacherMessagesButton, &QPushButton::clicked, this, [applyStudentAdministration]() { applyStudentAdministration(Command::BlockTeacherMessages); });
	connect(unblockTeacherMessagesButton, &QPushButton::clicked, this, [applyStudentAdministration]() { applyStudentAdministration(Command::UnblockTeacherMessages); });
	connect(resetStudentPermissionsButton, &QPushButton::clicked, this, [this, roster, persistStudentAdministration]() {
		const auto selectedItems = roster->selectedItems();
		if (selectedItems.isEmpty())
		{
			QMessageBox::information(m_masterDialog, tr("Gestione studenti"),
				tr("Seleziona uno o più studenti da ripristinare."));
			return;
		}
		if (QMessageBox::question(m_masterDialog, tr("Ripristina autorizzazioni"),
			tr("Riabilitare chat, scrittura, risposte e ricezione dei messaggi del docente per tutti i PC selezionati?"),
			QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
		{
			return;
		}
		const auto previousDisabledStudents = m_masterStudentChatDisabled;
		const auto previousBlockedStudents = m_masterStudentWritingBlocked;
		const auto previousBlockedReplyStudents = m_masterStudentRepliesBlocked;
		const auto previousBlockedTeacherMessageStudents = m_masterTeacherMessagesBlocked;
		QStringList affectedComputers;
		for (auto* item : selectedItems)
		{
			const auto computerName = item ? item->data(Qt::UserRole).toString() : QString();
			if (computerName.isEmpty() || affectedComputers.contains(computerName)) continue;
			affectedComputers.append(computerName);
			m_masterStudentChatDisabled.remove(computerName);
			m_masterStudentWritingBlocked.remove(computerName);
			m_masterStudentRepliesBlocked.remove(computerName);
			m_masterTeacherMessagesBlocked.remove(computerName);
		}
		if (affectedComputers.isEmpty()) return;
		if (persistStudentAdministration() == false)
		{
			m_masterStudentChatDisabled = previousDisabledStudents;
			m_masterStudentWritingBlocked = previousBlockedStudents;
			m_masterStudentRepliesBlocked = previousBlockedReplyStudents;
			m_masterTeacherMessagesBlocked = previousBlockedTeacherMessageStudents;
			QMessageBox::warning(m_masterDialog, tr("Gestione studenti"),
				tr("Impossibile salvare il ripristino. Nessun comando è stato inviato."));
			return;
		}
		const QList<Command> resetCommands{
			Command::EnableStudentChat,
			Command::UnblockStudentWriting,
			Command::UnblockStudentReplies,
			Command::UnblockTeacherMessages
		};
		for (const auto& computerName : affectedComputers)
		{
			for (const auto& controlInterface : std::as_const(m_masterComputerInterfaces))
			{
				if (!controlInterface || controlInterface->computerName() != computerName) continue;
				for (const auto command : resetCommands)
				{
					controlInterface->sendFeatureMessage(FeatureMessage{m_chatFeature.uid(), command}
						.addArgument(Argument::Status, QStringLiteral("REQUEST")));
				}
				break;
			}
		}
		refreshClassroomChatRoster(roster, m_masterStudentChatDisabled, m_masterStudentWritingBlocked,
			m_masterStudentRepliesBlocked, m_masterTeacherMessagesBlocked, m_masterSuspendedComputers, m_masterClosedComputers);
		refreshMasterTranscript();
	});

	connect(enableClassChatButton, &QPushButton::clicked, this, [this]() {
		setMasterGlobalChatDisabled(false);
	});

	connect(sendButton, &QPushButton::clicked, this, &ClassroomChatFeaturePlugin::sendTeacherMessage);
	connect(attachmentButton, &QPushButton::clicked, this, &ClassroomChatFeaturePlugin::sendTeacherAttachment);
	connect(openAttachmentFolderButton, &QPushButton::clicked, this, [this]() {
		auto directory = m_masterLastReceivedAttachmentDirectory;
		if (!QFileInfo(directory).isDir())
		{
			const auto documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
			directory = QDir(documents).filePath(QStringLiteral("Veyon Plus/Classroom Chat/Student submissions"));
		}
		if (!directory.isEmpty() && QDir().mkpath(directory))
		{
			QDesktopServices::openUrl(QUrl::fromLocalFile(directory));
		}
	});
	connect(input, &QLineEdit::returnPressed, this, &ClassroomChatFeaturePlugin::sendTeacherMessage);
	connect(pauseButton, &QPushButton::clicked, this, [this]() { setMasterConversationSuspended(true); });
	connect(resumeButton, &QPushButton::clicked, this, [this]() { setMasterConversationSuspended(false); });
	connect(closeButton, &QPushButton::clicked, this, [this]() { setMasterConversationClosed(true); });
	connect(reopenButton, &QPushButton::clicked, this, [this]() { setMasterConversationClosed(false); });
	connect(exportButton, &QPushButton::clicked, this, &ClassroomChatFeaturePlugin::exportMasterTranscript);
	connect(exportArchiveButton, &QPushButton::clicked, this, [this]() {
		if (m_masterDialog == nullptr || m_masterStudentTranscripts.isEmpty())
		{
			QMessageBox::information(m_masterDialog, tr("Esporta archivio"), tr("Non ci sono conversazioni archiviate da esportare."));
			return;
		}
		QJsonArray conversations;
		int totalMessages = 0;
		for (auto it = m_masterStudentTranscripts.cbegin(); it != m_masterStudentTranscripts.cend(); ++it)
		{
			if (it.value().isEmpty()) continue;
			QJsonArray messages;
			for (const auto& entry : it.value()) messages.append(entry);
			totalMessages += messages.size();
			QJsonObject conversation;
			conversation.insert(QStringLiteral("computer"), it.key() == QStringLiteral("__system__")
				? QStringLiteral("SYSTEM") : it.key());
			conversation.insert(QStringLiteral("messages"), messages);
			conversations.append(conversation);
		}
		if (conversations.isEmpty())
		{
			QMessageBox::information(m_masterDialog, tr("Esporta archivio"), tr("Non ci sono messaggi da esportare."));
			return;
		}
		QJsonObject root;
		root.insert(QStringLiteral("format"), QStringLiteral("veyon-plus-classroom-chat-archive"));
		root.insert(QStringLiteral("version"), 1);
		root.insert(QStringLiteral("exportedAt"), QDateTime::currentDateTime().toString(Qt::ISODate));
		root.insert(QStringLiteral("totalMessages"), totalMessages);
		root.insert(QStringLiteral("conversations"), conversations);
		const auto data = QJsonDocument(root).toJson(QJsonDocument::Indented);
		constexpr qsizetype MaximumArchiveExportBytes = 10 * 1024 * 1024;
		if (data.size() > MaximumArchiveExportBytes)
		{
			QMessageBox::warning(m_masterDialog, tr("Esporta archivio"),
				tr("L'archivio supera il limite di esportazione di 10 MB. Esporta le singole conversazioni."));
			return;
		}
		const auto defaultName = QStringLiteral("ClassroomChat_Archivio_%1.json")
			.arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss")));
		const auto outputPath = QFileDialog::getSaveFileName(m_masterDialog, tr("Esporta archivio completo"),
			defaultName, tr("Archivio JSON (*.json)"));
		if (outputPath.isEmpty()) return;
		QSaveFile outputFile(outputPath);
		if (!outputFile.open(QIODevice::WriteOnly) || outputFile.write(data) != data.size() || !outputFile.commit())
		{
			QMessageBox::warning(m_masterDialog, tr("Esportazione non riuscita"),
				tr("Impossibile salvare l'archivio: %1").arg(outputFile.errorString()));
			return;
		}
		QMessageBox::information(m_masterDialog, tr("Esportazione completata"),
			tr("Esportate %1 conversazioni e %2 messaggi.").arg(conversations.size()).arg(totalMessages));
	});
	connect(clearTranscriptButton, &QPushButton::clicked, this, [this, historySearch, historyDate]() {
		if (m_masterStudentSelector == nullptr || m_masterTranscript == nullptr)
		{
			return;
		}
		const auto computerName = m_masterStudentSelector->currentData().toString();
		if (computerName == QStringLiteral("__all_selected__"))
		{
			// Clear the aggregate class view, including startup/system notices, without deleting saved history.
			m_masterLiveTranscriptsAfterClear.insert(QStringLiteral("__system__"), QStringList{});
			for (auto it = m_masterStudentTranscripts.cbegin(); it != m_masterStudentTranscripts.cend(); ++it)
			{
				if (it.key() != QStringLiteral("__system__"))
				{
					m_masterLiveTranscriptsAfterClear.insert(it.key(), QStringList{});
				}
			}
		}
		else if (computerName.isEmpty() || computerName.startsWith(QStringLiteral("__")))
		{
			return;
		}
		else
		{
			// This is a view-only operation: do not touch QSettings or the saved transcript.
			m_masterLiveTranscriptsAfterClear.insert(computerName, QStringList{});
		}
		historySearch->clear();
		historyDate->clear();
		refreshMasterTranscript();
	});
	connect(showHistoryButton, &QPushButton::clicked, this, [this, historySearch, historyDate]() {
		if (m_masterStudentSelector == nullptr)
		{
			return;
		}
		const auto computerName = m_masterStudentSelector->currentData().toString();
		if (computerName == QStringLiteral("__all_selected__"))
		{
			m_masterLiveTranscriptsAfterClear.clear();
		}
		else if (computerName.isEmpty() || computerName.startsWith(QStringLiteral("__")))
		{
			return;
		}
		else
		{
			m_masterLiveTranscriptsAfterClear.remove(computerName);
		}
		historySearch->clear();
		historyDate->clear();
		refreshMasterTranscript();
	});
	connect(studentSelector, qOverload<int>(&QComboBox::currentIndexChanged),
			this, [this](int) { refreshMasterTranscript(); });
	connect(historySearch, &QLineEdit::textChanged, this, [this](const QString&) {
		refreshMasterTranscript();
	});
	connect(historyDate, &QLineEdit::textChanged, this, [this](const QString&) {
		refreshMasterTranscript();
	});
	connect(clearHistoryFiltersButton, &QPushButton::clicked, this, [historySearch, historyDate]() {
		historySearch->clear();
		historyDate->clear();
	});
	const auto refreshRoster = [this, roster]() {
		refreshClassroomChatRoster(roster, m_masterStudentChatDisabled, m_masterStudentWritingBlocked,
			m_masterStudentRepliesBlocked, m_masterTeacherMessagesBlocked, m_masterSuspendedComputers, m_masterClosedComputers);
	};
	connect(roster, &QListWidget::itemSelectionChanged, this, [this, roster, studentSelector]() {
		const auto selectedItems = roster->selectedItems();
		const auto selectedIndex = studentSelector->findData(QStringLiteral("__roster_selected__"));
		if (!selectedItems.isEmpty() && selectedIndex >= 0)
		{
			studentSelector->setItemText(selectedIndex,
				tr("Solo PC evidenziati (%1)").arg(selectedItems.size()));
			studentSelector->setCurrentIndex(selectedIndex);
		}
		else if (selectedItems.isEmpty() &&
				 studentSelector->currentData().toString() == QStringLiteral("__roster_selected__"))
		{
			const auto allIndex = studentSelector->findData(QStringLiteral("__all_selected__"));
			if (allIndex >= 0) studentSelector->setCurrentIndex(allIndex);
		}
	});
	const auto applyRosterAction = [this, roster, refreshRoster](Command command) {
		const auto selectedItems = roster->selectedItems();
		if (selectedItems.isEmpty()) return;

		for (auto* item : selectedItems)
		{
			const auto computerName = item->data(Qt::UserRole).toString();
			if (computerName.isEmpty()) continue;

			ComputerControlInterface::Pointer controlInterface;
			for (const auto& candidate : std::as_const(m_masterComputerInterfaces))
			{
				if (candidate && candidate->computerName() == computerName)
				{
					controlInterface = candidate;
					break;
				}
			}

			const auto previousSuspended = m_masterSuspendedComputers;
			const auto previousClosed = m_masterClosedComputers;
			bool stateChanged = false;

			if (command == Command::PauseConversation)
			{
				if (m_masterClosedComputers.contains(computerName) ||
					m_masterSuspendedComputers.contains(computerName)) continue;
				m_masterSuspendedComputers.insert(computerName);
				stateChanged = true;
			}
			else if (command == Command::ResumeConversation)
			{
				if (!m_masterSuspendedComputers.contains(computerName)) continue;
				m_masterSuspendedComputers.remove(computerName);
				stateChanged = true;
			}
			else if (command == Command::CloseConversation)
			{
				if (m_masterClosedComputers.contains(computerName)) continue;
				m_masterClosedComputers.insert(computerName);
				m_masterSuspendedComputers.remove(computerName);
				stateChanged = true;
			}
			else if (command == Command::OpenConversation)
			{
				if (!m_masterClosedComputers.contains(computerName)) continue;
				m_masterClosedComputers.remove(computerName);
				m_masterSuspendedComputers.remove(computerName);
				stateChanged = true;
			}
			else
			{
				continue;
			}

			if (stateChanged && !persistMasterConversationAdministration())
			{
				m_masterSuspendedComputers = previousSuspended;
				m_masterClosedComputers = previousClosed;
				if (m_masterDialog)
				{
					QMessageBox::warning(m_masterDialog, tr("Classroom Chat"),
						tr("Impossibile salvare lo stato amministrativo della conversazione di %1.").arg(computerName));
				}
				continue;
			}

			auto conversationId = m_masterConversationIds.value(computerName);
			if (command == Command::OpenConversation)
			{
				conversationId = QUuid::createUuid();
				m_masterConversationIds.insert(computerName, conversationId);
			}
			if (controlInterface && !conversationId.isNull())
			{
				auto actionMessage = FeatureMessage{m_chatFeature.uid(), command};
				actionMessage.addArgument(Argument::ConversationId, conversationId)
					.addArgument(Argument::Sender, QStringLiteral("Docente"));
				if (command == Command::PauseConversation)
				{
					actionMessage.addArgument(Argument::Status, QStringLiteral("MANUAL"));
				}
				controlInterface->sendFeatureMessage(actionMessage);
			}

			if (command == Command::CloseConversation)
			{
				appendMasterMessage(computerName, tr("Sistema"), tr("Conversazione chiusa dal docente."));
			}
			else if (command == Command::OpenConversation)
			{
				appendMasterMessage(computerName, tr("Sistema"), tr("Conversazione riaperta dal docente."));
			}
		}
		refreshRoster();
		refreshMasterTranscript();
	};
	connect(pauseSelectedButton, &QPushButton::clicked, this, [applyRosterAction]() { applyRosterAction(Command::PauseConversation); });
	connect(resumeSelectedButton, &QPushButton::clicked, this, [applyRosterAction]() { applyRosterAction(Command::ResumeConversation); });
	const auto loadSavedGroups = [groupSelector]() {
		groupSelector->clear();
		groupSelector->addItem(QObject::tr("Gruppi salvati"), QString());
		QSettings settings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-ClassroomChat"));
		const auto groups = settings.value(QStringLiteral("classroomChat/groups")).toMap();
		for (auto it = groups.cbegin(); it != groups.cend(); ++it)
		{
			groupSelector->addItem(it.key(), it.key());
		}
	};
	connect(saveGroupButton, &QPushButton::clicked, this, [this, roster, loadSavedGroups]() {
		const auto selectedItems = roster->selectedItems();
		if (selectedItems.isEmpty())
		{
			QMessageBox::information(m_masterDialog, tr("Gruppi"), tr("Seleziona prima i PC da inserire nel gruppo."));
			return;
		}
		bool accepted = false;
		const auto groupName = QInputDialog::getText(m_masterDialog, tr("Salva gruppo"),
			tr("Nome del gruppo:"), QLineEdit::Normal, QString(), &accepted).trimmed();
		if (!accepted || groupName.isEmpty()) return;
		QStringList computers;
		for (const auto* item : selectedItems)
		{
			const auto computerName = item ? item->data(Qt::UserRole).toString() : QString();
			if (!computerName.isEmpty() && !computers.contains(computerName)) computers.append(computerName);
		}
		QSettings settings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-ClassroomChat"));
		auto groups = settings.value(QStringLiteral("classroomChat/groups")).toMap();
		if (groups.contains(groupName) &&
			QMessageBox::question(m_masterDialog, tr("Sovrascrivi gruppo"),
				tr("Il gruppo '%1' esiste già. Sostituire i suoi membri?").arg(groupName),
				QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
		{
			return;
		}
		groups.insert(groupName, computers);
		settings.setValue(QStringLiteral("classroomChat/groups"), groups);
		settings.sync();
		if (settings.status() != QSettings::NoError)
		{
			QMessageBox::warning(m_masterDialog, tr("Gruppi"),
				tr("Impossibile salvare il gruppo. Verifica le autorizzazioni e lo spazio disponibile."));
			return;
		}
		loadSavedGroups();
		QMessageBox::information(m_masterDialog, tr("Gruppi"),
			tr("Gruppo '%1' salvato con %2 PC.").arg(groupName).arg(computers.size()));
	});
	connect(updateGroupButton, &QPushButton::clicked, this,
			[this, groupSelector, roster, loadSavedGroups]() {
				const auto groupName = groupSelector->currentData().toString();
				if (groupName.isEmpty())
				{
					QMessageBox::information(m_masterDialog, tr("Gruppi"),
						tr("Seleziona prima un gruppo salvato da aggiornare."));
					return;
				}
				const auto selectedItems = roster->selectedItems();
				if (selectedItems.isEmpty())
				{
					QMessageBox::information(m_masterDialog, tr("Gruppi"),
						tr("Seleziona i PC da includere nel gruppo aggiornato."));
					return;
				}
				QStringList computers;
				for (const auto* item : selectedItems)
				{
					const auto computerName = item ? item->data(Qt::UserRole).toString() : QString();
					if (!computerName.isEmpty() && !computers.contains(computerName))
					{
						computers.append(computerName);
					}
				}
				if (computers.isEmpty())
				{
					return;
				}
				if (QMessageBox::question(m_masterDialog, tr("Aggiorna gruppo"),
					tr("Sostituire i membri del gruppo '%1' con i %2 PC selezionati?")
						.arg(groupName).arg(computers.size()),
					QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
				{
					return;
				}
				QSettings settings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-ClassroomChat"));
				auto groups = settings.value(QStringLiteral("classroomChat/groups")).toMap();
				if (!groups.contains(groupName))
				{
					QMessageBox::warning(m_masterDialog, tr("Gruppi"),
						tr("Il gruppo selezionato non esiste più. Aggiorna l'elenco dei gruppi."));
					loadSavedGroups();
					return;
				}
				groups.insert(groupName, computers);
				settings.setValue(QStringLiteral("classroomChat/groups"), groups);
				settings.sync();
				if (settings.status() != QSettings::NoError)
				{
					QMessageBox::warning(m_masterDialog, tr("Gruppi"),
						tr("Impossibile salvare le modifiche al gruppo."));
					return;
				}
				loadSavedGroups();
				const auto updatedIndex = groupSelector->findData(groupName);
				if (updatedIndex >= 0)
				{
					groupSelector->setCurrentIndex(updatedIndex);
				}
				QMessageBox::information(m_masterDialog, tr("Gruppi"),
					tr("Gruppo '%1' aggiornato con %2 PC.").arg(groupName).arg(computers.size()));
			});
	connect(renameGroupButton, &QPushButton::clicked, this,
			[this, groupSelector, loadSavedGroups]() {
				const auto oldName = groupSelector->currentData().toString();
				if (oldName.isEmpty())
				{
					QMessageBox::information(m_masterDialog, tr("Gruppi"),
						tr("Seleziona prima il gruppo da rinominare."));
					return;
				}
				bool accepted = false;
				const auto newName = QInputDialog::getText(m_masterDialog, tr("Rinomina gruppo"),
					tr("Nuovo nome del gruppo:"), QLineEdit::Normal, oldName, &accepted).trimmed();
				if (!accepted || newName.isEmpty() || newName == oldName) return;
				if (newName.size() > 64)
				{
					QMessageBox::warning(m_masterDialog, tr("Gruppi"),
						tr("Il nome del gruppo non può superare 64 caratteri."));
					return;
				}
				QSettings settings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-ClassroomChat"));
				auto groups = settings.value(QStringLiteral("classroomChat/groups")).toMap();
				if (!groups.contains(oldName))
				{
					QMessageBox::warning(m_masterDialog, tr("Gruppi"),
						tr("Il gruppo selezionato non esiste più. Aggiorna l'elenco."));
					loadSavedGroups();
					return;
				}
				if (groups.contains(newName))
				{
					QMessageBox::warning(m_masterDialog, tr("Gruppi"),
						tr("Esiste già un gruppo con questo nome. Scegli un nome diverso."));
					return;
				}
				const auto originalGroups = groups;
				const auto members = groups.take(oldName);
				groups.insert(newName, members);
				settings.setValue(QStringLiteral("classroomChat/groups"), groups);
				settings.sync();
				if (settings.status() != QSettings::NoError)
				{
					settings.setValue(QStringLiteral("classroomChat/groups"), originalGroups);
					settings.sync();
					QMessageBox::warning(m_masterDialog, tr("Gruppi"),
						tr("Impossibile salvare il nuovo nome del gruppo. La modifica non è stata confermata."));
					return;
				}
				loadSavedGroups();
				const auto renamedIndex = groupSelector->findData(newName);
				if (renamedIndex >= 0) groupSelector->setCurrentIndex(renamedIndex);
				QMessageBox::information(m_masterDialog, tr("Gruppi"),
					tr("Il gruppo '%1' è stato rinominato in '%2'.").arg(oldName, newName));
			});
	connect(exportGroupsButton, &QPushButton::clicked, this, [this]() {
		QSettings settings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-ClassroomChat"));
		const auto groups = settings.value(QStringLiteral("classroomChat/groups")).toMap();
		if (groups.isEmpty() || groups.size() > 500) {
			QMessageBox::information(m_masterDialog, tr("Esporta gruppi"),
				groups.isEmpty() ? tr("Non ci sono gruppi salvati.") : tr("Il limite è di 500 gruppi per file."));
			return;
		}
		QJsonArray groupArray;
		for (auto it = groups.cbegin(); it != groups.cend(); ++it) {
			const auto name = it.key().trimmed();
			const auto computers = it.value().toStringList();
			if (name.isEmpty() || name.size() > 64 || computers.isEmpty() || computers.size() > 256) {
				QMessageBox::warning(m_masterDialog, tr("Esporta gruppi"), tr("Il gruppo '%1' contiene dati non validi o supera 256 PC.").arg(it.key()));
				return;
			}
			QJsonArray members;
			QSet<QString> unique;
			for (const auto& computer : computers) {
				const auto normalized = computer.trimmed();
				if (normalized.isEmpty() || unique.contains(normalized)) {
					QMessageBox::warning(m_masterDialog, tr("Esporta gruppi"), tr("Il gruppo '%1' contiene nomi PC vuoti o duplicati.").arg(it.key()));
					return;
				}
				unique.insert(normalized);
				members.append(normalized);
			}
			QJsonObject group; group.insert(QStringLiteral("name"), name); group.insert(QStringLiteral("computers"), members);
			groupArray.append(group);
		}
		QJsonObject root;
		root.insert(QStringLiteral("format"), QStringLiteral("veyon-plus-classroom-chat-groups"));
		root.insert(QStringLiteral("version"), 1);
		root.insert(QStringLiteral("groups"), groupArray);
		const auto path = QFileDialog::getSaveFileName(m_masterDialog, tr("Esporta gruppi"),
			QStringLiteral("veyon-plus-classroom-groups.json"), tr("File JSON (*.json)"));
		if (path.isEmpty()) return;
		QSaveFile file(path);
		if (!file.open(QIODevice::WriteOnly)) {
			QMessageBox::warning(m_masterDialog, tr("Esporta gruppi"), tr("Impossibile creare il file: %1").arg(file.errorString()));
			return;
		}
		const auto data = QJsonDocument(root).toJson(QJsonDocument::Indented);
		if (file.write(data) != data.size() || !file.commit()) {
			QMessageBox::warning(m_masterDialog, tr("Esporta gruppi"), tr("Esportazione incompleta: %1").arg(file.errorString()));
			return;
		}
		QMessageBox::information(m_masterDialog, tr("Esporta gruppi"), tr("Esportati %1 gruppi.").arg(groupArray.size()));
	});

	connect(importGroupsButton, &QPushButton::clicked, this, [this, loadSavedGroups]() {
		const auto path = QFileDialog::getOpenFileName(m_masterDialog, tr("Importa gruppi"), QString(), tr("File JSON (*.json)"));
		if (path.isEmpty()) return;
		QFile file(path);
		if (!file.open(QIODevice::ReadOnly) || file.size() <= 0 || file.size() > 2 * 1024 * 1024) {
			QMessageBox::warning(m_masterDialog, tr("Importa gruppi"), tr("File non leggibile, vuoto o superiore a 2 MB."));
			return;
		}
		QJsonParseError error;
		const auto document = QJsonDocument::fromJson(file.readAll(), &error);
		file.close();
		if (error.error != QJsonParseError::NoError || !document.isObject()) {
			QMessageBox::warning(m_masterDialog, tr("Importa gruppi"), tr("JSON non valido: %1").arg(error.errorString()));
			return;
		}
		const auto root = document.object();
		if (root.value(QStringLiteral("format")).toString() != QStringLiteral("veyon-plus-classroom-chat-groups") ||
			root.value(QStringLiteral("version")).toInt(-1) != 1 || !root.value(QStringLiteral("groups")).isArray()) {
			QMessageBox::warning(m_masterDialog, tr("Importa gruppi"), tr("Formato o versione non supportati."));
			return;
		}
		const auto array = root.value(QStringLiteral("groups")).toArray();
		if (array.isEmpty() || array.size() > 500) {
			QMessageBox::warning(m_masterDialog, tr("Importa gruppi"), tr("Il file deve contenere da 1 a 500 gruppi."));
			return;
		}
		QMap<QString, QStringList> imported;
		for (const auto& value : array) {
			if (!value.isObject()) { QMessageBox::warning(m_masterDialog, tr("Importa gruppi"), tr("Voce gruppo non valida.")); return; }
			const auto object = value.toObject();
			const auto name = object.value(QStringLiteral("name")).toString().trimmed();
			const auto members = object.value(QStringLiteral("computers")).toArray();
			if (name.isEmpty() || name.size() > 64 || imported.contains(name) || members.isEmpty() || members.size() > 256) {
				QMessageBox::warning(m_masterDialog, tr("Importa gruppi"), tr("Nome gruppo duplicato/non valido o numero PC non consentito: %1").arg(name));
				return;
			}
			QStringList computers; QSet<QString> unique;
			for (const auto& member : members) {
				if (!member.isString()) { QMessageBox::warning(m_masterDialog, tr("Importa gruppi"), tr("Nome PC non testuale nel gruppo '%1'.").arg(name)); return; }
				const auto computer = member.toString().trimmed();
				if (computer.isEmpty() || unique.contains(computer)) { QMessageBox::warning(m_masterDialog, tr("Importa gruppi"), tr("Nomi PC vuoti o duplicati nel gruppo '%1'.").arg(name)); return; }
				unique.insert(computer); computers.append(computer);
			}
			imported.insert(name, computers);
		}
		QSettings settings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-ClassroomChat"));
		auto groups = settings.value(QStringLiteral("classroomChat/groups")).toMap();
		QStringList conflicts;
		for (auto it = imported.cbegin(); it != imported.cend(); ++it) if (groups.contains(it.key())) conflicts.append(it.key());
		const bool replace = !conflicts.isEmpty() && QMessageBox::question(m_masterDialog, tr("Gruppi già esistenti"),
			tr("%1 gruppi esistono già. Sostituirli? Se scegli No, saranno mantenuti e verranno importati solo i nuovi gruppi.").arg(conflicts.size()),
			QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes;
		const auto original = groups;
		int count = 0;
		for (auto it = imported.cbegin(); it != imported.cend(); ++it) {
			if (groups.contains(it.key()) && !replace) continue;
			groups.insert(it.key(), it.value()); ++count;
		}
		if (groups.size() > 500) { QMessageBox::warning(m_masterDialog, tr("Importa gruppi"), tr("Il totale supererebbe 500 gruppi. Nessuna modifica salvata.")); return; }
		if (count == 0) { QMessageBox::information(m_masterDialog, tr("Importa gruppi"), tr("Nessun nuovo gruppo da importare.")); return; }
		settings.setValue(QStringLiteral("classroomChat/groups"), groups); settings.sync();
		if (settings.status() != QSettings::NoError) {
			settings.setValue(QStringLiteral("classroomChat/groups"), original); settings.sync();
			QMessageBox::warning(m_masterDialog, tr("Importa gruppi"), tr("Salvataggio non riuscito; ripristino delle impostazioni precedenti tentato."));
			return;
		}
		loadSavedGroups();
		QMessageBox::information(m_masterDialog, tr("Importa gruppi"), tr("Importati %1 gruppi. La disponibilità dei PC sarà verificata al caricamento del gruppo.").arg(count));
	});

	connect(groupSelector, qOverload<int>(&QComboBox::currentIndexChanged), this,
			[this, groupSelector, roster, studentSelector]() {
				const auto groupName = groupSelector->currentData().toString();
				if (groupName.isEmpty()) return;
				QSettings settings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-ClassroomChat"));
				const auto groups = settings.value(QStringLiteral("classroomChat/groups")).toMap();
				const auto computers = groups.value(groupName).toStringList();
				const QSignalBlocker blocker(roster);
				roster->clearSelection();
				for (int row = 0; row < roster->count(); ++row)
				{
					auto* item = roster->item(row);
					if (computers.contains(item->data(Qt::UserRole).toString())) item->setSelected(true);
				}
				const auto selectedCount = roster->selectedItems().size();
				const auto selectedIndex = studentSelector->findData(QStringLiteral("__roster_selected__"));
				if (selectedIndex >= 0)
				{
					studentSelector->setItemText(selectedIndex, tr("Solo PC evidenziati (%1)").arg(selectedCount));
					studentSelector->setCurrentIndex(selectedIndex);
				}
				if (selectedCount < computers.size())
				{
					QStringList unavailableComputers;
					for (const auto& computerName : computers)
					{
						bool present = false;
						for (int row = 0; row < roster->count(); ++row)
						{
							const auto* item = roster->item(row);
							if (item && item->data(Qt::UserRole).toString() == computerName)
							{
								present = true;
								break;
							}
						}
						if (!present) unavailableComputers.append(computerName);
					}
					QMessageBox::information(m_masterDialog, tr("Gruppi"),
						tr("Sono disponibili %1 PC su %2 membri del gruppo.\nI seguenti PC non sono presenti nella selezione Veyon: %3")
							.arg(selectedCount).arg(computers.size())
							.arg(unavailableComputers.join(QStringLiteral(", "))));
				}
			});
	connect(deleteGroupButton, &QPushButton::clicked, this, [this, groupSelector, loadSavedGroups, studentSelector]() {
			const auto groupName = groupSelector->currentData().toString();
			if (groupName.isEmpty()) return;
			if (QMessageBox::question(m_masterDialog, tr("Elimina gruppo"),
				tr("Eliminare il gruppo '%1'?").arg(groupName), QMessageBox::Yes | QMessageBox::No,
				QMessageBox::No) != QMessageBox::Yes) return;
			QSettings settings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-ClassroomChat"));
			auto groups = settings.value(QStringLiteral("classroomChat/groups")).toMap();
			groups.remove(groupName);
			settings.setValue(QStringLiteral("classroomChat/groups"), groups);
			settings.sync();
			if (settings.status() != QSettings::NoError)
			{
				QMessageBox::warning(m_masterDialog, tr("Gruppi"),
					tr("Impossibile eliminare il gruppo."));
				return;
			}
			loadSavedGroups();
			const auto allIndex = studentSelector->findData(QStringLiteral("__all_selected__"));
			if (allIndex >= 0) studentSelector->setCurrentIndex(allIndex);
		});
	connect(closeSelectedButton, &QPushButton::clicked, this, [applyRosterAction]() { applyRosterAction(Command::CloseConversation); });
	connect(reopenSelectedButton, &QPushButton::clicked, this, [applyRosterAction]() { applyRosterAction(Command::OpenConversation); });
	connect(helpQueue, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
		if (item == nullptr || m_masterStudentSelector == nullptr)
		{
			return;
		}
		const auto computerName = item->data(Qt::UserRole).toString();
		const auto index = m_masterStudentSelector->findData(computerName);
		if (index >= 0)
		{
			m_masterStudentSelector->setCurrentIndex(index);
		}
	});
	connect(takeHelpButton, &QPushButton::clicked, this, [this]() { updateSelectedHelpRequestStatus(tr("PRESA IN CARICO")); });
	connect(resolveHelpButton, &QPushButton::clicked, this, [this]() { updateSelectedHelpRequestStatus(tr("RISOLTA")); });
	connect(reopenHelpButton, &QPushButton::clicked, this, [this]() { updateSelectedHelpRequestStatus(tr("IN ATTESA")); });
	connect(removeHelpButton, &QPushButton::clicked, this, [this, helpQueue]() {
		const auto row = helpQueue->currentRow();
		if (row < 0) return;
		const auto* item = helpQueue->item(row);
		if (item == nullptr) return;
		const auto computerName = item->data(Qt::UserRole).toString();
		const auto requestText = item->data(Qt::UserRole + 1).toString();
		const auto requestId = item->data(Qt::UserRole + 3).toUuid();
		if (computerName.isEmpty() || requestText.isEmpty() || requestId.isNull()) return;

		const auto previousStatus = m_masterHelpRequestStatuses.value(requestId, tr("IN ATTESA"));
		m_masterHelpRequestDetails.remove(requestId);
		m_masterHelpRequestStatuses.remove(requestId);
		if (persistMasterHelpRequests() == false)
		{
			m_masterHelpRequestDetails.insert(requestId, qMakePair(computerName, requestText));
			m_masterHelpRequestStatuses.insert(requestId, previousStatus);
			QMessageBox::warning(m_masterDialog, tr("Richieste di aiuto"),
				tr("Impossibile archiviare la richiesta: il salvataggio non è riuscito."));
			return;
		}

		for (const auto& controlInterface : std::as_const(m_masterComputerInterfaces))
		{
			if (controlInterface && controlInterface->computerName() == computerName)
			{
				controlInterface->sendFeatureMessage(FeatureMessage{m_chatFeature.uid(), Command::HelpRequestStatus}
					.addArgument(Argument::RequestId, requestId)
					.addArgument(Argument::Status, QStringLiteral("ARCHIVIATA")));
				break;
			}
		}
		delete helpQueue->takeItem(row);
	});
	for (auto it = m_masterHelpRequestDetails.cbegin(); it != m_masterHelpRequestDetails.cend(); ++it)
	{
		const auto& request = it.value();
		const auto status = m_masterHelpRequestStatuses.value(it.key(), tr("IN ATTESA"));
		auto item = new QListWidgetItem(QStringLiteral("[%1] %2 — %3").arg(status, request.first, request.second), helpQueue);
		item->setData(Qt::UserRole, request.first);
		item->setData(Qt::UserRole + 1, request.second);
		item->setData(Qt::UserRole + 2, status);
		item->setData(Qt::UserRole + 3, it.key());
		item->setToolTip(request.second);
	}
	connect(dialog, &QDialog::finished, this, [this](int) {
		// Closing the teacher window must not terminate student conversations.
		// Only the explicit "Chiudi selezionati" action sends CloseConversation.
		m_masterDialog = nullptr;
		m_masterTranscript = nullptr;
		m_masterInput = nullptr;
		m_masterStudentSelector = nullptr;
		m_masterRoster = nullptr;
		m_masterHelpQueue = nullptr;
		m_masterSendButton = nullptr;
		m_masterPauseButton = nullptr;
		m_masterResumeButton = nullptr;
		m_masterCloseButton = nullptr;
		m_masterReopenButton = nullptr;
		m_masterConversationIds.clear();
		m_masterSuspendedComputers.clear();
		m_masterClosedComputers.clear();
		m_masterComputerInterfaces.clear();
	});

	appendMasterMessage(QStringLiteral("__system__"), tr("Sistema"), tr("Chat pronta. Ogni studente dispone di una conversazione separata."));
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
		auto rosterItem = new QListWidgetItem(QStringLiteral("%1 — %2").arg(computerName, tr("ATTIVA")), roster);
		rosterItem->setData(Qt::UserRole, computerName);
		const auto synchronizeStudent = [this, controlInterface, computerName]() {
			if (!controlInterface || controlInterface->state() != ComputerControlInterface::State::Connected)
			{
				return;
			}
			const auto conversationId = m_masterConversationIds.value(computerName);
			if (conversationId.isNull())
			{
				return;
			}

			// Feature messages are dropped while disconnected. Reopen the conversation context
			// and then restore the current administrative state whenever this PC reconnects.
			controlInterface->sendFeatureMessage(FeatureMessage{m_chatFeature.uid(), Command::OpenConversation}
				.addArgument(Argument::ConversationId, conversationId)
				.addArgument(Argument::Sender, QStringLiteral("Docente")));

		};

		connect(controlInterface.data(), &ComputerControlInterface::stateChanged, dialog, synchronizeStudent);
		synchronizeStudent();
	}
	refreshRoster();
	loadSavedGroups();
	if (m_masterStudentSelector->count() > 0)
	{
		m_masterStudentSelector->insertItem(0,
			tr("Tutti i PC selezionati (%1)").arg(m_masterConversationIds.size()),
			QStringLiteral("__all_selected__"));
		m_masterStudentSelector->insertItem(1,
			tr("Solo PC evidenziati (0)"),
			QStringLiteral("__roster_selected__"));
		m_masterStudentSelector->setCurrentIndex(0);
	}
	if (m_masterStudentSelector->count() == 0)
	{
		sendButton->setEnabled(false);
		input->setEnabled(false);
		appendMasterMessage(QStringLiteral("__system__"), tr("Sistema"), tr("Nessun computer studente disponibile."));
	}

	dialog->show();
	input->setFocus();
	return true;
}


void ClassroomChatFeaturePlugin::sendTeacherAttachment()
{
	if (m_masterChatGloballyDisabled || m_masterStudentSelector == nullptr || m_masterDialog == nullptr)
	{
		return;
	}
	const auto path = QFileDialog::getOpenFileName(m_masterDialog, tr("Seleziona allegato da inviare"), QString(), tr("File grafica e Adobe (*.psd *.psb *.ai *.ait *.eps *.indd *.indt *.idml *.prproj *.aep *.aepx *.pdf *.jpg *.jpeg *.png *.tif *.tiff *.bmp *.webp *.svg *.raw *.dng);;Tutti i file (*.*)"));
	if (path.isEmpty())
	{
		return;
	}

	QStringList targets;
	const auto selection = m_masterStudentSelector->currentData().toString();
	if (selection == QStringLiteral("__roster_selected__"))
	{
		if (m_masterRoster == nullptr) return;
		for (const auto* item : m_masterRoster->selectedItems())
		{
			if (item) targets.append(item->data(Qt::UserRole).toString());
		}
	}
	else if (selection == QStringLiteral("__all_selected__"))
	{
		targets = m_masterConversationIds.keys();
	}
	else if (!selection.isEmpty())
	{
		targets.append(selection);
	}

	targets.removeDuplicates();
	QStringList eligible;
	for (const auto& computerName : std::as_const(targets))
	{
		const auto conversationId = m_masterConversationIds.value(computerName);
		const bool connected = std::any_of(m_masterComputerInterfaces.cbegin(),
			m_masterComputerInterfaces.cend(), [&computerName](const auto& ci) {
				return ci && ci->computerName() == computerName;
			});
		if (connected && !conversationId.isNull() &&
			!m_masterStudentChatDisabled.contains(computerName) &&
			!m_masterTeacherMessagesBlocked.contains(computerName) &&
			!m_masterSuspendedComputers.contains(computerName) &&
			!m_masterClosedComputers.contains(computerName))
		{
			eligible.append(computerName);
		}
	}
	if (eligible.isEmpty())
	{
		QMessageBox::information(m_masterDialog, tr("Invio allegato"),
			tr("Nessun PC selezionato ha una chat attiva e autorizzata a ricevere file."));
		return;
	}
	if (eligible.size() > 1 &&
		QMessageBox::question(m_masterDialog, tr("Conferma invio allegato"),
			tr("Inviare il file selezionato a %1 PC?").arg(eligible.size()),
			QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
	{
		return;
	}

	int started = 0;
	for (const auto& computerName : std::as_const(eligible))
	{
		auto sender = std::make_shared<ClassroomChatAttachmentSender>();
		if (!sender->open(path))
		{
			QMessageBox::warning(m_masterDialog, tr("Allegato non valido"), sender->errorString());
			break;
		}
		const auto transferId = QUuid::createUuid();
		const auto conversationId = m_masterConversationIds.value(computerName);
		m_masterAttachmentSenders.insert(transferId, sender);
		m_masterAttachmentComputers.insert(transferId, computerName);
		m_masterAttachmentConversations.insert(transferId, conversationId);
		m_masterAttachmentAwaitingChunkAcks.remove(transferId);
		m_masterAttachmentLastChunkSent.remove(transferId);

		FeatureMessage offer{m_chatFeature.uid(), Command::TeacherAttachmentOffer};
		offer.addArgument(Argument::ConversationId, conversationId)
			.addArgument(Argument::TransferId, transferId)
			.addArgument(Argument::FileName, sender->fileName())
			.addArgument(Argument::FileSize, sender->fileSize())
			.addArgument(Argument::Sha256, sender->sha256());
		for (const auto& ci : std::as_const(m_masterComputerInterfaces))
		{
			if (ci && ci->computerName() == computerName)
			{
				ci->sendFeatureMessage(offer);
				appendMasterMessage(computerName, tr("Allegato"),
					tr("Offerta inviata: %1 (%2 byte). In attesa di accettazione.")
						.arg(sender->fileName()).arg(sender->fileSize()));
				++started;
				break;
			}
		}
		QTimer::singleShot(120000, this, [this, transferId, computerName]() {
			if (m_masterAttachmentSenders.contains(transferId) && !m_masterAcceptedAttachmentTransfers.contains(transferId))
			{
				for (const auto& ci : std::as_const(m_masterComputerInterfaces))
				{
					if (ci && ci->computerName() == computerName)
					{
						ci->sendFeatureMessage(FeatureMessage{m_chatFeature.uid(), Command::TeacherAttachmentCancel}
							.addArgument(Argument::ConversationId, m_masterAttachmentConversations.value(transferId))
							.addArgument(Argument::TransferId, transferId));
						break;
					}
				}
				m_masterAcceptedAttachmentTransfers.remove(transferId);
				m_masterAttachmentSenders.remove(transferId);
				m_masterAttachmentComputers.remove(transferId);
				m_masterAttachmentConversations.remove(transferId);
				appendMasterMessage(computerName, tr("Allegato"), tr("Trasferimento scaduto."));
			}
		});
	}
	if (started == 0)
	{
		QMessageBox::warning(m_masterDialog, tr("Invio allegato"), tr("Non è stato possibile avviare alcun trasferimento."));
	}
}

void ClassroomChatFeaturePlugin::sendNextTeacherAttachmentChunk(const QUuid& transferId)
{
	const auto sender = m_masterAttachmentSenders.value(transferId);
	const auto computerName = m_masterAttachmentComputers.value(transferId);
	const auto conversationId = m_masterAttachmentConversations.value(transferId);
	if (!sender || computerName.isEmpty() || conversationId.isNull())
	{
		return;
	}
	ComputerControlInterface::Pointer target;
	for (const auto& ci : std::as_const(m_masterComputerInterfaces))
	{
		if (ci && ci->computerName() == computerName) { target = ci; break; }
	}
	if (!target)
	{
		m_masterAcceptedAttachmentTransfers.remove(transferId);
		m_masterAttachmentSenders.remove(transferId);
		m_masterAttachmentComputers.remove(transferId);
		m_masterAttachmentConversations.remove(transferId);
		m_masterAttachmentAwaitingChunkAcks.remove(transferId);
		m_masterAttachmentLastChunkSent.remove(transferId);
		appendMasterMessage(computerName, tr("Allegato"), tr("PC non più connesso: trasferimento interrotto."));
		return;
	}
	QByteArray data;
	quint32 chunkIndex = 0;
	bool lastChunk = false;
	if (!sender->readNextChunk(&data, &chunkIndex, &lastChunk))
	{
		target->sendFeatureMessage(FeatureMessage{m_chatFeature.uid(), Command::TeacherAttachmentCancel}
			.addArgument(Argument::ConversationId, conversationId)
			.addArgument(Argument::TransferId, transferId));
		appendMasterMessage(computerName, tr("Allegato"),
			tr("Errore durante la lettura del file: %1").arg(sender->errorString()));
		m_masterAcceptedAttachmentTransfers.remove(transferId);
		m_masterAttachmentSenders.remove(transferId);
		m_masterAttachmentComputers.remove(transferId);
		m_masterAttachmentConversations.remove(transferId);
		m_masterAttachmentAwaitingChunkAcks.remove(transferId);
		m_masterAttachmentLastChunkSent.remove(transferId);
		return;
	}
	m_masterAttachmentAwaitingChunkAcks.insert(transferId, chunkIndex);
	if (lastChunk) m_masterAttachmentLastChunkSent.insert(transferId);
	target->sendFeatureMessage(FeatureMessage{m_chatFeature.uid(), Command::TeacherAttachmentChunk}
		.addArgument(Argument::ConversationId, conversationId)
		.addArgument(Argument::TransferId, transferId)
		.addArgument(Argument::ChunkIndex, static_cast<int>(chunkIndex))
		.addArgument(Argument::Data, data));
	QTimer::singleShot(30000, this, [this, transferId, chunkIndex, computerName, conversationId]() {
		if (!m_masterAttachmentAwaitingChunkAcks.contains(transferId) ||
			m_masterAttachmentAwaitingChunkAcks.value(transferId) != chunkIndex)
		{
			return;
		}
		for (const auto& ci : std::as_const(m_masterComputerInterfaces))
		{
			if (ci && ci->computerName() == computerName)
			{
				ci->sendFeatureMessage(FeatureMessage{m_chatFeature.uid(), Command::TeacherAttachmentCancel}
					.addArgument(Argument::ConversationId, conversationId)
					.addArgument(Argument::TransferId, transferId));
				break;
			}
		}
		m_masterAcceptedAttachmentTransfers.remove(transferId);
		m_masterAttachmentSenders.remove(transferId);
		m_masterAttachmentComputers.remove(transferId);
		m_masterAttachmentConversations.remove(transferId);
		m_masterAttachmentAwaitingChunkAcks.remove(transferId);
		m_masterAttachmentLastChunkSent.remove(transferId);
		m_acceptedTeacherAttachmentTransfers.remove(transferId);
		appendMasterMessage(computerName, tr("Allegato"), tr("Trasferimento interrotto: nessuna conferma ricevuta entro 30 secondi."));
	});
}

void ClassroomChatFeaturePlugin::sendTeacherMessage()
{
	if (m_masterChatGloballyDisabled || m_masterInput == nullptr || m_masterStudentSelector == nullptr)
	{
		return;
	}

	const auto text = boundedMessage(m_masterInput->text());
	if (text.isEmpty())
	{
		return;
	}

	const auto selectedComputer = m_masterStudentSelector->currentData().toString();
	if (selectedComputer == QStringLiteral("__roster_selected__"))
	{
		if (m_masterRoster == nullptr)
		{
			return;
		}
		QStringList targetComputers;
		QSet<QString> seenComputers;
		for (const auto* item : m_masterRoster->selectedItems())
		{
			if (item == nullptr) continue;
			const auto computerName = item->data(Qt::UserRole).toString();
			const auto conversationId = m_masterConversationIds.value(computerName);
			if (computerName.isEmpty() || m_masterStudentChatDisabled.contains(computerName) ||
				m_masterTeacherMessagesBlocked.contains(computerName) ||
				seenComputers.contains(computerName) ||
				conversationId.isNull() || m_masterSuspendedComputers.contains(computerName) ||
				m_masterClosedComputers.contains(computerName))
			{
				continue;
			}
			const bool hasInterface = std::any_of(m_masterComputerInterfaces.cbegin(),
				m_masterComputerInterfaces.cend(), [&computerName](const auto& controlInterface) {
					return controlInterface && controlInterface->computerName() == computerName;
				});
			if (hasInterface)
			{
				seenComputers.insert(computerName);
				targetComputers.append(computerName);
			}
		}
		if (targetComputers.isEmpty() ||
			QMessageBox::question(m_masterDialog,
				tr("Conferma invio ai PC evidenziati"),
				tr("Inviare questo messaggio a %1 PC selezionati con chat attiva?").arg(targetComputers.size()),
				QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
		{
			return;
		}
		for (const auto& computerName : std::as_const(targetComputers))
		{
			const auto conversationId = m_masterConversationIds.value(computerName);
			for (const auto& controlInterface : std::as_const(m_masterComputerInterfaces))
			{
				if (!controlInterface || controlInterface->computerName() != computerName) continue;
				sendTeacherMessageToComputer(computerName, conversationId, text, tr("selezione"));
				break;
			}
		}
	}
	else if (selectedComputer == QStringLiteral("__all_selected__"))
	{
		int targetCount = 0;
		for (const auto& computerName : m_masterConversationIds.keys())
		{
			if (m_masterSuspendedComputers.contains(computerName) == false &&
				m_masterClosedComputers.contains(computerName) == false &&
				m_masterStudentChatDisabled.contains(computerName) == false &&
				m_masterTeacherMessagesBlocked.contains(computerName) == false)
			{
				++targetCount;
			}
		}
		if (targetCount == 0 ||
			QMessageBox::question(m_masterDialog,
				tr("Conferma invio alla classe"),
				tr("Inviare questo messaggio ai %1 PC selezionati con chat attiva?").arg(targetCount),
				QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
		{
			return;
		}

		for (const auto& controlInterface : std::as_const(m_masterComputerInterfaces))
		{
			if (!controlInterface)
			{
				continue;
			}
			const auto computerName = controlInterface->computerName();
			const auto conversationId = m_masterConversationIds.value(computerName);
			if (conversationId.isNull() || m_masterSuspendedComputers.contains(computerName) ||
				m_masterClosedComputers.contains(computerName) || m_masterStudentChatDisabled.contains(computerName) ||
				m_masterTeacherMessagesBlocked.contains(computerName))
			{
				continue;
			}
			sendTeacherMessageToComputer(computerName, conversationId, text, tr("broadcast"));
		}
	}
	else
	{
		const auto conversationId = m_masterConversationIds.value(selectedComputer);
		if (selectedComputer.isEmpty() || conversationId.isNull() ||
			m_masterSuspendedComputers.contains(selectedComputer) ||
			m_masterClosedComputers.contains(selectedComputer) ||
			m_masterStudentChatDisabled.contains(selectedComputer) ||
			m_masterTeacherMessagesBlocked.contains(selectedComputer))
		{
			return;
		}

		for (const auto& controlInterface : std::as_const(m_masterComputerInterfaces))
		{
			if (controlInterface && controlInterface->computerName() == selectedComputer)
			{
				sendTeacherMessageToComputer(selectedComputer, conversationId, text, QString());
				break;
			}
		}
	}

	m_masterInput->clear();
}


void ClassroomChatFeaturePlugin::sendTeacherMessageToComputer(const QString& computerName,
																	const QUuid& conversationId,
																	const QString& text,
																	const QString& label)
{
	if (computerName.isEmpty() || conversationId.isNull() || text.isEmpty() ||
		m_masterStudentChatDisabled.contains(computerName) ||
		m_masterTeacherMessagesBlocked.contains(computerName) ||
		m_masterSuspendedComputers.contains(computerName) ||
		m_masterClosedComputers.contains(computerName))
	{
		return;
	}

	const auto messageId = QUuid::createUuid();
	FeatureMessage message{m_chatFeature.uid(), Command::TeacherText};
	message.addArgument(Argument::ConversationId, conversationId)
		.addArgument(Argument::MessageId, messageId)
		.addArgument(Argument::Text, text)
		.addArgument(Argument::Sender, QStringLiteral("Docente"));

	for (const auto& controlInterface : std::as_const(m_masterComputerInterfaces))
	{
		if (!controlInterface || controlInterface->computerName() != computerName)
		{
			continue;
		}

		controlInterface->sendFeatureMessage(message);
		m_pendingDeliveryReceipts.insert(messageId, computerName);
		appendMasterMessage(computerName, tr("Docente"), text, messageId, QStringLiteral("S"));
		QTimer::singleShot(15000, this, [this, messageId, computerName]() {
			if (m_pendingDeliveryReceipts.value(messageId) == computerName)
			{
				m_pendingDeliveryReceipts.remove(messageId);
				updateMasterMessageDeliveryStatus(computerName, messageId, QStringLiteral("F"));
			}
		});
		break;
	}
}


void ClassroomChatFeaturePlugin::sendStudentMessage()
{
	if (m_studentInput == nullptr || m_worker == nullptr || m_studentConversationSuspended ||
		m_studentChatGloballyDisabled || m_studentChatIndividuallyDisabled || m_studentWritingBlocked)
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
		// A normal chat message must never be silently converted into a help request.
		// Help requests are sent only by the dedicated help button.
		appendStudentMessage(tr("Sistema"), tr("La chat si sta collegando al docente. Riprova tra poco."));
		return;
	}

	if (m_studentRepliesBlocked)
	{
		return;
	}

	const auto messageId = QUuid::createUuid();
	FeatureMessage reply{m_chatFeature.uid(), Command::StudentText};
	reply.addArgument(Argument::ConversationId, m_studentConversationId)
		.addArgument(Argument::MessageId, messageId)
		.addArgument(Argument::Text, text)
		.addArgument(Argument::Sender, QStringLiteral("Studente"));

	const bool queuedForDelivery = m_worker->sendFeatureMessageReply(reply);
	qWarning() << "ClassroomChat STUDENT_TEXT_SEND" << m_studentConversationId << messageId << queuedForDelivery;
	if (!queuedForDelivery)
	{
		appendStudentMessage(tr("Consegna"), tr("Non consegnato: il servizio chat non ha accettato il messaggio."));
		return;
	}

	{
		m_pendingStudentDeliveryReceipts.insert(messageId);
		appendStudentMessage(tr("Tu"), text, messageId, QStringLiteral("S"));
		m_studentInput->clear();
		QTimer::singleShot(15000, this, [this, messageId]() {
			if (m_pendingStudentDeliveryReceipts.remove(messageId) > 0)
				updateStudentMessageDeliveryStatus(messageId, QStringLiteral("F"));
		});
	}
}



void ClassroomChatFeaturePlugin::sendStudentAttachment()
{
	if (m_worker == nullptr || m_studentConversationId.isNull() || m_studentConversationSuspended ||
		m_studentChatGloballyDisabled || m_studentChatIndividuallyDisabled || m_studentWritingBlocked || m_studentRepliesBlocked) return;
	const auto path = QFileDialog::getOpenFileName(m_studentDialog, tr("Invia allegato al docente"), QString(), tr("File grafica e Adobe (*.psd *.psb *.ai *.ait *.eps *.indd *.indt *.idml *.prproj *.aep *.aepx *.pdf *.jpg *.jpeg *.png *.tif *.tiff *.bmp *.webp *.svg *.raw *.dng);;Tutti i file (*.*)"));
	if (path.isEmpty()) return;
	auto sender = std::make_shared<ClassroomChatAttachmentSender>();
	if (!sender->open(path))
	{
		QMessageBox::warning(m_studentDialog, tr("Allegato non valido"), sender->errorString());
		return;
	}
	if (m_studentAttachmentSenders.size() >= MaximumActiveAttachmentTransfers)
	{
		QMessageBox::information(m_studentDialog, tr("Invio allegato"), tr("Sono già attivi due trasferimenti. Attendi il completamento."));
		return;
	}
	const auto transferId = QUuid::createUuid();
	m_studentAttachmentSenders.insert(transferId, sender);
	FeatureMessage offer{m_chatFeature.uid(), Command::StudentAttachmentOffer};
	offer.addArgument(Argument::ConversationId, m_studentConversationId).addArgument(Argument::TransferId, transferId)
		.addArgument(Argument::FileName, sender->fileName()).addArgument(Argument::FileSize, sender->fileSize())
		.addArgument(Argument::Sha256, sender->sha256());
	if (!m_worker->sendFeatureMessageReply(offer))
	{
		m_studentAcceptedAttachmentTransfers.remove(transferId);
		m_studentAttachmentSenders.remove(transferId);
		appendStudentMessage(tr("Allegato"), tr("Impossibile inviare la richiesta al docente."));
		return;
	}
	appendStudentMessage(tr("Allegato"), tr("Richiesta inviata al docente: %1 (%2 byte). Resta in attesa finché non viene accettata.").arg(sender->fileName()).arg(sender->fileSize()));
	QTimer::singleShot(4 * 60 * 60 * 1000, this, [this, transferId]() {
		if (m_studentAttachmentSenders.contains(transferId) && !m_studentAcceptedAttachmentTransfers.contains(transferId))
		{
			if (m_worker) m_worker->sendFeatureMessageReply(FeatureMessage{m_chatFeature.uid(), Command::StudentAttachmentCancel}
				.addArgument(Argument::ConversationId, m_studentConversationId).addArgument(Argument::TransferId, transferId));
			m_studentAcceptedAttachmentTransfers.remove(transferId);
			m_studentAttachmentSenders.remove(transferId);
			m_studentAttachmentAwaitingChunkAcks.remove(transferId);
			m_studentAttachmentLastChunkSent.remove(transferId);
			appendStudentMessage(tr("Allegato"), tr("Richiesta scaduta: il docente non ha potuto avviare la ricezione entro quattro ore."));
		}
	});
}

void ClassroomChatFeaturePlugin::startNextQueuedStudentAttachment()
{
	while (m_masterStudentAttachmentComputers.size() < MaximumActiveAttachmentTransfers &&
		m_masterStudentAttachmentQueue.isEmpty() == false)
	{
		const auto transferId = m_masterStudentAttachmentQueue.takeFirst();
		const auto offerIt = m_masterQueuedStudentAttachmentOffers.find(transferId);
		if (offerIt == m_masterQueuedStudentAttachmentOffers.end())
		{
			continue;
		}
		const auto offer = FeatureMessage(offerIt.value());
		m_masterQueuedStudentAttachmentOffers.erase(offerIt);
		const auto computerName = m_masterQueuedStudentAttachmentComputers.take(transferId);
		const auto conversationId = offer.argument(Argument::ConversationId).toUuid();

		ComputerControlInterface::Pointer target;
		for (const auto& ci : std::as_const(m_masterComputerInterfaces))
		{
			if (ci && ci->computerName() == computerName)
			{
				target = ci;
				break;
			}
		}
		const bool allowed = target && !conversationId.isNull() &&
			m_masterConversationIds.value(computerName) == conversationId &&
			!m_masterChatGloballyDisabled &&
			!m_masterStudentChatDisabled.contains(computerName) &&
			!m_masterStudentWritingBlocked.contains(computerName) &&
			!m_masterStudentRepliesBlocked.contains(computerName) &&
			!m_masterSuspendedComputers.contains(computerName) &&
			!m_masterClosedComputers.contains(computerName);
		if (!allowed)
		{
			if (target)
			{
				target->sendFeatureMessage(FeatureMessage{m_chatFeature.uid(), Command::StudentAttachmentReject}
					.addArgument(Argument::ConversationId, conversationId)
					.addArgument(Argument::TransferId, transferId)
					.addArgument(Argument::Status, QStringLiteral("UNAVAILABLE")));
			}
			appendMasterMessage(computerName, tr("Allegato studente"),
				tr("Richiesta in coda rimossa: PC non disponibile o autorizzazioni revocate."));
			continue;
		}

		const auto result = m_masterAttachmentReceiver.begin(transferId,
			offer.argument(Argument::FileName).toString(),
			offer.argument(Argument::FileSize).toLongLong(),
			offer.argument(Argument::Sha256).toByteArray(),
			ClassroomChatAttachmentReceiver::Destination::StudentSubmissions, computerName);
		if (result != ClassroomChatAttachmentReceiver::Result::Success)
		{
			target->sendFeatureMessage(FeatureMessage{m_chatFeature.uid(), Command::StudentAttachmentReject}
				.addArgument(Argument::ConversationId, conversationId)
				.addArgument(Argument::TransferId, transferId)
				.addArgument(Argument::Status, QStringLiteral("RECEIVE_ERROR")));
			appendMasterMessage(computerName, tr("Allegato studente"),
				tr("Richiesta rifiutata: impossibile preparare la ricezione."));
			continue;
		}

		m_masterStudentAttachmentComputers.insert(transferId, computerName);
		target->sendFeatureMessage(FeatureMessage{m_chatFeature.uid(), Command::StudentAttachmentAccept}
			.addArgument(Argument::ConversationId, conversationId)
			.addArgument(Argument::TransferId, transferId)
			.addArgument(Argument::Status, QStringLiteral("ACCEPTED")));
		appendMasterMessage(computerName, tr("Allegato studente"),
			tr("Ricezione avviata: %1 (%2 byte).")
				.arg(offer.argument(Argument::FileName).toString())
				.arg(offer.argument(Argument::FileSize).toLongLong()));
	}
}


void ClassroomChatFeaturePlugin::sendNextStudentAttachmentChunk(const QUuid& transferId)
{
	const auto sender = m_studentAttachmentSenders.value(transferId);
	if (!sender || !m_worker || m_studentConversationId.isNull() || m_studentConversationSuspended ||
		m_studentChatGloballyDisabled || m_studentChatIndividuallyDisabled || m_studentWritingBlocked || m_studentRepliesBlocked) return;
	QByteArray data;
	quint32 chunkIndex = 0;
	bool lastChunk = false;
	if (!sender->readNextChunk(&data, &chunkIndex, &lastChunk))
	{
		m_worker->sendFeatureMessageReply(FeatureMessage{m_chatFeature.uid(), Command::StudentAttachmentCancel}
			.addArgument(Argument::ConversationId, m_studentConversationId).addArgument(Argument::TransferId, transferId));
		m_studentAcceptedAttachmentTransfers.remove(transferId);
		m_studentAttachmentSenders.remove(transferId);
		m_studentAttachmentAwaitingChunkAcks.remove(transferId);
		m_studentAttachmentLastChunkSent.remove(transferId);
		appendStudentMessage(tr("Allegato"), tr("Errore di lettura: %1").arg(sender->errorString()));
		return;
	}
	m_studentAttachmentAwaitingChunkAcks.insert(transferId, chunkIndex);
	if (lastChunk) m_studentAttachmentLastChunkSent.insert(transferId);
	m_worker->sendFeatureMessageReply(FeatureMessage{m_chatFeature.uid(), Command::StudentAttachmentChunk}
		.addArgument(Argument::ConversationId, m_studentConversationId).addArgument(Argument::TransferId, transferId)
		.addArgument(Argument::ChunkIndex, static_cast<int>(chunkIndex)).addArgument(Argument::Data, data));
	QTimer::singleShot(30000, this, [this, transferId, chunkIndex]() {
		if (!m_studentAttachmentAwaitingChunkAcks.contains(transferId) ||
			m_studentAttachmentAwaitingChunkAcks.value(transferId) != chunkIndex)
		{
			return;
		}
		if (m_worker)
		{
			m_worker->sendFeatureMessageReply(FeatureMessage{m_chatFeature.uid(), Command::StudentAttachmentCancel}
				.addArgument(Argument::ConversationId, m_studentConversationId)
				.addArgument(Argument::TransferId, transferId));
		}
		m_studentAcceptedAttachmentTransfers.remove(transferId);
		m_studentAttachmentSenders.remove(transferId);
		m_studentAttachmentAwaitingChunkAcks.remove(transferId);
		m_studentAttachmentLastChunkSent.remove(transferId);
		appendStudentMessage(tr("Allegato"), tr("Trasferimento interrotto: nessuna conferma ricevuta entro 30 secondi."));
	});
}

void ClassroomChatFeaturePlugin::sendStudentHelpRequest()
{
	if (m_studentInput == nullptr || m_worker == nullptr || m_studentChatGloballyDisabled || m_studentChatIndividuallyDisabled)
	{
		return;
	}

	auto text = boundedMessage(m_studentInput->text());
	if (text.isEmpty())
	{
		text = tr("Ho bisogno di aiuto.");
	}

	const auto requestId = QUuid::createUuid();
	FeatureMessage helpRequest{m_chatFeature.uid(), Command::StudentHelpRequest};
	helpRequest.addArgument(Argument::Text, text)
		.addArgument(Argument::Sender, QStringLiteral("Studente"))
		.addArgument(Argument::RequestId, requestId);

	m_studentHelpRequestIds.insert(requestId);
	if (persistStudentHelpRequestIds() == false)
	{
		m_studentHelpRequestIds.remove(requestId);
		return;
	}
	if (m_worker->sendFeatureMessageReply(helpRequest))
	{
		appendStudentMessage(tr("Richiesta di aiuto inviata"), text);
		m_studentInput->clear();
	}
	else
	{
		removeStudentHelpRequestId(requestId);
		appendStudentMessage(tr("Sistema"), tr("Impossibile inviare la richiesta di aiuto. Riprova."));
	}
}


void ClassroomChatFeaturePlugin::refreshAttachmentMonitor()
{
	if (m_masterAttachmentMonitor == nullptr)
	{
		return;
	}

	const auto now = QDateTime::currentMSecsSinceEpoch();
	QSet<QUuid> visibleTransfers;
	m_masterAttachmentMonitor->clear();

	const auto formatBytes = [](qint64 bytes) {
		const double value = static_cast<double>(qMax<qint64>(0, bytes));
		if (value >= 1024.0 * 1024.0 * 1024.0)
			return QStringLiteral("%1 GB").arg(value / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
		if (value >= 1024.0 * 1024.0)
			return QStringLiteral("%1 MB").arg(value / (1024.0 * 1024.0), 0, 'f', 1);
		if (value >= 1024.0)
			return QStringLiteral("%1 KB").arg(value / 1024.0, 0, 'f', 0);
		return QStringLiteral("%1 B").arg(static_cast<qint64>(value));
	};
	const auto formatDuration = [](qint64 seconds) {
		seconds = qMax<qint64>(0, seconds);
		const auto hours = seconds / 3600;
		const auto minutes = (seconds % 3600) / 60;
		const auto remainder = seconds % 60;
		return hours > 0
			? QStringLiteral("%1:%2:%3").arg(hours, 2, 10, QLatin1Char('0')).arg(minutes, 2, 10, QLatin1Char('0')).arg(remainder, 2, 10, QLatin1Char('0'))
			: QStringLiteral("%1:%2").arg(minutes, 2, 10, QLatin1Char('0')).arg(remainder, 2, 10, QLatin1Char('0'));
	};
	const auto addActiveRow = [this, now, &visibleTransfers, &formatBytes, &formatDuration]
		(const QUuid& transferId, const QString& computerName, const QString& fileName, qint64 bytes, qint64 total) {
		if (transferId.isNull() || total <= 0 || bytes < 0)
		{
			return;
		}
		visibleTransfers.insert(transferId);
		auto sample = m_masterAttachmentProgressSamples.value(transferId);
		if (sample.timestampMs > 0 && now > sample.timestampMs && bytes >= sample.bytes)
		{
			const auto elapsedMs = now - sample.timestampMs;
			sample.bytesPerSecond = static_cast<double>(bytes - sample.bytes) * 1000.0 / static_cast<double>(elapsedMs);
		}
		else if (sample.timestampMs == 0)
		{
			sample.bytesPerSecond = 0.0;
		}
		sample.bytes = bytes;
		sample.timestampMs = now;
		m_masterAttachmentProgressSamples.insert(transferId, sample);

		const auto percent = qBound(0, static_cast<int>((static_cast<double>(bytes) * 100.0) / static_cast<double>(total)), 100);
		const auto speed = sample.bytesPerSecond;
		const auto speedText = speed >= 1024.0 * 1024.0
			? QStringLiteral("%1 MB/s").arg(speed / (1024.0 * 1024.0), 0, 'f', 2)
			: QStringLiteral("%1 KB/s").arg(speed / 1024.0, 0, 'f', 0);
		const auto etaText = speed > 1.0
			? formatDuration(static_cast<qint64>((total - bytes) / speed))
			: QStringLiteral("—");
		const auto displayName = fileName.isEmpty() ? tr("allegato") : fileName;
		m_masterAttachmentMonitor->addItem(
			QStringLiteral("%1 · %2\n%3% · %4 / %5\n%6 · ETA %7")
				.arg(computerName, displayName)
				.arg(percent)
				.arg(formatBytes(bytes), formatBytes(total))
				.arg(speedText, etaText));
	};

	for (auto it = m_masterAttachmentSenders.cbegin(); it != m_masterAttachmentSenders.cend(); ++it)
	{
		const auto sender = it.value();
		if (sender)
		{
			addActiveRow(it.key(), tr("Invio → %1").arg(m_masterAttachmentComputers.value(it.key())),
				sender->fileName(), sender->bytesRead(), sender->fileSize());
		}
	}
	for (auto it = m_masterStudentAttachmentComputers.cbegin(); it != m_masterStudentAttachmentComputers.cend(); ++it)
	{
		const auto transferId = it.key();
		addActiveRow(transferId, tr("Ricezione ← %1").arg(it.value()), QString(),
			m_masterAttachmentReceiver.receivedSize(transferId),
			m_masterAttachmentReceiver.expectedSize(transferId));
	}

	for (int index = 0; index < m_masterStudentAttachmentQueue.size(); ++index)
	{
		const auto transferId = m_masterStudentAttachmentQueue.at(index);
		const auto offerIt = m_masterQueuedStudentAttachmentOffers.constFind(transferId);
		if (offerIt == m_masterQueuedStudentAttachmentOffers.cend())
		{
			continue;
		}
		visibleTransfers.insert(transferId);
		const auto computerName = m_masterQueuedStudentAttachmentComputers.value(transferId);
		const auto fileName = offerIt.value().argument(Argument::FileName).toString();
		const auto total = offerIt.value().argument(Argument::FileSize).toLongLong();
		m_masterAttachmentMonitor->addItem(
			tr("IN CODA #%1 · %2\n%3 · %4")
				.arg(index + 1).arg(computerName, fileName, formatBytes(total)));
	}

	for (auto it = m_masterAttachmentProgressSamples.begin(); it != m_masterAttachmentProgressSamples.end();)
	{
		if (!visibleTransfers.contains(it.key()))
			it = m_masterAttachmentProgressSamples.erase(it);
		else
			++it;
	}

	if (m_masterAttachmentMonitor->count() == 0)
	{
		m_masterAttachmentMonitor->addItem(tr("Nessun trasferimento attivo o in coda."));
	}
}


void ClassroomChatFeaturePlugin::appendMasterMessage(const QString& computerName, const QString& sender,
													 const QString& text, const QUuid& deliveryMessageId,
													 const QString& deliveryStatus)
{
	auto& history = m_masterStudentTranscripts[computerName];
	const auto timestamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
	auto line = QStringLiteral("[%1] [%2] %3").arg(timestamp, sender, text);
	if (!deliveryMessageId.isNull() &&
		(deliveryStatus == QStringLiteral("S") || deliveryStatus == QStringLiteral("R") ||
		 deliveryStatus == QStringLiteral("F")))
	{
		line += QChar(0x1e) + QStringLiteral("CCDELIVERY:%1:%2")
			.arg(deliveryMessageId.toString(QUuid::WithoutBraces), deliveryStatus);
	}
	history.append(line);
	while (history.size() > 500)
	{
		history.removeFirst();
	}

	// Once the teacher clears a chat window, keep only subsequent live entries
	// visible there. The complete transcript above remains persisted unchanged.
	if (m_masterLiveTranscriptsAfterClear.contains(computerName))
	{
		auto& visibleMessages = m_masterLiveTranscriptsAfterClear[computerName];
		visibleMessages.append(history.last());
		while (visibleMessages.size() > 500)
		{
			visibleMessages.removeFirst();
		}
	}

	// Persist each computer's transcript independently; never store connection
	// tokens, conversation identifiers, or other authentication context.
	QVariantMap savedHistories;
	for (auto it = m_masterStudentTranscripts.cbegin(); it != m_masterStudentTranscripts.cend(); ++it)
	{
		savedHistories.insert(it.key(), it.value());
	}
	QSettings settings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-ClassroomChat"));
	settings.setValue(QStringLiteral("classroomChat/masterHistory"), savedHistories);
	settings.sync();
	if (settings.status() != QSettings::NoError)
	{
		qWarning() << "Classroom Chat: unable to persist teacher transcript settings.";
	}
	refreshMasterTranscript();
}


void ClassroomChatFeaturePlugin::updateMasterMessageDeliveryStatus(const QString& computerName,
																	const QUuid& messageId,
																	const QString& deliveryStatus)
{
	if (computerName.isEmpty() || messageId.isNull() ||
		(deliveryStatus != QStringLiteral("R") && deliveryStatus != QStringLiteral("F")))
	{
		return;
	}

	const auto marker = QChar(0x1e) + QStringLiteral("CCDELIVERY:%1:")
		.arg(messageId.toString(QUuid::WithoutBraces));
	bool changed = false;
	auto updateLines = [&marker, &deliveryStatus, &changed](QStringList& lines) {
		for (auto& line : lines)
		{
			const auto markerPosition = line.indexOf(marker);
			if (markerPosition >= 0)
			{
				line = line.left(markerPosition) + marker + deliveryStatus;
				changed = true;
			}
		}
	};

	updateLines(m_masterStudentTranscripts[computerName]);
	if (m_masterLiveTranscriptsAfterClear.contains(computerName))
	{
		updateLines(m_masterLiveTranscriptsAfterClear[computerName]);
	}
	if (!changed)
	{
		return;
	}

	QVariantMap savedHistories;
	for (auto it = m_masterStudentTranscripts.cbegin(); it != m_masterStudentTranscripts.cend(); ++it)
	{
		savedHistories.insert(it.key(), it.value());
	}
	QSettings settings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-ClassroomChat"));
	settings.setValue(QStringLiteral("classroomChat/masterHistory"), savedHistories);
	settings.sync();
	if (settings.status() != QSettings::NoError)
	{
		qWarning() << "Classroom Chat: unable to persist delivery indicator state.";
	}
	refreshMasterTranscript();
}


void ClassroomChatFeaturePlugin::refreshMasterTranscript()
{
	if (m_masterTranscript == nullptr)
	{
		return;
	}

	const auto selectedComputer = m_masterStudentSelector
		? m_masterStudentSelector->currentData().toString() : QString();
	QStringList lines;
	if (selectedComputer == QStringLiteral("__all_selected__") || selectedComputer.isEmpty())
	{
		// The class view is a single chronological stream. Keep each student's
		// messages tagged with the originating computer so no conversation is
		// hidden inside a separate block at the bottom of the transcript.
		lines.append(m_masterLiveTranscriptsAfterClear.contains(QStringLiteral("__system__"))
			? m_masterLiveTranscriptsAfterClear.value(QStringLiteral("__system__"))
			: m_masterStudentTranscripts.value(QStringLiteral("__system__")));
		QList<QPair<QString, QString>> aggregateEntries;
		for (auto it = m_masterStudentTranscripts.cbegin(); it != m_masterStudentTranscripts.cend(); ++it)
		{
			if (it.key() == QStringLiteral("__system__") || it.value().isEmpty())
			{
				continue;
			}
			const auto visibleEntries = m_masterLiveTranscriptsAfterClear.contains(it.key())
				? m_masterLiveTranscriptsAfterClear.value(it.key()) : it.value();
			for (const auto& entry : visibleEntries)
			{
				if (entry.startsWith(QLatin1Char('[')) && entry.size() >= 21)
				{
					const auto timestamp = entry.mid(1, 19);
					aggregateEntries.append(qMakePair(timestamp,
						QStringLiteral("%1 [%2]%3").arg(entry.left(21), it.key(), entry.mid(21))));
				}
				else
				{
					aggregateEntries.append(qMakePair(QString(), QStringLiteral("[%1] %2").arg(it.key(), entry)));
				}
			}
		}
		std::stable_sort(aggregateEntries.begin(), aggregateEntries.end(),
			[](const QPair<QString, QString>& left, const QPair<QString, QString>& right) {
				if (left.first.isEmpty()) return false;
				if (right.first.isEmpty()) return true;
				return left.first < right.first;
			});
		for (const auto& entry : std::as_const(aggregateEntries))
		{
			lines.append(entry.second);
		}
	}
	else
	{
		lines = m_masterLiveTranscriptsAfterClear.contains(selectedComputer)
			? m_masterLiveTranscriptsAfterClear.value(selectedComputer)
			: m_masterStudentTranscripts.value(selectedComputer);
	}
	const auto searchText = m_masterHistorySearch ? m_masterHistorySearch->text().trimmed() : QString();
	const auto dateText = m_masterHistoryDate ? m_masterHistoryDate->text().trimmed() : QString();
	if (dateText.isEmpty() == false)
	{
		const auto parsedDate = QDate::fromString(dateText, Qt::ISODate);
		if (parsedDate.isValid() == false || parsedDate.toString(Qt::ISODate) != dateText)
		{
			m_masterTranscript->setPlainText(tr("Data non valida. Usa il formato AAAA-MM-GG."));
			return;
		}
	}

	if (searchText.isEmpty() == false || dateText.isEmpty() == false)
	{
		QStringList filteredLines;
		QString currentSection;
		QStringList sectionLines;
		bool sectionMatchesSearch = false;
		auto appendSection = [&]() {
			if (sectionLines.isEmpty())
			{
				return;
			}
			if (sectionMatchesSearch)
			{
				for (const auto& sectionLine : std::as_const(sectionLines))
				{
					if (dateText.isEmpty() || sectionLine.startsWith(QStringLiteral("[%1]").arg(dateText)))
					{
						filteredLines.append(sectionLine);
					}
				}
			}
			sectionLines.clear();
			sectionMatchesSearch = false;
		};

		for (const auto& line : std::as_const(lines))
		{
			if (line.startsWith(QStringLiteral("===== ")))
			{
				appendSection();
				currentSection = line;
				sectionLines.append(line);
				sectionMatchesSearch = searchText.isEmpty() ||
					line.contains(searchText, Qt::CaseInsensitive);
				continue;
			}

			sectionLines.append(line);
			if (searchText.isEmpty() == false && line.contains(searchText, Qt::CaseInsensitive))
			{
				sectionMatchesSearch = true;
			}
		}
		appendSection();

		// When viewing one student's transcript there is no section header.
		// Filter its message rows directly, while preserving the original order.
		if (currentSection.isEmpty())
		{
			filteredLines.clear();
			for (const auto& line : std::as_const(lines))
			{
				const bool matchesDate = dateText.isEmpty() ||
					line.startsWith(QStringLiteral("[%1]").arg(dateText));
				const bool matchesText = searchText.isEmpty() ||
					line.contains(searchText, Qt::CaseInsensitive);
				if (matchesDate && matchesText)
				{
					filteredLines.append(line);
				}
			}
		}
		lines = filteredLines;
	}
	QStringList htmlLines;
	const QString deliveryMarkerPrefix = QString(QChar(0x1e)) + QStringLiteral("CCDELIVERY:");
	for (const auto& line : std::as_const(lines))
	{
		// Hide the old standalone delivery rows from transcripts saved by earlier builds.
		if (line.contains(QStringLiteral("RICHIESTA DI AIUTO"), Qt::CaseInsensitive) ||
			line.contains(QStringLiteral("] [Consegna] Inviato")) ||
			line.contains(QStringLiteral("] [Consegna] Ricevuto")))
		{
			continue;
		}

		const auto markerPosition = line.indexOf(deliveryMarkerPrefix);
		const auto visibleText = markerPosition >= 0 ? line.left(markerPosition) : line;
		auto htmlLine = visibleText.toHtmlEscaped();
		if (markerPosition >= 0)
		{
			const auto markerData = line.mid(markerPosition + deliveryMarkerPrefix.size());
			const auto status = markerData.section(QLatin1Char(':'), 1, 1);
			if (status == QStringLiteral("S"))
			{
				htmlLine += QStringLiteral(" <span title='%1' style='color:#1E88E5;font-size:10pt;'>●</span>")
					.arg(tr("Inviato"));
			}
			else if (status == QStringLiteral("R"))
			{
				htmlLine += QStringLiteral(" <span title='%1' style='color:#1E88E5;font-size:10pt;'>●</span>")
					.arg(tr("Inviato"));
				htmlLine += QStringLiteral("<span title='%1' style='color:#2EAD62;font-size:10pt;'>●</span>")
					.arg(tr("Ricevuto"));
			}
			else if (status == QStringLiteral("F"))
			{
				htmlLine += QStringLiteral(" <span title='%1' style='color:#1E88E5;font-size:10pt;'>●</span>")
					.arg(tr("Inviato"));
				htmlLine += QStringLiteral("<span title='%1' style='color:#D64545;font-size:10pt;'>●</span>")
					.arg(tr("Non consegnato"));
			}
		}
		htmlLines.append(htmlLine);
	}
	m_masterTranscript->setHtml(htmlLines.join(QStringLiteral("<br/>")));
	m_masterTranscript->setToolTip(tr("Pallino blu: messaggio inviato. Pallino verde: messaggio ricevuto dallo studente."));
	m_masterTranscript->moveCursor(QTextCursor::End);

	const bool broadcastSelected = selectedComputer == QStringLiteral("__all_selected__");
	const bool rosterSelection = selectedComputer == QStringLiteral("__roster_selected__");
	const bool singleStudentSelected = selectedComputer.isEmpty() == false &&
		broadcastSelected == false && rosterSelection == false;
	bool rosterHasActiveTarget = false;
	if (rosterSelection && m_masterRoster)
	{
		for (const auto* item : m_masterRoster->selectedItems())
		{
			if (item == nullptr) continue;
			const auto computerName = item->data(Qt::UserRole).toString();
			if (!computerName.isEmpty() && !m_masterConversationIds.value(computerName).isNull() &&
				!m_masterStudentChatDisabled.contains(computerName) &&
				!m_masterTeacherMessagesBlocked.contains(computerName) &&
				!m_masterSuspendedComputers.contains(computerName) &&
				!m_masterClosedComputers.contains(computerName))
			{
				rosterHasActiveTarget = true;
				break;
			}
		}
	}
	bool broadcastHasActiveTarget = false;
	if (broadcastSelected)
	{
		for (const auto& computerName : m_masterConversationIds.keys())
		{
			if (!m_masterConversationIds.value(computerName).isNull() &&
				!m_masterStudentChatDisabled.contains(computerName) &&
				!m_masterTeacherMessagesBlocked.contains(computerName) &&
				!m_masterSuspendedComputers.contains(computerName) &&
				!m_masterClosedComputers.contains(computerName))
			{
				broadcastHasActiveTarget = true;
				break;
			}
		}
	}
	const bool closed = singleStudentSelected && m_masterClosedComputers.contains(selectedComputer);
	const bool suspended = singleStudentSelected && m_masterSuspendedComputers.contains(selectedComputer);
	const bool individualChatDisabled = singleStudentSelected && m_masterStudentChatDisabled.contains(selectedComputer);
	if (m_masterPauseButton)
	{
		m_masterPauseButton->setEnabled(singleStudentSelected && suspended == false && closed == false);
	}
	if (m_masterResumeButton)
	{
		m_masterResumeButton->setEnabled(singleStudentSelected && suspended && closed == false);
	}
	if (m_masterCloseButton)
	{
		m_masterCloseButton->setEnabled(singleStudentSelected && closed == false);
	}
	if (m_masterReopenButton)
	{
		m_masterReopenButton->setEnabled(singleStudentSelected && closed);
	}
	const bool teacherMessagesBlocked = singleStudentSelected && m_masterTeacherMessagesBlocked.contains(selectedComputer);
	const bool hasSendTarget = broadcastHasActiveTarget || rosterHasActiveTarget ||
		(singleStudentSelected && suspended == false && closed == false && teacherMessagesBlocked == false);
	if (m_masterInput)
	{
		m_masterInput->setEnabled(m_masterChatGloballyDisabled == false && individualChatDisabled == false && hasSendTarget);
	}
	if (m_masterSendButton)
	{
		m_masterSendButton->setEnabled(m_masterChatGloballyDisabled == false && individualChatDisabled == false && hasSendTarget);
	}
	if (m_masterExportButton)
	{
		m_masterExportButton->setEnabled(singleStudentSelected && m_masterStudentTranscripts.value(selectedComputer).isEmpty() == false);
	}
	if (m_masterClearTranscriptButton)
	{
		m_masterClearTranscriptButton->setEnabled(singleStudentSelected || broadcastSelected);
	}
	if (m_masterShowHistoryButton)
	{
		bool hasClearedHistory = false;
		bool hasSavedHistory = false;
		if (broadcastSelected)
		{
			hasClearedHistory = !m_masterLiveTranscriptsAfterClear.isEmpty();
			for (auto it = m_masterStudentTranscripts.cbegin(); it != m_masterStudentTranscripts.cend(); ++it)
			{
				if (it.key() != QStringLiteral("__system__") && !it.value().isEmpty())
				{
					hasSavedHistory = true;
					break;
				}
			}
		}
		else if (singleStudentSelected)
		{
			hasClearedHistory = m_masterLiveTranscriptsAfterClear.contains(selectedComputer);
			hasSavedHistory = !m_masterStudentTranscripts.value(selectedComputer).isEmpty();
		}
		m_masterShowHistoryButton->setEnabled((singleStudentSelected || broadcastSelected) &&
			(hasClearedHistory || hasSavedHistory));
	}
}


void ClassroomChatFeaturePlugin::exportMasterTranscript()
{
	if (m_masterStudentSelector == nullptr || m_masterDialog == nullptr)
	{
		return;
	}

	const auto computerName = m_masterStudentSelector->currentData().toString();
	if (computerName.isEmpty() || computerName.startsWith(QStringLiteral("__")))
	{
		QMessageBox::information(m_masterDialog, tr("Esporta conversazione"),
			tr("Seleziona un singolo studente prima di esportare la conversazione."));
		return;
	}

	const auto history = m_masterStudentTranscripts.value(computerName);
	if (history.isEmpty())
	{
		QMessageBox::information(m_masterDialog, tr("Esporta conversazione"),
			tr("Non ci sono messaggi da esportare per questo studente."));
		return;
	}

	const auto defaultName = QStringLiteral("ClassroomChat_%1_%2.txt")
		.arg(computerName, QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd_HHmmss")));
	const auto path = QFileDialog::getSaveFileName(m_masterDialog, tr("Esporta conversazione"),
		defaultName, tr("File di testo (*.txt)"));
	if (path.isEmpty())
	{
		return;
	}

	QFile file(path);
	if (file.open(QIODevice::WriteOnly | QIODevice::Text) == false)
	{
		QMessageBox::warning(m_masterDialog, tr("Esportazione non riuscita"),
			tr("Impossibile creare il file: %1").arg(file.errorString()));
		return;
	}

	const auto exportedAt = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
	QStringList document{
		tr("Conversazione Classroom Chat"),
		tr("Computer: %1").arg(computerName),
		tr("Esportata il: %1").arg(exportedAt),
		QString()
	};
	auto exportedHistory = history;
	const auto deliveryMarkerPrefix = QString(QChar(0x1e)) + QStringLiteral("CCDELIVERY:");
	for (auto& line : exportedHistory)
	{
		const auto markerPosition = line.indexOf(deliveryMarkerPrefix);
		if (markerPosition >= 0)
		{
			line.truncate(markerPosition);
		}
	}
	document.append(exportedHistory);
	if (file.write(document.join(QLatin1Char('\n')).toUtf8()) < 0)
	{
		QMessageBox::warning(m_masterDialog, tr("Esportazione non riuscita"),
			tr("Errore durante la scrittura del file: %1").arg(file.errorString()));
		return;
	}
	QMessageBox::information(m_masterDialog, tr("Esportazione completata"),
		tr("La conversazione di %1 è stata esportata.").arg(computerName));
}


bool ClassroomChatFeaturePlugin::persistMasterConversationAdministration()
{
	QSettings settings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-ClassroomChat"));
	settings.setValue(QStringLiteral("classroomChat/masterSuspendedComputers"),
		QStringList(m_masterSuspendedComputers.begin(), m_masterSuspendedComputers.end()));
	settings.setValue(QStringLiteral("classroomChat/masterClosedComputers"),
		QStringList(m_masterClosedComputers.begin(), m_masterClosedComputers.end()));
	settings.sync();
	if (settings.status() != QSettings::NoError)
	{
		qWarning() << "Classroom Chat: unable to persist conversation administration state.";
		return false;
	}
	return true;
}


void ClassroomChatFeaturePlugin::setMasterConversationSuspended(bool suspended)
{
	if (m_masterStudentSelector == nullptr)
	{
		return;
	}

	const auto computerName = m_masterStudentSelector->currentData().toString();
	const auto conversationId = m_masterConversationIds.value(computerName);
	if (computerName.isEmpty() || computerName.startsWith(QStringLiteral("__")) || conversationId.isNull())
	{
		return;
	}

	const auto previousSuspended = m_masterSuspendedComputers;
	if (suspended)
	{
		m_masterSuspendedComputers.insert(computerName);
	}
	else
	{
		m_masterSuspendedComputers.remove(computerName);
	}
	if (!persistMasterConversationAdministration())
	{
		m_masterSuspendedComputers = previousSuspended;
		if (m_masterDialog)
		{
			QMessageBox::warning(m_masterDialog, tr("Classroom Chat"),
				tr("Impossibile salvare lo stato di sospensione della conversazione."));
		}
		return;
	}

	for (const auto& controlInterface : std::as_const(m_masterComputerInterfaces))
	{
		if (controlInterface && controlInterface->computerName() == computerName)
		{
			controlInterface->sendFeatureMessage(FeatureMessage{m_chatFeature.uid(),
				suspended ? Command::PauseConversation : Command::ResumeConversation}
				.addArgument(Argument::ConversationId, conversationId)
				.addArgument(Argument::Status, QStringLiteral("MANUAL")));
			break;
		}
	}
	refreshClassroomChatRoster(m_masterRoster, m_masterStudentChatDisabled, m_masterStudentWritingBlocked,
		m_masterStudentRepliesBlocked, m_masterTeacherMessagesBlocked, m_masterSuspendedComputers, m_masterClosedComputers);
	refreshMasterTranscript();
}


void ClassroomChatFeaturePlugin::setMasterConversationClosed(bool closed)
{
	if (m_masterStudentSelector == nullptr)
	{
		return;
	}

	const auto computerName = m_masterStudentSelector->currentData().toString();
	if (computerName.isEmpty() || computerName.startsWith(QStringLiteral("__")))
	{
		return;
	}

	const auto isClosed = m_masterClosedComputers.contains(computerName);
	if (isClosed == closed)
	{
		return;
	}

	const auto previousSuspended = m_masterSuspendedComputers;
	const auto previousClosed = m_masterClosedComputers;
	QUuid conversationId = m_masterConversationIds.value(computerName);

	if (closed)
	{
		if (conversationId.isNull()) return;
		m_masterClosedComputers.insert(computerName);
		m_masterSuspendedComputers.remove(computerName);
	}
	else
	{
		conversationId = QUuid::createUuid();
		m_masterClosedComputers.remove(computerName);
		m_masterSuspendedComputers.remove(computerName);
	}

	if (!persistMasterConversationAdministration())
	{
		m_masterSuspendedComputers = previousSuspended;
		m_masterClosedComputers = previousClosed;
		if (m_masterDialog)
		{
			QMessageBox::warning(m_masterDialog, tr("Classroom Chat"),
				tr("Impossibile salvare lo stato della conversazione."));
		}
		return;
	}

	if (!closed)
	{
		m_masterConversationIds.insert(computerName, conversationId);
	}

	for (const auto& controlInterface : std::as_const(m_masterComputerInterfaces))
	{
		if (!controlInterface || controlInterface->computerName() != computerName) continue;
		controlInterface->sendFeatureMessage(FeatureMessage{m_chatFeature.uid(),
			closed ? Command::CloseConversation : Command::OpenConversation}
			.addArgument(Argument::ConversationId, conversationId)
			.addArgument(Argument::Sender, QStringLiteral("Docente")));
		break;
	}

	appendMasterMessage(computerName, tr("Sistema"), closed
		? tr("Conversazione chiusa dal docente.")
		: tr("Conversazione riaperta dal docente."));
	refreshClassroomChatRoster(m_masterRoster, m_masterStudentChatDisabled, m_masterStudentWritingBlocked,
		m_masterStudentRepliesBlocked, m_masterTeacherMessagesBlocked, m_masterSuspendedComputers, m_masterClosedComputers);
	refreshMasterTranscript();
}


bool ClassroomChatFeaturePlugin::addMasterHelpRequest(const QString& computerName, const QString& text, const QUuid& requestId)
{
	if (computerName.isEmpty() || text.isEmpty() || requestId.isNull())
	{
		return false;
	}
	// A retransmitted request may already exist in memory after a previous
	// settings write failed. Retry persistence before acknowledging it.
	if (m_masterHelpRequestDetails.contains(requestId))
	{
		return persistMasterHelpRequests();
	}
	// Never evict another request to make room: the server retains and retries
	// requests until this Master can persist them. UUIDs are the stable identity.
	if (m_masterHelpRequestDetails.size() >= MaximumPendingHelpRequests)
	{
		return false;
	}
	m_masterHelpRequestDetails.insert(requestId, qMakePair(computerName, text));
	if (m_masterHelpQueue)
	{
		auto item = new QListWidgetItem(QStringLiteral("[%1] %2 — %3").arg(tr("IN ATTESA"), computerName, text), m_masterHelpQueue);
		item->setData(Qt::UserRole + 3, requestId);
		item->setData(Qt::UserRole, computerName);
		item->setData(Qt::UserRole + 1, text);
		item->setData(Qt::UserRole + 2, tr("IN ATTESA"));
		item->setToolTip(text);
	}
	m_masterHelpRequestStatuses.insert(requestId, tr("IN ATTESA"));
	return persistMasterHelpRequests();
}


bool ClassroomChatFeaturePlugin::persistMasterHelpRequests()
{
	QVariantMap savedRequests;
	for (auto it = m_masterHelpRequestDetails.cbegin(); it != m_masterHelpRequestDetails.cend(); ++it)
	{
		QVariantMap request;
		request.insert(QStringLiteral("computer"), it.value().first);
		request.insert(QStringLiteral("text"), it.value().second);
		request.insert(QStringLiteral("status"), m_masterHelpRequestStatuses.value(it.key(), tr("IN ATTESA")));
		savedRequests.insert(it.key().toString(QUuid::WithoutBraces), request);
	}
	QSettings settings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-ClassroomChat"));
	settings.setValue(QStringLiteral("classroomChat/masterHelpRequests"), savedRequests);
	settings.sync();
	if (settings.status() != QSettings::NoError)
	{
		qWarning() << "Classroom Chat: unable to persist teacher help requests.";
		return false;
	}
	return true;
}


void ClassroomChatFeaturePlugin::updateSelectedHelpRequestStatus(const QString& status)
{
	if (m_masterHelpQueue == nullptr)
	{
		return;
	}

	auto item = m_masterHelpQueue->currentItem();
	if (item == nullptr)
	{
		return;
	}

	const auto computerName = item->data(Qt::UserRole).toString();
	const auto requestText = item->data(Qt::UserRole + 1).toString();
	const auto requestId = item->data(Qt::UserRole + 3).toUuid();
	if (computerName.isEmpty() || requestText.isEmpty() || requestId.isNull())
	{
		return;
	}
	const auto previousStatus = m_masterHelpRequestStatuses.value(requestId, tr("IN ATTESA"));
	m_masterHelpRequestStatuses.insert(requestId, status);
	if (persistMasterHelpRequests() == false)
	{
		m_masterHelpRequestStatuses.insert(requestId, previousStatus);
		qWarning() << "Classroom Chat: help request status was not changed because persistence failed.";
		return;
	}

	item->setData(Qt::UserRole + 2, status);
	item->setText(QStringLiteral("[%1] %2 — %3").arg(status, computerName, requestText));
	item->setToolTip(QStringLiteral("%1\\n%2 — %3").arg(status, computerName, requestText));

	for (const auto& controlInterface : std::as_const(m_masterComputerInterfaces))
	{
		if (controlInterface && controlInterface->computerName() == computerName)
		{
			controlInterface->sendFeatureMessage(FeatureMessage{m_chatFeature.uid(), Command::HelpRequestStatus}
				.addArgument(Argument::RequestId, requestId)
				.addArgument(Argument::Status, status));
			break;
		}
	}
}


bool ClassroomChatFeaturePlugin::removeStudentHelpRequestId(const QUuid& requestId)
{
	if (requestId.isNull() || m_studentHelpRequestIds.contains(requestId) == false)
	{
		return true;
	}

	m_studentHelpRequestIds.remove(requestId);
	if (persistStudentHelpRequestIds())
	{
		return true;
	}

	// Keep the in-memory state consistent with disk if the rollback cannot be saved.
	m_studentHelpRequestIds.insert(requestId);
	qWarning() << "Classroom Chat: unable to roll back an unsent help request identifier.";
	return false;
}


bool ClassroomChatFeaturePlugin::persistStudentHelpRequestIds()
{
	QStringList savedIds;
	for (const auto& requestId : std::as_const(m_studentHelpRequestIds))
	{
		if (requestId.isNull() == false)
		{
			savedIds.append(requestId.toString(QUuid::WithoutBraces));
		}
	}
	QSettings settings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-ClassroomChat"));
	settings.setValue(studentHelpRequestIdsSettingsKey(), savedIds);
	settings.sync();
	if (settings.status() != QSettings::NoError)
	{
		qWarning() << "Classroom Chat: unable to persist student help request identifiers.";
		return false;
	}
	return true;
}


void ClassroomChatFeaturePlugin::appendStudentMessage(const QString& sender, const QString& text,
													 const QUuid& deliveryMessageId, const QString& deliveryStatus)
{
	QSettings settings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-ClassroomChat"));
	auto history = settings.value(studentHistorySettingsKey()).toStringList();
	const auto timestamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
	auto entry = formatChatHistoryEntry(timestamp, sender, text);
	if (!deliveryMessageId.isNull() && (deliveryStatus == QStringLiteral("S") ||
		deliveryStatus == QStringLiteral("R") || deliveryStatus == QStringLiteral("F")))
		entry += QChar(0x1e) + QStringLiteral("CCDELIVERY:%1:%2").arg(deliveryMessageId.toString(QUuid::WithoutBraces), deliveryStatus);
	history.append(entry);
	while (history.size() > 500)
	{
		history.removeFirst();
		if (m_studentTranscriptHiddenHistoryEntries > 0)
		{
			--m_studentTranscriptHiddenHistoryEntries;
		}
	}
	// The view-only clear action hides only entries that existed at that moment.
	// Clamp the boundary so a newly appended message can never remain hidden if
	// the stored history changed between the clear and this append.
	if (!history.isEmpty())
	{
		m_studentTranscriptHiddenHistoryEntries =
			qBound(0, m_studentTranscriptHiddenHistoryEntries, history.size() - 1);
	}
	settings.setValue(studentHistorySettingsKey(), history);
	settings.sync();
	if (settings.status() != QSettings::NoError) qWarning() << "Classroom Chat: unable to persist student transcript settings.";
	refreshStudentTranscript();
}


void ClassroomChatFeaturePlugin::refreshStudentTranscript()
{
	if (m_studentTranscript == nullptr) return;
	QSettings settings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-ClassroomChat"));
	const auto history = settings.value(studentHistorySettingsKey()).toStringList();
	const QString markerPrefix = QString(QChar(0x1e)) + QStringLiteral("CCDELIVERY:");
	QStringList htmlLines;
	const int firstVisibleEntry = qBound(0, m_studentTranscriptHiddenHistoryEntries, history.size());
	for (int historyIndex = firstVisibleEntry; historyIndex < history.size(); ++historyIndex)
	{
		const auto& line = history.at(historyIndex);
		if (line.contains(QStringLiteral("Richiesta di aiuto inviata"), Qt::CaseInsensitive) ||
			line.contains(QStringLiteral("] [Consegna] Inviato")) ||
			line.contains(QStringLiteral("] [Consegna] Ricevuto dal docente")) ||
			line.contains(QStringLiteral("] [Consegna] Non consegnato"))) continue;
		const auto markerPosition = line.indexOf(markerPrefix);
		const auto visibleText = markerPosition >= 0 ? line.left(markerPosition) : line;
		auto htmlLine = visibleText.toHtmlEscaped();
		if (markerPosition >= 0)
		{
			const auto markerData = line.mid(markerPosition + markerPrefix.size());
			const auto status = markerData.section(QLatin1Char(':'), 1, 1);
			if (status == QStringLiteral("S") || status == QStringLiteral("R") || status == QStringLiteral("F"))
				htmlLine += QStringLiteral(" <span title='%1' style='color:#1E88E5;font-size:10pt;'>●</span>").arg(tr("Inviato"));
			if (status == QStringLiteral("R"))
				htmlLine += QStringLiteral("<span title='%1' style='color:#2EAD62;font-size:10pt;'>●</span>").arg(tr("Ricevuto dal docente"));
			else if (status == QStringLiteral("F"))
				htmlLine += QStringLiteral("<span title='%1' style='color:#D64545;font-size:10pt;'>●</span>").arg(tr("Non consegnato"));
		}
		htmlLines.append(htmlLine);
	}
	m_studentTranscript->setHtml(htmlLines.join(QStringLiteral("<br/>")));
	m_studentTranscript->setToolTip(tr("Pallino blu: messaggio inviato. Pallino verde: messaggio ricevuto."));
	m_studentTranscript->moveCursor(QTextCursor::End);
}


void ClassroomChatFeaturePlugin::updateStudentMessageDeliveryStatus(const QUuid& messageId, const QString& deliveryStatus)
{
	if (messageId.isNull() || (deliveryStatus != QStringLiteral("R") && deliveryStatus != QStringLiteral("F"))) return;
	QSettings settings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-ClassroomChat"));
	auto history = settings.value(studentHistorySettingsKey()).toStringList();
	const QString marker = QString(QChar(0x1e)) + QStringLiteral("CCDELIVERY:%1:").arg(messageId.toString(QUuid::WithoutBraces));
	bool changed = false;
	for (auto& line : history)
	{
		const auto position = line.indexOf(marker);
		if (position >= 0) { line = line.left(position) + marker + deliveryStatus; changed = true; }
	}
	if (changed)
	{
		settings.setValue(studentHistorySettingsKey(), history);
		settings.sync();
		refreshStudentTranscript();
	}
}


void ClassroomChatFeaturePlugin::showStudentDialog()
{
	if (m_studentDialog)
	{
		m_studentDialog->show();
		return;
	}

	auto dialog = new StudentChatDialog;
	dialog->setWindowTitle(tr("Veyon Plus - Chat dello studente"));
	dialog->setMinimumSize(420, 300);
	dialog->setWindowFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowSystemMenuHint |
						   Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);

	auto layout = new QVBoxLayout(dialog);
	layout->addWidget(new QLabel(tr("Chat sempre attiva con il docente."), dialog));
	auto transcriptControls = new QHBoxLayout;
	auto clearTranscriptButton = new QPushButton(tr("Pulisci finestra"), dialog);
	clearTranscriptButton->setToolTip(tr("Nasconde i messaggi visualizzati senza eliminare la cronologia salvata."));
	auto showHistoryButton = new QPushButton(tr("Visualizza cronologia"), dialog);
	showHistoryButton->setToolTip(tr("Mostra nuovamente tutti i messaggi salvati della conversazione."));
	transcriptControls->addWidget(clearTranscriptButton);
	transcriptControls->addWidget(showHistoryButton);
	transcriptControls->addStretch(1);
	layout->addLayout(transcriptControls);
	auto transcript = new QTextEdit(dialog);
	transcript->setReadOnly(true);
	layout->addWidget(transcript, 1);

	auto inputLayout = new QHBoxLayout;
	auto input = new QLineEdit(dialog);
	input->setMaxLength(MaximumMessageLength);
	input->setPlaceholderText(tr("Scrivi al docente..."));
	auto sendButton = new QPushButton(tr("Invia"), dialog);
	auto attachButton = new QPushButton(tr("Allega"), dialog);
	auto openFolderButton = new QPushButton(tr("Apri cartella file"), dialog);
	openFolderButton->setIcon(QApplication::style()->standardIcon(QStyle::SP_DirOpenIcon));
	openFolderButton->setEnabled(true);
	auto helpButton = new QPushButton(tr("Chiedi aiuto"), dialog);
	helpButton->hide();
	m_studentHelpButton = helpButton;
	m_studentAttachButton = attachButton;
	inputLayout->addWidget(input, 1);
	inputLayout->addWidget(sendButton);
	inputLayout->addWidget(attachButton);
	inputLayout->addWidget(openFolderButton);
	inputLayout->addWidget(helpButton);
	layout->addLayout(inputLayout);

	m_studentDialog = dialog;
	m_studentTranscript = transcript;
	connect(clearTranscriptButton, &QPushButton::clicked, this, [this]() {
		if (m_studentTranscript == nullptr) return;
		QSettings settings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-ClassroomChat"));
		const auto history = settings.value(studentHistorySettingsKey()).toStringList();
		// View-only clear: preserve the complete saved history and hide its current entries.
		m_studentTranscriptHiddenHistoryEntries = history.size();
		m_studentTranscript->clear();
	});
	connect(showHistoryButton, &QPushButton::clicked, this, [this]() {
		if (m_studentTranscript == nullptr) return;
		// Restore the complete saved transcript without changing persistent history.
		m_studentTranscriptHiddenHistoryEntries = 0;
		refreshStudentTranscript();
	});
	m_studentInput = input;
	m_studentSendButton = sendButton;
	m_studentHelpButton = helpButton;
	m_studentOpenAttachmentFolderButton = openFolderButton;
	sendButton->setEnabled(m_studentChatGloballyDisabled == false && m_studentChatIndividuallyDisabled == false && m_studentWritingBlocked == false && m_studentRepliesBlocked == false && m_studentConversationSuspended == false);
	helpButton->setEnabled(m_studentChatGloballyDisabled == false && m_studentChatIndividuallyDisabled == false);
	attachButton->setEnabled(m_worker != nullptr && !m_studentConversationId.isNull() && !m_studentConversationSuspended && !m_studentChatGloballyDisabled && !m_studentChatIndividuallyDisabled && !m_studentWritingBlocked && !m_studentRepliesBlocked);
	input->setEnabled(m_studentChatGloballyDisabled == false && m_studentChatIndividuallyDisabled == false && m_studentWritingBlocked == false);

	// Restore a transcript scoped to this student PC and Windows account.
	QSettings settings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-ClassroomChat"));
	const auto historyKey = studentHistorySettingsKey();
	auto savedStudentHistory = settings.value(historyKey).toStringList();
	if (savedStudentHistory.isEmpty())
	{
		// One-time migration from the earlier unscoped key; retain existing history.
		savedStudentHistory = settings.value(QStringLiteral("classroomChat/studentHistory")).toStringList();
		while (savedStudentHistory.size() > 500)
		{
			savedStudentHistory.removeFirst();
		}
		if (savedStudentHistory.isEmpty() == false)
		{
			settings.setValue(historyKey, savedStudentHistory);
			settings.sync();
			if (settings.status() != QSettings::NoError)
			{
				qWarning() << "Classroom Chat: unable to migrate student transcript settings.";
			}
		}
	}
	if (savedStudentHistory.isEmpty() == false)
	{
		refreshStudentTranscript();
	}

	connect(sendButton, &QPushButton::clicked, this, &ClassroomChatFeaturePlugin::sendStudentMessage);
	connect(input, &QLineEdit::returnPressed, this, &ClassroomChatFeaturePlugin::sendStudentMessage);
	connect(attachButton, &QPushButton::clicked, this, &ClassroomChatFeaturePlugin::sendStudentAttachment);
	connect(openFolderButton, &QPushButton::clicked, this, [this]() {
		auto directory = m_studentLastReceivedAttachmentDirectory;
		if (!QFileInfo(directory).isDir())
		{
			const auto documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
			directory = QDir(documents).filePath(QStringLiteral("Veyon Plus/Classroom Chat/Incoming teacher files"));
		}
		if (!directory.isEmpty() && QDir().mkpath(directory))
		{
			QDesktopServices::openUrl(QUrl::fromLocalFile(directory));
		}
	});
	// Keep one chat window for the entire worker session. Closing the window
	// hides it without ending the conversation or destroying its transcript.
	if (m_studentTrayIcon == nullptr)
	{
		auto trayIcon = new QSystemTrayIcon(this);
		auto icon = QIcon(QStringLiteral(":/classroomchat/ClassroomChatLogo.png"));
		if (icon.isNull())
		{
			icon = QIcon::fromTheme(QStringLiteral("mail-message-new"));
		}
		if (icon.isNull())
		{
			icon = QApplication::style()->standardIcon(QStyle::SP_MessageBoxInformation);
		}
		trayIcon->setIcon(icon);
		trayIcon->setToolTip(tr("Veyon Plus - Classroom Chat"));

		auto trayMenu = new QMenu(dialog);
		connect(dialog, &QObject::destroyed, trayIcon, [trayIcon]() {
			trayIcon->setContextMenu(nullptr);
		});
		auto openAction = trayMenu->addAction(tr("Apri chat"));
		auto hideAction = trayMenu->addAction(tr("Nascondi chat"));
		connect(openAction, &QAction::triggered, this, [this]() {
			if (m_studentDialog)
			{
				m_studentDialog->showNormal();
				m_studentDialog->raise();
				m_studentDialog->activateWindow();
			}
		});
		connect(hideAction, &QAction::triggered, this, [this]() {
			if (m_studentDialog)
			{
				m_studentDialog->hide();
			}
		});
		trayMenu->addSeparator();
		auto statusAction = trayMenu->addAction(tr("Chat attiva"));
		statusAction->setEnabled(false);
		trayIcon->setContextMenu(trayMenu);
		connect(trayIcon, &QSystemTrayIcon::activated, this,
				[this](QSystemTrayIcon::ActivationReason reason) {
					if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
					{
						if (m_studentDialog)
						{
							m_studentDialog->showNormal();
							m_studentDialog->raise();
							m_studentDialog->activateWindow();
						}
					}
				});
		m_studentTrayIcon = trayIcon;
		trayIcon->show();
	}

	appendStudentMessage(tr("Sistema"), tr("Chat disponibile. Puoi inviare messaggi e allegati al docente."));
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
	if (command == Command::StudentHelpRequest)
	{
		return true;
	}

	if (command == Command::TeacherAttachmentOffer || command == Command::TeacherAttachmentAccept || command == Command::TeacherAttachmentChunk || command == Command::TeacherAttachmentChunkAck || command == Command::StudentAttachmentOffer || command == Command::StudentAttachmentAccept || command == Command::StudentAttachmentChunk || command == Command::StudentAttachmentChunkAck || command == Command::AttachmentReceipt || command == Command::TeacherAttachmentFinish || command == Command::StudentAttachmentFinish || command == Command::TeacherAttachmentCancel || command == Command::StudentAttachmentCancel)
	{
		qWarning() << "ClassroomChat MASTER_RX" << static_cast<int>(command)
			<< message.argument(Argument::ConversationId).toUuid()
			<< message.argument(Argument::TransferId).toUuid();
	}


	if (command == Command::TeacherAttachmentAccept || command == Command::TeacherAttachmentReject ||
		command == Command::TeacherAttachmentChunkAck || command == Command::AttachmentReceipt)
	{
		const auto transferId = message.argument(Argument::TransferId).toUuid();
		if (transferId.isNull() || m_masterAttachmentComputers.value(transferId) != computerName ||
			m_masterAttachmentConversations.value(transferId) != message.argument(Argument::ConversationId).toUuid())
		{
			return true;
		}
		const auto status = message.argument(Argument::Status).toString();
		if (command == Command::TeacherAttachmentAccept)
		{
			m_masterAcceptedAttachmentTransfers.insert(transferId);
			appendMasterMessage(computerName, tr("Allegato"), tr("Ricezione accettata. Invio in corso..."));
			QTimer::singleShot(0, this, [this, transferId]() { sendNextTeacherAttachmentChunk(transferId); });
		}
		else if (command == Command::TeacherAttachmentChunkAck)
		{
			const auto acknowledgedIndex = message.argument(Argument::ChunkIndex).toUInt();
			if (!m_masterAttachmentAwaitingChunkAcks.contains(transferId) ||
				m_masterAttachmentAwaitingChunkAcks.value(transferId) != acknowledgedIndex) return true;
			m_masterAttachmentAwaitingChunkAcks.remove(transferId);
			if (m_masterAttachmentLastChunkSent.remove(transferId) > 0)
			{
				for (const auto& ci : std::as_const(m_masterComputerInterfaces))
				{
					if (ci && ci->computerName() == computerName)
					{
						ci->sendFeatureMessage(FeatureMessage{m_chatFeature.uid(), Command::TeacherAttachmentFinish}
							.addArgument(Argument::ConversationId, m_masterAttachmentConversations.value(transferId))
							.addArgument(Argument::TransferId, transferId));
						break;
					}
				}
			}
			else QTimer::singleShot(0, this, [this, transferId]() { sendNextTeacherAttachmentChunk(transferId); });
		}
		else
		{
			appendMasterMessage(computerName, tr("Allegato"),
				command == Command::TeacherAttachmentReject
					? tr("Lo studente ha rifiutato l'allegato.")
					: (status == QStringLiteral("SAVED")
						? tr("File consegnato: %1").arg(message.argument(Argument::FileName).toString())
						: tr("Trasferimento non riuscito: %1").arg(status)));
			m_masterAcceptedAttachmentTransfers.remove(transferId);
			m_masterAttachmentSenders.remove(transferId);
			m_masterAttachmentComputers.remove(transferId);
			m_masterAttachmentConversations.remove(transferId);
		}
		return true;
	}

	if (command == Command::StudentAttachmentOffer || command == Command::StudentAttachmentChunk ||
		command == Command::StudentAttachmentFinish || command == Command::StudentAttachmentCancel)
	{
		const auto transferId = message.argument(Argument::TransferId).toUuid();
		const auto conversationId = message.argument(Argument::ConversationId).toUuid();
		if (transferId.isNull() || conversationId.isNull() || m_masterConversationIds.value(computerName) != conversationId || !computerControlInterface) return true;
		const bool studentUploadsAllowed = !m_masterChatGloballyDisabled &&
			!m_masterStudentChatDisabled.contains(computerName) &&
			!m_masterStudentWritingBlocked.contains(computerName) &&
			!m_masterStudentRepliesBlocked.contains(computerName) &&
			!m_masterSuspendedComputers.contains(computerName) &&
			!m_masterClosedComputers.contains(computerName);
		if (command == Command::StudentAttachmentOffer)
		{
			if (!studentUploadsAllowed ||
				m_masterStudentAttachmentComputers.contains(transferId) ||
				m_masterQueuedStudentAttachmentOffers.contains(transferId) ||
				m_masterStudentAttachmentQueue.size() >= MaximumQueuedStudentAttachmentTransfers ||
				message.argument(Argument::FileName).toString().isEmpty() ||
				message.argument(Argument::FileSize).toLongLong() <= 0 ||
				message.argument(Argument::FileSize).toLongLong() > MaximumAttachmentSize ||
				message.argument(Argument::Sha256).toByteArray().size() != 32)
			{
				computerControlInterface->sendFeatureMessage(FeatureMessage{m_chatFeature.uid(), Command::StudentAttachmentReject}
					.addArgument(Argument::ConversationId, conversationId).addArgument(Argument::TransferId, transferId)
					.addArgument(Argument::Status, studentUploadsAllowed ? QStringLiteral("QUEUE_FULL") : QStringLiteral("BLOCKED")));
				appendMasterMessage(computerName, tr("Allegato studente"),
					studentUploadsAllowed ? tr("Coda piena: richiesta rifiutata.") : tr("Invio rifiutato: autorizzazioni chat non consentite."));
				return true;
			}
			m_masterStudentAttachmentQueue.append(transferId);
			m_masterQueuedStudentAttachmentOffers.insert(transferId, message);
			m_masterQueuedStudentAttachmentComputers.insert(transferId, computerName);
			const auto position = m_masterStudentAttachmentQueue.size();
			appendMasterMessage(computerName, tr("Allegato studente"),
				tr("Richiesta in coda (posizione %1). Partirà automaticamente appena si libera uno dei due trasferimenti.")
					.arg(position));
			startNextQueuedStudentAttachment();
			return true;
		}
		if (m_masterQueuedStudentAttachmentOffers.contains(transferId) &&
			m_masterQueuedStudentAttachmentComputers.value(transferId) == computerName &&
			command == Command::StudentAttachmentCancel)
		{
			m_masterStudentAttachmentQueue.removeAll(transferId);
			m_masterQueuedStudentAttachmentOffers.remove(transferId);
			m_masterQueuedStudentAttachmentComputers.remove(transferId);
			appendMasterMessage(computerName, tr("Allegato studente"), tr("Richiesta rimossa dalla coda su annullamento dello studente."));
			return true;
		}
		if (m_masterStudentAttachmentComputers.value(transferId) != computerName) return true;
		if ((command == Command::StudentAttachmentChunk || command == Command::StudentAttachmentFinish) &&
			!studentUploadsAllowed)
		{
			m_masterAttachmentReceiver.cancel(transferId);
			m_masterStudentAttachmentComputers.remove(transferId);
			computerControlInterface->sendFeatureMessage(FeatureMessage{m_chatFeature.uid(), Command::AttachmentReceipt}
				.addArgument(Argument::ConversationId, conversationId).addArgument(Argument::TransferId, transferId)
				.addArgument(Argument::Status, QStringLiteral("BLOCKED")));
			appendMasterMessage(computerName, tr("Allegato studente"), tr("Trasferimento interrotto: autorizzazioni chat revocate."));
			startNextQueuedStudentAttachment();
			return true;
		}
		if (command == Command::StudentAttachmentChunk)
		{
			const auto index = message.argument(Argument::ChunkIndex).toUInt();
			const auto result = m_masterAttachmentReceiver.append(transferId, index, message.argument(Argument::Data).toByteArray());
			if (result == ClassroomChatAttachmentReceiver::Result::Success)
				computerControlInterface->sendFeatureMessage(FeatureMessage{m_chatFeature.uid(), Command::StudentAttachmentChunkAck}
					.addArgument(Argument::ConversationId, conversationId).addArgument(Argument::TransferId, transferId)
					.addArgument(Argument::ChunkIndex, static_cast<int>(index)).addArgument(Argument::Status, QStringLiteral("CHUNK_ACCEPTED")));
			else
			{
				m_masterAttachmentReceiver.cancel(transferId); m_masterStudentAttachmentComputers.remove(transferId);
				computerControlInterface->sendFeatureMessage(FeatureMessage{m_chatFeature.uid(), Command::AttachmentReceipt}
					.addArgument(Argument::ConversationId, conversationId).addArgument(Argument::TransferId, transferId)
					.addArgument(Argument::Status, QStringLiteral("ERROR_CHUNK")));
				startNextQueuedStudentAttachment();
			}
			return true;
		}
		if (command == Command::StudentAttachmentFinish)
		{
			QString savedPath;
			const auto result = m_masterAttachmentReceiver.finish(transferId, &savedPath);
			computerControlInterface->sendFeatureMessage(FeatureMessage{m_chatFeature.uid(), Command::AttachmentReceipt}
				.addArgument(Argument::ConversationId, conversationId).addArgument(Argument::TransferId, transferId)
				.addArgument(Argument::Status, result == ClassroomChatAttachmentReceiver::Result::Success ? QStringLiteral("SAVED") : QStringLiteral("ERROR_SAVE"))
				.addArgument(Argument::FileName, result == ClassroomChatAttachmentReceiver::Result::Success ? QFileInfo(savedPath).fileName() : QString()));
			if (result == ClassroomChatAttachmentReceiver::Result::Success)
			{
				const auto fileName = QFileInfo(savedPath).fileName();
				m_masterLastReceivedAttachmentDirectory = QFileInfo(savedPath).absolutePath();
				if (m_masterOpenAttachmentFolderButton)
				{
					m_masterOpenAttachmentFolderButton->setEnabled(true);
				}
				appendMasterMessage(computerName, tr("Allegato studente"),
					tr("File ricevuto: %1. Premi «Apri cartella file» per aprire la cartella di destinazione.")
						.arg(fileName));
			}
			else
			{
				appendMasterMessage(computerName, tr("Allegato studente"), tr("Ricezione non riuscita."));
			}
			m_masterStudentAttachmentComputers.remove(transferId);
			startNextQueuedStudentAttachment();
			return true;
		}
		m_masterAttachmentReceiver.cancel(transferId); m_masterStudentAttachmentComputers.remove(transferId);
		appendMasterMessage(computerName, tr("Allegato studente"), tr("Trasferimento annullato."));
		startNextQueuedStudentAttachment();
		return true;
	}
	if (command == Command::AdministrationReceipt)
	{
		const auto receipt = message.argument(Argument::Status).toString();
		const bool applied = receipt.startsWith(QStringLiteral("APPLIED:"));
		const bool pending = receipt.startsWith(QStringLiteral("PENDING:"));
		const auto separator = receipt.indexOf(QLatin1Char(':'));
		bool commandNumberValid = false;
		const auto commandNumber = receipt.mid(separator + 1).toInt(&commandNumberValid);
		QString action;
		if (commandNumberValid)
		{
			switch (static_cast<Command>(commandNumber))
			{
			case Command::DisableStudentChat: action = tr("disabilitazione chat studente"); break;
			case Command::EnableStudentChat: action = tr("riattivazione chat studente"); break;
			case Command::BlockStudentWriting: action = tr("blocco scrittura"); break;
			case Command::UnblockStudentWriting: action = tr("riattivazione scrittura"); break;
			case Command::BlockStudentReplies: action = tr("blocco risposte"); break;
			case Command::UnblockStudentReplies: action = tr("riattivazione risposte"); break;
			case Command::BlockTeacherMessages: action = tr("blocco ricezione docente"); break;
			case Command::UnblockTeacherMessages: action = tr("riattivazione ricezione docente"); break;
			case Command::DisableClassChat: action = tr("disattivazione chat classe"); break;
			case Command::EnableClassChat: action = tr("riattivazione chat classe"); break;
			default: break;
			}
		}
		if (action.isEmpty()) action = tr("comando amministrativo");
		if (applied)
		{
			appendMasterMessage(computerName, tr("Amministrazione"), tr("Conferma dal PC studente: %1 applicata.").arg(action));
		}
		else if (pending)
		{
			appendMasterMessage(computerName, tr("Amministrazione"), tr("%1 salvata nel servizio; in attesa di conferma dal PC studente.").arg(action));
		}
		else
		{
			const auto errorText = tr("Il servizio Veyon non è riuscito a salvare: %1 su %2.").arg(action, computerName);
			appendMasterMessage(computerName, tr("ERRORE AMMINISTRAZIONE"), errorText);
			if (m_masterDialog)
			{
				QMessageBox::warning(m_masterDialog, tr("Sincronizzazione autorizzazioni"), errorText);
			}
		}
		return true;
	}

	if (command == Command::DeliveryReceipt)
	{
		const auto messageId = message.argument(Argument::MessageId).toUuid();
		if (messageId.isNull() || m_pendingDeliveryReceipts.value(messageId) != computerName)
		{
			return true;
		}
		m_pendingDeliveryReceipts.remove(messageId);
		updateMasterMessageDeliveryStatus(computerName, messageId, QStringLiteral("R"));
	}
	else if (command == Command::StudentText)
	{
		const auto conversationId = message.argument(Argument::ConversationId).toUuid();
		const auto messageId = message.argument(Argument::MessageId).toUuid();
		const auto conversationComputer = m_masterConversationIds.key(conversationId);
		if (conversationId.isNull() || conversationComputer.isEmpty())
		{
			qWarning() << "ClassroomChat MASTER_STUDENT_TEXT_REJECTED"
				<< computerName << conversationId << messageId;
			if (computerControlInterface && !messageId.isNull())
			{
				computerControlInterface->sendFeatureMessage(FeatureMessage{m_chatFeature.uid(), Command::DeliveryReceipt}
					.addArgument(Argument::ConversationId, conversationId)
					.addArgument(Argument::MessageId, messageId)
					.addArgument(Argument::Status, QStringLiteral("REJECTED:MASTER_CONVERSATION_NOT_FOUND")));
			}
			return true;
		}

		if (!computerName.isEmpty() && computerName != conversationComputer)
		{
			qWarning() << "ClassroomChat MASTER_STUDENT_TEXT_COMPUTER_MISMATCH"
				<< computerName << conversationComputer << conversationId;
		}

		qWarning() << "ClassroomChat MASTER_STUDENT_TEXT_RX" << conversationComputer << conversationId << messageId;
		appendMasterMessage(conversationComputer, tr("Studente"), boundedMessage(message.argument(Argument::Text).toString()));

		if (!messageId.isNull())
		{
			auto receiptInterface = computerControlInterface;
			if (!receiptInterface || receiptInterface->computerName() != conversationComputer)
			{
				for (const auto& candidate : std::as_const(m_masterComputerInterfaces))
				{
					if (candidate && candidate->computerName() == conversationComputer)
					{
						receiptInterface = candidate;
						break;
					}
				}
			}
			if (receiptInterface)
			{
				FeatureMessage receipt{m_chatFeature.uid(), Command::DeliveryReceipt};
				receipt.addArgument(Argument::ConversationId, conversationId)
					.addArgument(Argument::MessageId, messageId);
				receiptInterface->sendFeatureMessage(receipt);
			}
			else
			{
				qWarning() << "ClassroomChat MASTER_STUDENT_TEXT_NO_RECEIPT_CHANNEL"
					<< conversationComputer << conversationId << messageId;
			}
		}
	}
	else if (command == Command::StudentHelpRequest)
	{
		const auto text = boundedMessage(message.argument(Argument::Text).toString());
		const auto requestId = message.argument(Argument::RequestId).toUuid();
		const bool requestSaved = addMasterHelpRequest(computerName, text, requestId);
		// Acknowledge only after QSettings confirms the teacher-side record was saved.
		if (requestSaved && computerControlInterface && requestId.isNull() == false)
		{
			computerControlInterface->sendFeatureMessage(
				FeatureMessage{m_chatFeature.uid(), Command::HelpRequestReceipt}
					.addArgument(Argument::RequestId, requestId));
		}
		if (m_masterDialog == nullptr)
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

	// The Master-side command must come from the same authenticated and access-controlled
	// VNC connection that will own the conversation.
	if (server.isMessageContextAuthorized(messageContext) == false)
	{
		return true;
	}

	observeMasterConnection(messageContext.connection());

	// Remove stale contexts before accepting additional work.
	for (auto it = m_conversationContexts.begin(); it != m_conversationContexts.end();)
	{
		if (server.isMessageContextAuthorized(it.value()) == false)
		{
			m_conversationMessageTimes.remove(it.key());
			m_suspendedConversations.remove(it.key());
			it = m_conversationContexts.erase(it);
		}
		else
		{
			++it;
		}
	}

	// A disconnected Master cannot receive the eventual acknowledgement. Drop only
	// its stale reply context; the worker's queued administrative command remains intact.
	for (auto it = m_pendingAdministrationContexts.begin(); it != m_pendingAdministrationContexts.end();)
	{
		if (server.isMessageContextAuthorized(it.value()) == false)
			it = m_pendingAdministrationContexts.erase(it);
		else
			++it;
	}

	const auto command = message.command<Command>();
	if (command == Command::PauseConversation || command == Command::ResumeConversation ||
		command == Command::CloseConversation || command == Command::DisableClassChat ||
		command == Command::EnableClassChat || command == Command::DisableStudentChat ||
		command == Command::EnableStudentChat || command == Command::BlockStudentWriting ||
		command == Command::UnblockStudentWriting || command == Command::BlockStudentReplies ||
		command == Command::UnblockStudentReplies || command == Command::BlockTeacherMessages ||
		command == Command::UnblockTeacherMessages)
	{
		return true;
	}

	if (command == Command::TeacherAttachmentOffer || command == Command::TeacherAttachmentAccept || command == Command::TeacherAttachmentChunk || command == Command::TeacherAttachmentChunkAck || command == Command::StudentAttachmentOffer || command == Command::StudentAttachmentAccept || command == Command::StudentAttachmentChunk || command == Command::StudentAttachmentChunkAck || command == Command::AttachmentReceipt || command == Command::TeacherAttachmentFinish || command == Command::StudentAttachmentFinish || command == Command::TeacherAttachmentCancel || command == Command::StudentAttachmentCancel)
	{
		qWarning() << "ClassroomChat SERVER_MASTER_RX" << static_cast<int>(command)
			<< message.argument(Argument::ConversationId).toUuid()
			<< message.argument(Argument::TransferId).toUuid();
	}

	const bool isAdministrativeCommand =
		command == Command::DisableStudentChat || command == Command::EnableStudentChat ||
		command == Command::BlockStudentWriting || command == Command::UnblockStudentWriting ||
		command == Command::BlockStudentReplies || command == Command::UnblockStudentReplies ||
		command == Command::BlockTeacherMessages || command == Command::UnblockTeacherMessages ||
		command == Command::DisableClassChat || command == Command::EnableClassChat;
	if (isAdministrativeCommand &&
		message.argument(Argument::Status).toString() == QStringLiteral("REQUEST") &&
		m_pendingAdministrationContexts.size() >= 256)
	{
		// Never evict an in-flight request: the worker may still apply its queued command.
		// Reject new requests explicitly so the Master cannot wait for an acknowledgement
		// whose context was silently discarded.
		server.sendFeatureMessageReply(messageContext,
			FeatureMessage{m_chatFeature.uid(), Command::AdministrationReceipt}
				.addArgument(Argument::Status, QStringLiteral("ERROR:%1").arg(static_cast<int>(command))));
		return true;
	}
	if (command == Command::DisableStudentChat || command == Command::EnableStudentChat ||
		command == Command::BlockStudentWriting || command == Command::UnblockStudentWriting ||
		command == Command::BlockStudentReplies || command == Command::UnblockStudentReplies ||
		command == Command::BlockTeacherMessages || command == Command::UnblockTeacherMessages)
	{
		const auto previousChatDisabled = m_serverStudentChatDisabled;
		const auto previousWritingBlocked = m_serverStudentWritingBlocked;
		const auto previousRepliesBlocked = m_serverStudentRepliesBlocked;
		const auto previousTeacherMessagesBlocked = m_serverTeacherMessagesBlocked;
		m_serverStudentChatDisabled = command == Command::DisableStudentChat ? true :
			(command == Command::EnableStudentChat ? false : m_serverStudentChatDisabled);
		m_serverStudentWritingBlocked = command == Command::BlockStudentWriting ? true :
			(command == Command::UnblockStudentWriting ? false : m_serverStudentWritingBlocked);
		m_serverStudentRepliesBlocked = command == Command::BlockStudentReplies ? true :
			(command == Command::UnblockStudentReplies ? false : m_serverStudentRepliesBlocked);
		m_serverTeacherMessagesBlocked = command == Command::BlockTeacherMessages ? true :
			(command == Command::UnblockTeacherMessages ? false : m_serverTeacherMessagesBlocked);
		QSettings settings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-ClassroomChat"));
		settings.setValue(QStringLiteral("classroomChat/serverStudentChatDisabled"), m_serverStudentChatDisabled);
		settings.setValue(QStringLiteral("classroomChat/serverStudentWritingBlocked"), m_serverStudentWritingBlocked);
		settings.setValue(QStringLiteral("classroomChat/serverStudentRepliesBlocked"), m_serverStudentRepliesBlocked);
		settings.setValue(QStringLiteral("classroomChat/serverTeacherMessagesBlocked"), m_serverTeacherMessagesBlocked);
		settings.sync();
		if (settings.status() != QSettings::NoError)
		{
			m_serverStudentChatDisabled = previousChatDisabled;
			m_serverStudentWritingBlocked = previousWritingBlocked;
			m_serverStudentRepliesBlocked = previousRepliesBlocked;
			m_serverTeacherMessagesBlocked = previousTeacherMessagesBlocked;
			qWarning() << "Classroom Chat: unable to persist student administration state.";
			if (message.argument(Argument::Status).toString() == QStringLiteral("REQUEST"))
			{
				server.sendFeatureMessageReply(messageContext,
					FeatureMessage{m_chatFeature.uid(), Command::AdministrationReceipt}
						.addArgument(Argument::Status, QStringLiteral("ERROR:%1").arg(static_cast<int>(command))));
			}
			return true;
		}
		FeatureMessage workerMessage(message);
		if (message.argument(Argument::Status).toString() == QStringLiteral("REQUEST"))
		{
			const auto requestId = QUuid::createUuid();
			workerMessage.addArgument(Argument::RequestId, requestId);
			m_pendingAdministrationContexts.insert(requestId, messageContext);
			server.sendFeatureMessageReply(messageContext,
				FeatureMessage{m_chatFeature.uid(), Command::AdministrationReceipt}
					.addArgument(Argument::Status, QStringLiteral("PENDING:%1").arg(static_cast<int>(command))));
		}
		server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(workerMessage);
		return true;
	}
	if (command == Command::DisableClassChat || command == Command::EnableClassChat)
	{
		const auto previousGlobalDisabled = m_serverChatGloballyDisabled;
		m_serverChatGloballyDisabled = command == Command::DisableClassChat;
		QSettings settings(QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-ClassroomChat"));
		settings.setValue(QStringLiteral("classroomChat/serverGlobalDisabled"), m_serverChatGloballyDisabled);
		settings.sync();
		if (settings.status() != QSettings::NoError)
		{
			m_serverChatGloballyDisabled = previousGlobalDisabled;
			qWarning() << "Classroom Chat: unable to persist global chat administration state.";
			if (message.argument(Argument::Status).toString() == QStringLiteral("REQUEST"))
			{
				server.sendFeatureMessageReply(messageContext,
					FeatureMessage{m_chatFeature.uid(), Command::AdministrationReceipt}
						.addArgument(Argument::Status, QStringLiteral("ERROR:%1").arg(static_cast<int>(command))));
			}
			return true;
		}
		FeatureMessage workerMessage(message);
		if (message.argument(Argument::Status).toString() == QStringLiteral("REQUEST"))
		{
			const auto requestId = QUuid::createUuid();
			workerMessage.addArgument(Argument::RequestId, requestId);
			m_pendingAdministrationContexts.insert(requestId, messageContext);
			server.sendFeatureMessageReply(messageContext,
				FeatureMessage{m_chatFeature.uid(), Command::AdministrationReceipt}
					.addArgument(Argument::Status, QStringLiteral("PENDING:%1").arg(static_cast<int>(command))));
		}
		server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(workerMessage);
		return true;
	}
	if (command == Command::HelpRequestReceipt)
	{
		const auto requestId = message.argument(Argument::RequestId).toUuid();
		if (requestId.isNull() == false && m_pendingHelpRequestIds.contains(requestId))
		{
			const auto previousPendingRequests = m_pendingHelpRequests;
			bool removed = false;
			for (auto it = m_pendingHelpRequests.begin(); it != m_pendingHelpRequests.end();)
			{
				if (it->argument(Argument::RequestId).toUuid() == requestId)
				{
					it = m_pendingHelpRequests.erase(it);
					removed = true;
				}
				else
				{
					++it;
				}
			}
			// Keep the active ID: the teacher may still update or archive this request.
			if (removed)
			{
				m_serverHelpQueuePersistenceHealthy =
					persistServerHelpQueue(m_pendingHelpRequests, m_pendingHelpRequestIds, m_serverHelpRequestStatuses);
				if (m_serverHelpQueuePersistenceHealthy == false)
				{
					m_pendingHelpRequests = previousPendingRequests;
				}
			}
		}
		return true;
	}
	if (command == Command::HelpRequestStatus)
	{
		const auto requestId = message.argument(Argument::RequestId).toUuid();
		const auto status = message.argument(Argument::Status).toString();
		static const QSet<QString> allowedStatuses{
			QStringLiteral("IN ATTESA"), QStringLiteral("PRESA IN CARICO"),
			QStringLiteral("RISOLTA"), QStringLiteral("ARCHIVIATA")
		};
		if (requestId.isNull() || m_pendingHelpRequestIds.contains(requestId) == false ||
			allowedStatuses.contains(status) == false)
		{
			return true;
		}
		const auto previousRequestStatuses = m_serverHelpRequestStatuses;
		if (status == QStringLiteral("ARCHIVIATA"))
		{
			const auto previousPendingRequests = m_pendingHelpRequests;
			const auto previousActiveRequestIds = m_pendingHelpRequestIds;
			m_pendingHelpRequestIds.remove(requestId);
			m_serverHelpRequestStatuses.remove(requestId);
			for (auto it = m_pendingHelpRequests.begin(); it != m_pendingHelpRequests.end();)
			{
				if (it->argument(Argument::RequestId).toUuid() == requestId)
				{
					it = m_pendingHelpRequests.erase(it);
				}
				else
				{
					++it;
				}
			}
			m_serverHelpQueuePersistenceHealthy =
				persistServerHelpQueue(m_pendingHelpRequests, m_pendingHelpRequestIds, m_serverHelpRequestStatuses);
			if (m_serverHelpQueuePersistenceHealthy == false)
			{
				m_pendingHelpRequests = previousPendingRequests;
				m_pendingHelpRequestIds = previousActiveRequestIds;
				m_serverHelpRequestStatuses = previousRequestStatuses;
				return true;
			}
		}
		else
		{
			m_serverHelpRequestStatuses.insert(requestId, status);
			m_serverHelpQueuePersistenceHealthy =
				persistServerHelpQueue(m_pendingHelpRequests, m_pendingHelpRequestIds, m_serverHelpRequestStatuses);
			if (m_serverHelpQueuePersistenceHealthy == false)
			{
				m_serverHelpRequestStatuses = previousRequestStatuses;
				return true;
			}
		}
		server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(
			FeatureMessage{m_chatFeature.uid(), Command::HelpRequestStatus}
				.addArgument(Argument::RequestId, requestId)
				.addArgument(Argument::Status, status));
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
	{
		// Recreate the authenticated conversation context even while chat is disabled.
		// TeacherText and StudentText remain independently blocked by the persisted
		// administrative flags below, so this does not grant message permissions.
		if (m_conversationContexts.size() >= MaximumActiveConversations &&
			m_conversationContexts.contains(conversationId) == false)
		{
			return true;
		}

		const auto existing = m_conversationContexts.constFind(conversationId);
		if (existing != m_conversationContexts.cend() &&
			(existing->ioDevice() != messageContext.ioDevice() ||
			 existing->connection() != messageContext.connection()))
		{
			return true;
		}

		m_conversationContexts.insert(conversationId, messageContext);
		// Opening or reconnecting a chat starts in the active state.
		m_suspendedConversations.remove(conversationId);
		qWarning() << "ClassroomChat SERVER_OPEN_CONVERSATION"
			<< conversationId << server.isMessageContextAuthorized(messageContext);
		server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(message);
		return true;
	}

	case Command::TeacherText:
	{
		const auto text = message.argument(Argument::Text).toString();
		if (m_serverChatGloballyDisabled || m_serverStudentChatDisabled || m_serverTeacherMessagesBlocked || isValidMessage(text) == false)
		{
			return true;
		}

		const auto context = m_conversationContexts.constFind(conversationId);
		if (m_suspendedConversations.contains(conversationId) ||
			context == m_conversationContexts.cend() ||
			context->ioDevice() != messageContext.ioDevice() ||
			context->connection() != messageContext.connection() ||
			server.isMessageContextAuthorized(context.value()) == false ||
			allowConversationMessage(conversationId) == false)
		{
			return true;
		}

		FeatureMessage safeMessage(message);
		safeMessage.addArgument(Argument::Text, boundedMessage(text))
			.addArgument(Argument::Sender, QStringLiteral("Docente"));
		server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(safeMessage);
		return true;
	}

	case Command::TeacherAttachmentOffer:
	{
		const auto transferId = message.argument(Argument::TransferId).toUuid();
		const auto context = m_conversationContexts.constFind(conversationId);
		const auto fileSize = message.argument(Argument::FileSize).toLongLong();
		const auto fileName = message.argument(Argument::FileName).toString();
		const auto sha256 = message.argument(Argument::Sha256).toByteArray();
		int activeTransfersForConversation = 0;
		for (auto it = m_teacherAttachmentTransfers.cbegin(); it != m_teacherAttachmentTransfers.cend(); ++it)
		{
			if (it.value() == conversationId) ++activeTransfersForConversation;
		}
		if (transferId.isNull() || m_teacherAttachmentTransfers.contains(transferId) ||
			activeTransfersForConversation >= MaximumActiveAttachmentTransfers ||
			fileName.isEmpty() || fileSize <= 0 || fileSize > MaximumAttachmentSize || sha256.size() != 32 ||
			m_serverChatGloballyDisabled || m_serverStudentChatDisabled || m_serverTeacherMessagesBlocked ||
			m_suspendedConversations.contains(conversationId) || context == m_conversationContexts.cend() ||
			context->ioDevice() != messageContext.ioDevice() ||
			context->connection() != messageContext.connection() ||
			server.isMessageContextAuthorized(context.value()) == false)
		{
			if (!transferId.isNull() && context != m_conversationContexts.cend() &&
				context->ioDevice() == messageContext.ioDevice() && context->connection() == messageContext.connection() &&
				server.isMessageContextAuthorized(context.value()))
			{
				server.sendFeatureMessageReply(messageContext, FeatureMessage{m_chatFeature.uid(), Command::TeacherAttachmentReject}
					.addArgument(Argument::ConversationId, conversationId)
					.addArgument(Argument::TransferId, transferId)
					.addArgument(Argument::Status, QStringLiteral("REJECTED")));
			}
			return true;
		}
		m_teacherAttachmentTransfers.insert(transferId, conversationId);
		server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(message);
		return true;
	}

	case Command::TeacherAttachmentChunk:
	case Command::TeacherAttachmentFinish:
	case Command::TeacherAttachmentCancel:
	{
		const auto transferId = message.argument(Argument::TransferId).toUuid();
		const auto context = m_conversationContexts.constFind(conversationId);
		if (transferId.isNull() || m_teacherAttachmentTransfers.value(transferId) != conversationId ||
			context == m_conversationContexts.cend() ||
			context->ioDevice() != messageContext.ioDevice() ||
			context->connection() != messageContext.connection() ||
			server.isMessageContextAuthorized(context.value()) == false ||
			m_suspendedConversations.contains(conversationId))
		{
			return true;
		}
		if (command == Command::TeacherAttachmentChunk &&
			(m_acceptedTeacherAttachmentTransfers.contains(transferId) == false ||
			 message.argument(Argument::Data).toByteArray().isEmpty() ||
			 message.argument(Argument::Data).toByteArray().size() > AttachmentChunkSize))
		{
			return true;
		}
		if (command == Command::TeacherAttachmentFinish &&
			m_acceptedTeacherAttachmentTransfers.contains(transferId) == false)
		{
			return true;
		}
		if (command == Command::TeacherAttachmentCancel)
		{
			m_teacherAttachmentTransfers.remove(transferId);
			m_acceptedTeacherAttachmentTransfers.remove(transferId);
		}
		server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(message);
		return true;
	}

	case Command::StudentAttachmentAccept:
	case Command::StudentAttachmentReject:
	case Command::StudentAttachmentChunkAck:
	case Command::AttachmentReceipt:
	case Command::StudentAttachmentCancel:
	{
		const auto transferId = message.argument(Argument::TransferId).toUuid();
		const auto context = m_conversationContexts.constFind(conversationId);
		if (transferId.isNull() || m_studentAttachmentTransfers.value(transferId) != conversationId || context == m_conversationContexts.cend() ||
			context->ioDevice() != messageContext.ioDevice() || context->connection() != messageContext.connection() || server.isMessageContextAuthorized(context.value()) == false) return true;
		if (command == Command::StudentAttachmentChunkAck && (!m_acceptedStudentAttachmentTransfers.contains(transferId) ||
			message.argument(Argument::ChunkIndex).toUInt() > (MaximumAttachmentSize / AttachmentChunkSize))) return true;
		if (command == Command::StudentAttachmentAccept) m_acceptedStudentAttachmentTransfers.insert(transferId);
		if (command == Command::StudentAttachmentReject || command == Command::AttachmentReceipt || command == Command::StudentAttachmentCancel)
		{
			m_studentAttachmentTransfers.remove(transferId); m_acceptedStudentAttachmentTransfers.remove(transferId);
		}
		server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(message);
		return true;
	}

	case Command::DeliveryReceipt:
	{
		const auto messageId = message.argument(Argument::MessageId).toUuid();
		const auto context = m_conversationContexts.constFind(conversationId);
		if (messageId.isNull() || context == m_conversationContexts.cend() ||
			context->ioDevice() != messageContext.ioDevice() ||
			context->connection() != messageContext.connection() ||
			server.isMessageContextAuthorized(context.value()) == false)
		{
			return true;
		}
		// Route the teacher's receipt back to the authenticated student session.
		server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(message);
		return true;
	}

	case Command::PauseConversation:
	case Command::ResumeConversation:
	{
		const auto context = m_conversationContexts.constFind(conversationId);
		if (context == m_conversationContexts.cend() ||
			context->ioDevice() != messageContext.ioDevice() ||
			context->connection() != messageContext.connection() ||
			server.isMessageContextAuthorized(context.value()) == false)
		{
			return true;
		}

		if (command == Command::PauseConversation)
		{
			if (message.argument(Argument::Status).toString() != QStringLiteral("MANUAL"))
			{
				// Ignore automatic/legacy pauses. Only a deliberate teacher action may
				// suspend a chat; actively clear any stale worker-side paused state.
				qWarning() << "Classroom Chat: ignored non-manual pause for" << conversationId;
				m_suspendedConversations.remove(conversationId);
				server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(
					FeatureMessage{m_chatFeature.uid(), Command::ResumeConversation}
						.addArgument(Argument::ConversationId, conversationId)
						.addArgument(Argument::Status, QStringLiteral("SYNC")));
				return true;
			}
			m_suspendedConversations.insert(conversationId);
		}
		else
		{
			m_suspendedConversations.remove(conversationId);
		}
		server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(message);
		return true;
	}

	case Command::CloseConversation:
	{
		const auto context = m_conversationContexts.constFind(conversationId);
		if (context == m_conversationContexts.cend() ||
			context->ioDevice() != messageContext.ioDevice() ||
			context->connection() != messageContext.connection() ||
			server.isMessageContextAuthorized(context.value()) == false)
		{
			return true;
		}

		server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(message);
		for (auto it = m_teacherAttachmentTransfers.begin(); it != m_teacherAttachmentTransfers.end();)
		{
			if (it.value() == conversationId)
			{
				m_acceptedTeacherAttachmentTransfers.remove(it.key());
				it = m_teacherAttachmentTransfers.erase(it);
			}
			else
			{
				++it;
			}
		}
		m_conversationContexts.remove(conversationId);
		m_conversationMessageTimes.remove(conversationId);
		m_suspendedConversations.remove(conversationId);
		return true;
	}

	default:
		return true;
	}
}

bool ClassroomChatFeaturePlugin::handleFeatureMessageFromWorker(VeyonServerInterface& server,
																const FeatureMessage& message)
{
	if (message.featureUid() != m_chatFeature.uid())
	{
		return false;
	}

	// FeatureWorkerManager invokes this only after validating the worker's per-feature auth token.
	const auto command = message.command<Command>();
	if (command == Command::StudentHelpRequest)
	{
		return true;
	}

	if (command == Command::TeacherAttachmentOffer || command == Command::TeacherAttachmentAccept || command == Command::TeacherAttachmentChunk || command == Command::TeacherAttachmentChunkAck || command == Command::StudentAttachmentOffer || command == Command::StudentAttachmentAccept || command == Command::StudentAttachmentChunk || command == Command::StudentAttachmentChunkAck || command == Command::AttachmentReceipt || command == Command::TeacherAttachmentFinish || command == Command::StudentAttachmentFinish || command == Command::TeacherAttachmentCancel || command == Command::StudentAttachmentCancel)
	{
		qWarning() << "ClassroomChat SERVER_WORKER_RX" << static_cast<int>(command)
			<< message.argument(Argument::ConversationId).toUuid()
			<< message.argument(Argument::TransferId).toUuid();
	}

	if (command == Command::AdministrationApplied)
	{
		const auto requestId = message.argument(Argument::RequestId).toUuid();
		auto context = m_pendingAdministrationContexts.find(requestId);
		if (requestId.isNull() || context == m_pendingAdministrationContexts.end()) return true;
		if (server.isMessageContextAuthorized(context.value()))
			server.sendFeatureMessageReply(context.value(), FeatureMessage{m_chatFeature.uid(), Command::AdministrationReceipt}
				.addArgument(Argument::Status, QStringLiteral("APPLIED:%1").arg(message.argument(Argument::Status).toInt())));
		m_pendingAdministrationContexts.erase(context);
		return true;
	}
	if (command == Command::TeacherAttachmentAccept || command == Command::TeacherAttachmentReject ||
		command == Command::TeacherAttachmentChunkAck || command == Command::AttachmentReceipt)
	{
		const auto transferId = message.argument(Argument::TransferId).toUuid();
		const auto conversationId = message.argument(Argument::ConversationId).toUuid();
		const auto context = m_conversationContexts.constFind(conversationId);
		if (transferId.isNull() || m_teacherAttachmentTransfers.value(transferId) != conversationId ||
			context == m_conversationContexts.cend() || server.isMessageContextAuthorized(context.value()) == false)
		{
			return true;
		}
		if (command == Command::TeacherAttachmentAccept)
		{
			m_acceptedTeacherAttachmentTransfers.insert(transferId);
		}
		else if (command == Command::TeacherAttachmentChunkAck)
		{
			if (m_acceptedTeacherAttachmentTransfers.contains(transferId) == false ||
				message.argument(Argument::ChunkIndex).toUInt() > (MaximumAttachmentSize / AttachmentChunkSize)) return true;
		}
		else
		{
			m_teacherAttachmentTransfers.remove(transferId);
			m_acceptedTeacherAttachmentTransfers.remove(transferId);
		}
		server.sendFeatureMessageReply(context.value(), message);
		return true;
	}
	if (command == Command::StudentAttachmentChunkAck || command == Command::AttachmentReceipt)
	{
		const auto transferId = message.argument(Argument::TransferId).toUuid();
		const auto conversationId = message.argument(Argument::ConversationId).toUuid();
		const auto context = m_conversationContexts.constFind(conversationId);
		if (transferId.isNull() || m_studentAttachmentTransfers.value(transferId) != conversationId ||
			context == m_conversationContexts.cend() || server.isMessageContextAuthorized(context.value()) == false) return true;
		if (command == Command::StudentAttachmentChunkAck)
		{
			if (!m_acceptedStudentAttachmentTransfers.contains(transferId) ||
				message.argument(Argument::ChunkIndex).toUInt() > (MaximumAttachmentSize / AttachmentChunkSize)) return true;
		}
		else
		{
			m_studentAttachmentTransfers.remove(transferId); m_acceptedStudentAttachmentTransfers.remove(transferId);
		}
		server.sendFeatureMessageReply(context.value(), message);
		return true;
	}
	if (command == Command::StudentHelpRequest)
	{
		if (m_serverChatGloballyDisabled || m_serverStudentChatDisabled) return true;
		const auto text = message.argument(Argument::Text).toString();
		const auto requestId = message.argument(Argument::RequestId).toUuid();
		if (isValidMessage(text) == false || requestId.isNull() || m_pendingHelpRequestIds.contains(requestId) ||
			m_pendingHelpRequestIds.size() >= MaximumPendingHelpRequests || allowHelpRequest() == false)
		{
			return true;
		}
		m_pendingHelpRequestIds.insert(requestId);
		FeatureMessage safeMessage(message);
		safeMessage.addArgument(Argument::Text, boundedMessage(text))
			.addArgument(Argument::Sender, QStringLiteral("Studente"));

		// Keep the request durable until a Master confirms that its own copy was saved.
		m_pendingHelpRequests.append(safeMessage);
		m_serverHelpQueuePersistenceHealthy =
			persistServerHelpQueue(m_pendingHelpRequests, m_pendingHelpRequestIds, m_serverHelpRequestStatuses);
		if (m_serverHelpQueuePersistenceHealthy == false)
		{
			// Do not expose a request to the Master until the server has a durable copy.
			return true;
		}

		for (auto it = m_masterContexts.begin(); it != m_masterContexts.end();)
		{
			if (server.isMessageContextAuthorized(*it) == false)
			{
				it = m_masterContexts.erase(it);
				continue;
			}

			server.sendFeatureMessageReply(*it, safeMessage);
			++it;
		}
		return true;
	}

	const auto conversationId = message.argument(Argument::ConversationId).toUuid();

	// StudentText comes from the authenticated session worker, not from a Master
	// connection. Route it to the Master context registered for this conversation.
	if (command == Command::StudentText)
	{
		const auto text = message.argument(Argument::Text).toString();
		const auto incomingMessageId = message.argument(Argument::MessageId).toUuid();
		// Preserve delivery if a mixed-version worker omits the optional message ID.
		const auto messageId = incomingMessageId.isNull() ? QUuid::createUuid() : incomingMessageId;
		const auto context = m_conversationContexts.constFind(conversationId);
		QString rejectionReason;
		if (conversationId.isNull() || isValidMessage(text) == false)
			rejectionReason = QStringLiteral("INVALID_MESSAGE");
		else if (m_serverChatGloballyDisabled || m_serverStudentChatDisabled)
			rejectionReason = QStringLiteral("CHAT_DISABLED");
		else if (m_serverStudentWritingBlocked || m_serverStudentRepliesBlocked)
			rejectionReason = QStringLiteral("WRITING_BLOCKED");
		else if (m_suspendedConversations.contains(conversationId))
			rejectionReason = QStringLiteral("SUSPENDED");
		else if (context == m_conversationContexts.cend())
			rejectionReason = QStringLiteral("NO_CONTEXT");
		else if (server.isMessageContextAuthorized(context.value()) == false)
			rejectionReason = QStringLiteral("CONTEXT_UNAUTHORIZED");
		else if (allowConversationMessage(conversationId) == false)
			rejectionReason = QStringLiteral("RATE_LIMIT");

		if (!rejectionReason.isEmpty())
		{
			qWarning() << "ClassroomChat SERVER_STUDENT_TEXT_REJECTED"
				<< conversationId << messageId << rejectionReason;
			if (!incomingMessageId.isNull())
			{
				server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(
					FeatureMessage{m_chatFeature.uid(), Command::DeliveryReceipt}
						.addArgument(Argument::ConversationId, conversationId)
						.addArgument(Argument::MessageId, incomingMessageId)
						.addArgument(Argument::Status, QStringLiteral("REJECTED:%1").arg(rejectionReason)));
			}
			return true;
		}

		FeatureMessage safeMessage(message);
		safeMessage.addArgument(Argument::MessageId, messageId)
			.addArgument(Argument::Text, boundedMessage(text))
			.addArgument(Argument::Sender, QStringLiteral("Studente"));
		const bool routed = server.sendFeatureMessageReply(context.value(), safeMessage);
		qWarning() << "ClassroomChat SERVER_STUDENT_TEXT_ROUTE"
			<< conversationId << messageId << routed;
		if (!routed)
		{
			server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(
				FeatureMessage{m_chatFeature.uid(), Command::DeliveryReceipt}
					.addArgument(Argument::ConversationId, conversationId)
					.addArgument(Argument::MessageId, messageId)
					.addArgument(Argument::Status, QStringLiteral("REJECTED:MASTER_ROUTE_FAILED")));
		}
		return true;
	}

	if (command == Command::DeliveryReceipt)
	{
		const auto messageId = message.argument(Argument::MessageId).toUuid();
		const auto context = m_conversationContexts.constFind(conversationId);
		if (conversationId.isNull() || messageId.isNull() || context == m_conversationContexts.cend() ||
			server.isMessageContextAuthorized(context.value()) == false)
		{
			return true;
		}
		server.sendFeatureMessageReply(context.value(), message);
		return true;
	}
	if (conversationId.isNull())
	{
		return true;
	}

	for (auto it = m_conversationContexts.begin(); it != m_conversationContexts.end();)
	{
		if (server.isMessageContextAuthorized(it.value()) == false)
		{
			m_conversationMessageTimes.remove(it.key());
			m_suspendedConversations.remove(it.key());
			it = m_conversationContexts.erase(it);
		}
		else
		{
			++it;
		}
	}

	if (command == Command::CloseConversation)
	{
		m_conversationContexts.remove(conversationId);
		m_conversationMessageTimes.remove(conversationId);
		m_suspendedConversations.remove(conversationId);
		return true;
	}

	if (command == Command::StudentAttachmentOffer || command == Command::StudentAttachmentChunk ||
		command == Command::StudentAttachmentFinish || command == Command::StudentAttachmentCancel)
	{
		const auto transferId = message.argument(Argument::TransferId).toUuid();
		const auto context = m_conversationContexts.constFind(conversationId);
		if (transferId.isNull() || context == m_conversationContexts.cend() || server.isMessageContextAuthorized(context.value()) == false)
		{
			return true;
		}
		const bool studentTransferBlocked = m_serverChatGloballyDisabled || m_serverStudentChatDisabled ||
			m_serverStudentWritingBlocked || m_serverStudentRepliesBlocked || m_suspendedConversations.contains(conversationId);
		if (studentTransferBlocked && command != Command::StudentAttachmentCancel)
		{
			// Reject the offer back to the authenticated student worker. The saved
			// conversation context belongs to the Master and must not receive this reply.
			if (command == Command::StudentAttachmentOffer)
			{
				server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(
					FeatureMessage{m_chatFeature.uid(), Command::StudentAttachmentReject}
						.addArgument(Argument::ConversationId, conversationId)
						.addArgument(Argument::TransferId, transferId)
						.addArgument(Argument::Status, QStringLiteral("BLOCKED")));
			}
			return true;
		}
		if (command == Command::StudentAttachmentOffer)
		{
			const auto fileSize = message.argument(Argument::FileSize).toLongLong();
			if (m_studentAttachmentTransfers.contains(transferId) ||
				m_studentAttachmentTransfers.size() >= MaximumActiveAttachmentTransfers + MaximumQueuedStudentAttachmentTransfers ||
				message.argument(Argument::FileName).toString().isEmpty() || fileSize <= 0 || fileSize > MaximumAttachmentSize ||
				message.argument(Argument::Sha256).toByteArray().size() != 32)
			{
				server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(
					FeatureMessage{m_chatFeature.uid(), Command::StudentAttachmentReject}
						.addArgument(Argument::ConversationId, conversationId)
						.addArgument(Argument::TransferId, transferId)
						.addArgument(Argument::Status, QStringLiteral("REJECTED")));
				return true;
			}
			m_studentAttachmentTransfers.insert(transferId, conversationId);
			server.sendFeatureMessageReply(context.value(), message);
			return true;
		}
		if (m_studentAttachmentTransfers.value(transferId) != conversationId ||
			(command != Command::StudentAttachmentCancel && !m_acceptedStudentAttachmentTransfers.contains(transferId))) return true;
		if (command == Command::StudentAttachmentChunk && (message.argument(Argument::Data).toByteArray().isEmpty() ||
			message.argument(Argument::Data).toByteArray().size() > AttachmentChunkSize)) return true;
		if (command == Command::StudentAttachmentCancel)
		{
			m_studentAttachmentTransfers.remove(transferId); m_acceptedStudentAttachmentTransfers.remove(transferId);
		}
		server.sendFeatureMessageReply(context.value(), message);
		return true;
	}
	if (command == Command::StudentText)
	{
		if (m_serverChatGloballyDisabled || m_serverStudentChatDisabled || m_serverStudentWritingBlocked || m_serverStudentRepliesBlocked) return true;
		const auto text = message.argument(Argument::Text).toString();
		const auto context = m_conversationContexts.constFind(conversationId);
		if (isValidMessage(text) == false ||
			m_suspendedConversations.contains(conversationId) ||
			context == m_conversationContexts.cend() ||
			server.isMessageContextAuthorized(context.value()) == false ||
			allowConversationMessage(conversationId) == false)
		{
			return true;
		}

		FeatureMessage safeMessage(message);
		safeMessage.addArgument(Argument::Text, boundedMessage(text))
			.addArgument(Argument::Sender, QStringLiteral("Studente"));
		return server.sendFeatureMessageReply(context.value(), safeMessage);
	}

	return true;
}

void ClassroomChatFeaturePlugin::sendAsyncFeatureMessages(VeyonServerInterface& server,
													  const MessageContext& messageContext)
{
	if (messageContext.ioDevice() == nullptr ||
		server.isMessageContextAuthorized(messageContext) == false)
	{
		return;
	}

	observeMasterConnection(messageContext.connection());

	for (auto it = m_masterContexts.begin(); it != m_masterContexts.end();)
	{
		if (server.isMessageContextAuthorized(*it) == false)
		{
			it = m_masterContexts.erase(it);
		}
		else
		{
			++it;
		}
	}

	const auto alreadyKnown = std::any_of(m_masterContexts.cbegin(), m_masterContexts.cend(),
										  [&messageContext](const MessageContext& context) {
		return context.ioDevice() == messageContext.ioDevice() &&
			context.connection() == messageContext.connection();
	});
	if (alreadyKnown == false)
	{
		if (m_masterContexts.size() >= MaximumMasterContexts)
		{
			m_masterContexts.removeFirst();
		}
		m_masterContexts.append(messageContext);
	}

	// Delivery to the transport is not an application-level acknowledgement.
	// Retry persistence before allowing queued requests to be delivered again.
	if (m_pendingHelpRequests.isEmpty() == false && m_serverHelpQueuePersistenceHealthy == false)
	{
		m_serverHelpQueuePersistenceHealthy =
			persistServerHelpQueue(m_pendingHelpRequests, m_pendingHelpRequestIds, m_serverHelpRequestStatuses);
		if (m_serverHelpQueuePersistenceHealthy == false)
		{
			return;
		}
	}
	// Keep every request queued until the Master sends HelpRequestReceipt.
	for (const auto& pendingRequest : std::as_const(m_pendingHelpRequests))
	{
		server.sendFeatureMessageReply(messageContext, pendingRequest);
	}
}


void ClassroomChatFeaturePlugin::observeMasterConnection(QObject* connection)
{
	if (connection == nullptr || m_observedMasterConnections.contains(connection))
	{
		return;
	}

	m_observedMasterConnections.insert(connection);
	connect(connection, &QObject::destroyed, this, [this, connection]() {
		m_observedMasterConnections.remove(connection);

		for (auto it = m_conversationContexts.begin(); it != m_conversationContexts.end();)
		{
			if (it.value().connection() == nullptr || it.value().ioDevice() == nullptr)
			{
				m_conversationMessageTimes.remove(it.key());
				m_suspendedConversations.remove(it.key());
				it = m_conversationContexts.erase(it);
			}
			else
			{
				++it;
			}
		}

		for (auto it = m_masterContexts.begin(); it != m_masterContexts.end();)
		{
			if (it->connection() == nullptr || it->ioDevice() == nullptr)
			{
				it = m_masterContexts.erase(it);
			}
			else
			{
				++it;
			}
		}

		// The disconnected Master cannot receive administrative acknowledgements.
		// Remove only its reply contexts; worker commands already queued remain intact.
		for (auto it = m_pendingAdministrationContexts.begin(); it != m_pendingAdministrationContexts.end();)
		{
			if (it.value().connection() == nullptr || it.value().ioDevice() == nullptr)
			{
				it = m_pendingAdministrationContexts.erase(it);
			}
			else
			{
				++it;
			}
		}
	});
}


bool ClassroomChatFeaturePlugin::allowConversationMessage(const QUuid& conversationId)
{
	const auto now = QDateTime::currentMSecsSinceEpoch();
	auto& timestamps = m_conversationMessageTimes[conversationId];
	while (timestamps.isEmpty() == false && now - timestamps.first() >= MessageRateWindowMs)
	{
		timestamps.removeFirst();
	}
	if (timestamps.size() >= MaximumMessagesPerWindow)
	{
		return false;
	}
	timestamps.append(now);
	return true;
}


bool ClassroomChatFeaturePlugin::allowHelpRequest()
{
	const auto now = QDateTime::currentMSecsSinceEpoch();
	while (m_helpRequestTimes.isEmpty() == false && now - m_helpRequestTimes.first() >= HelpRateWindowMs)
	{
		m_helpRequestTimes.removeFirst();
	}
	if (m_helpRequestTimes.size() >= MaximumHelpRequestsPerWindow)
	{
		return false;
	}
	m_helpRequestTimes.append(now);
	return true;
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
		server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(
			FeatureMessage{m_chatFeature.uid(), m_serverChatGloballyDisabled
				? Command::DisableClassChat : Command::EnableClassChat});
		server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(
			FeatureMessage{m_chatFeature.uid(), m_serverStudentChatDisabled
				? Command::DisableStudentChat : Command::EnableStudentChat});
		server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(
			FeatureMessage{m_chatFeature.uid(), m_serverStudentWritingBlocked
				? Command::BlockStudentWriting : Command::UnblockStudentWriting});
		server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(
			FeatureMessage{m_chatFeature.uid(), m_serverStudentRepliesBlocked
				? Command::BlockStudentReplies : Command::UnblockStudentReplies});
		server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(
			FeatureMessage{m_chatFeature.uid(), m_serverTeacherMessagesBlocked
				? Command::BlockTeacherMessages : Command::UnblockTeacherMessages});
		// Replay the latest administrative state for every non-archived help request.
		// A student worker may have been offline when the teacher changed a status.
		for (auto it = m_serverHelpRequestStatuses.cbegin(); it != m_serverHelpRequestStatuses.cend(); ++it)
		{
			server.featureWorkerManager().sendMessageToUnmanagedSessionWorker(
				FeatureMessage{m_chatFeature.uid(), Command::HelpRequestStatus}
					.addArgument(Argument::RequestId, it.key())
					.addArgument(Argument::Status, it.value()));
		}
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
	if (command == Command::PauseConversation || command == Command::ResumeConversation ||
		command == Command::CloseConversation || command == Command::DisableClassChat ||
		command == Command::EnableClassChat || command == Command::DisableStudentChat ||
		command == Command::EnableStudentChat || command == Command::BlockStudentWriting ||
		command == Command::UnblockStudentWriting || command == Command::BlockStudentReplies ||
		command == Command::UnblockStudentReplies || command == Command::BlockTeacherMessages ||
		command == Command::UnblockTeacherMessages || command == Command::HelpRequestStatus)
	{
		return true;
	}

	if (command == Command::TeacherAttachmentOffer || command == Command::TeacherAttachmentAccept || command == Command::TeacherAttachmentChunk || command == Command::TeacherAttachmentChunkAck || command == Command::StudentAttachmentOffer || command == Command::StudentAttachmentAccept || command == Command::StudentAttachmentChunk || command == Command::StudentAttachmentChunkAck || command == Command::AttachmentReceipt || command == Command::TeacherAttachmentFinish || command == Command::StudentAttachmentFinish || command == Command::TeacherAttachmentCancel || command == Command::StudentAttachmentCancel)
	{
		qWarning() << "ClassroomChat WORKER_RX" << static_cast<int>(command)
			<< message.argument(Argument::ConversationId).toUuid()
			<< message.argument(Argument::TransferId).toUuid();
	}

	if (command == Command::DisableStudentChat || command == Command::EnableStudentChat ||
		command == Command::BlockStudentWriting || command == Command::UnblockStudentWriting ||
		command == Command::BlockStudentReplies || command == Command::UnblockStudentReplies ||
		command == Command::BlockTeacherMessages || command == Command::UnblockTeacherMessages)
	{
		if (command == Command::DisableStudentChat) m_studentChatIndividuallyDisabled = true;
		if (command == Command::EnableStudentChat) m_studentChatIndividuallyDisabled = false;
		if (command == Command::BlockStudentWriting) m_studentWritingBlocked = true;
		if (command == Command::UnblockStudentWriting) m_studentWritingBlocked = false;
		if (command == Command::BlockStudentReplies) m_studentRepliesBlocked = true;
		if (command == Command::UnblockStudentReplies) m_studentRepliesBlocked = false;
		if (command == Command::BlockTeacherMessages) m_studentTeacherMessagesBlocked = true;
		if (command == Command::UnblockTeacherMessages) m_studentTeacherMessagesBlocked = false;
		const bool canWrite = m_studentChatGloballyDisabled == false && m_studentChatIndividuallyDisabled == false && m_studentWritingBlocked == false;
		const bool canReply = canWrite && m_studentRepliesBlocked == false;
		if (m_studentSendButton) m_studentSendButton->setEnabled(canReply && m_studentConversationSuspended == false);
		if (m_studentAttachButton) m_studentAttachButton->setEnabled(canReply && !m_studentConversationId.isNull() && m_studentConversationSuspended == false);
		if (m_studentHelpButton) m_studentHelpButton->setEnabled(m_studentChatGloballyDisabled == false && m_studentChatIndividuallyDisabled == false);
		if (m_studentInput) m_studentInput->setEnabled(canWrite);
		appendStudentMessage(tr("Sistema"), command == Command::BlockTeacherMessages
			? tr("Ricezione dei messaggi del docente bloccata.")
			: (command == Command::UnblockTeacherMessages
				? tr("Ricezione dei messaggi del docente consentita.")
				: (m_studentChatIndividuallyDisabled
			? tr("Chat disabilitata individualmente dal docente.")
			: (m_studentWritingBlocked ? tr("Scrittura chat bloccata dal docente. Puoi comunque inviare una richiesta di aiuto.")
				: (m_studentRepliesBlocked ? tr("Risposte ai messaggi del docente bloccate. Puoi comunque inviare richieste di aiuto.")
					: tr("Autorizzazioni chat ripristinate."))))));
		const auto requestId = message.argument(Argument::RequestId).toUuid();
		if (requestId.isNull() == false)
			worker.sendFeatureMessageReply(FeatureMessage{m_chatFeature.uid(), Command::AdministrationApplied}
				.addArgument(Argument::RequestId, requestId)
				.addArgument(Argument::Status, static_cast<int>(command)));
		return true;
	}
	if (command == Command::DisableClassChat || command == Command::EnableClassChat)
	{
		m_studentChatGloballyDisabled = command == Command::DisableClassChat;
		if (m_studentSendButton) m_studentSendButton->setEnabled(m_studentChatGloballyDisabled == false && m_studentChatIndividuallyDisabled == false && m_studentWritingBlocked == false && m_studentRepliesBlocked == false && m_studentConversationSuspended == false);
		if (m_studentAttachButton) m_studentAttachButton->setEnabled(m_studentChatGloballyDisabled == false && m_studentChatIndividuallyDisabled == false && m_studentWritingBlocked == false && m_studentRepliesBlocked == false && m_studentConversationSuspended == false && m_studentConversationId.isNull() == false);
		if (m_studentHelpButton) m_studentHelpButton->setEnabled(m_studentChatGloballyDisabled == false && m_studentChatIndividuallyDisabled == false);
		if (m_studentInput) m_studentInput->setEnabled(m_studentChatGloballyDisabled == false && m_studentChatIndividuallyDisabled == false && m_studentWritingBlocked == false);
		appendStudentMessage(tr("Sistema"), m_studentChatGloballyDisabled
			? tr("Chat disattivata dal docente per la classe.")
			: tr("Chat riattivata dal docente."));
		const auto requestId = message.argument(Argument::RequestId).toUuid();
		if (requestId.isNull() == false)
			worker.sendFeatureMessageReply(FeatureMessage{m_chatFeature.uid(), Command::AdministrationApplied}
				.addArgument(Argument::RequestId, requestId)
				.addArgument(Argument::Status, static_cast<int>(command)));
		return true;
	}
	if (command == Command::DeliveryReceipt)
	{
		const auto messageId = message.argument(Argument::MessageId).toUuid();
		const auto receiptConversationId = message.argument(Argument::ConversationId).toUuid();
		if (!messageId.isNull() && receiptConversationId == m_studentConversationId &&
			m_pendingStudentDeliveryReceipts.remove(messageId) > 0)
		{
			const auto status = message.argument(Argument::Status).toString();
			if (status.startsWith(QStringLiteral("REJECTED:")))
			{
				const auto reason = status.mid(QStringLiteral("REJECTED:").size());
				QString explanation;
				if (reason == QStringLiteral("INVALID_MESSAGE"))
					explanation = tr("il messaggio non è valido.");
				else if (reason == QStringLiteral("CHAT_DISABLED"))
					explanation = tr("la chat è disattivata dal docente.");
				else if (reason == QStringLiteral("WRITING_BLOCKED"))
					explanation = tr("la scrittura è bloccata dal docente.");
				else if (reason == QStringLiteral("SUSPENDED"))
					explanation = tr("la conversazione è sospesa.");
				else if (reason == QStringLiteral("NO_CONTEXT") || reason == QStringLiteral("CONTEXT_UNAUTHORIZED"))
					explanation = tr("la connessione con il docente non è attiva. Riapri la chat.");
				else if (reason == QStringLiteral("RATE_LIMIT"))
					explanation = tr("hai raggiunto il limite temporaneo di invio. Riprova tra poco.");
				else if (reason == QStringLiteral("MASTER_CONVERSATION_NOT_FOUND"))
					explanation = tr("il docente non riconosce questa conversazione. Riapri la chat.");
				else
					explanation = tr("il messaggio non è stato inoltrato al docente.");
				updateStudentMessageDeliveryStatus(messageId, QStringLiteral("F"));
				appendStudentMessage(tr("Sistema"), tr("Il messaggio non è stato consegnato: %1").arg(explanation));
			}
			else
			{
				updateStudentMessageDeliveryStatus(messageId, QStringLiteral("R"));
			}
		}
		return true;
	}
	if (command == Command::StudentAttachmentAccept || command == Command::StudentAttachmentReject ||
		command == Command::StudentAttachmentChunkAck || command == Command::AttachmentReceipt)
	{
		const auto transferId = message.argument(Argument::TransferId).toUuid();
		if (transferId.isNull() || !m_studentAttachmentSenders.contains(transferId) ||
			message.argument(Argument::ConversationId).toUuid() != m_studentConversationId) return true;
		if (command == Command::StudentAttachmentAccept)
		{
			m_studentAcceptedAttachmentTransfers.insert(transferId);
			appendStudentMessage(tr("Allegato"), tr("Il docente ha accettato. Invio in corso..."));
			QTimer::singleShot(0, this, [this, transferId]() { sendNextStudentAttachmentChunk(transferId); });
		}
		else if (command == Command::StudentAttachmentChunkAck)
		{
			const auto index = message.argument(Argument::ChunkIndex).toUInt();
			if (!m_studentAttachmentAwaitingChunkAcks.contains(transferId) || m_studentAttachmentAwaitingChunkAcks.value(transferId) != index) return true;
			m_studentAttachmentAwaitingChunkAcks.remove(transferId);
			if (m_studentAttachmentLastChunkSent.remove(transferId) > 0)
				worker.sendFeatureMessageReply(FeatureMessage{m_chatFeature.uid(), Command::StudentAttachmentFinish}
					.addArgument(Argument::ConversationId, m_studentConversationId).addArgument(Argument::TransferId, transferId));
			else QTimer::singleShot(0, this, [this, transferId]() { sendNextStudentAttachmentChunk(transferId); });
		}
		else
		{
			const auto status = message.argument(Argument::Status).toString();
			appendStudentMessage(tr("Allegato"), command == Command::StudentAttachmentReject ? tr("Il docente non ha accettato il file.")
				: (status == QStringLiteral("SAVED") ? tr("File consegnato al docente.") : tr("Trasferimento non riuscito: %1").arg(status)));
			m_studentAcceptedAttachmentTransfers.remove(transferId);
			m_studentAttachmentSenders.remove(transferId); m_studentAttachmentAwaitingChunkAcks.remove(transferId);
			m_studentAttachmentLastChunkSent.remove(transferId);
		}
		return true;
	}
	if (command == Command::Initialize)
	{
		m_worker = &worker;
		showStudentDialog();
		return true;
	}
	if (command == Command::HelpRequestStatus)
	{
		const auto requestId = message.argument(Argument::RequestId).toUuid();
		const auto status = message.argument(Argument::Status).toString();
		static const QSet<QString> allowedStatuses{
			QStringLiteral("IN ATTESA"), QStringLiteral("PRESA IN CARICO"),
			QStringLiteral("RISOLTA"), QStringLiteral("ARCHIVIATA")
		};
		if (requestId.isNull() || m_studentHelpRequestIds.contains(requestId) == false ||
			allowedStatuses.contains(status) == false)
		{
			return true;
		}
		appendStudentMessage(tr("Stato richiesta di aiuto"), status);
		if (m_studentTrayIcon)
		{
			m_studentTrayIcon->showMessage(tr("Aggiornamento richiesta di aiuto"), status,
										   QSystemTrayIcon::Information, 5000);
		}
		if (status == QStringLiteral("ARCHIVIATA"))
		{
			m_studentHelpRequestIds.remove(requestId);
			if (persistStudentHelpRequestIds() == false)
			{
				m_studentHelpRequestIds.insert(requestId);
			}
		}
		return true;
	}

	const auto conversationId = message.argument(Argument::ConversationId).toUuid();
	if (conversationId.isNull())
	{
		return true;
	}

	switch (static_cast<int>(command))
	{
	case static_cast<int>(Command::OpenConversation):
	{
		m_worker = &worker;
		m_studentConversationId = conversationId;
		m_studentConversationSuspended = false;
		const bool canSendStudentAttachment = m_studentChatGloballyDisabled == false &&
			m_studentChatIndividuallyDisabled == false && m_studentWritingBlocked == false &&
			m_studentRepliesBlocked == false && m_studentConversationSuspended == false;
		if (m_studentSendButton)
		{
			m_studentSendButton->setEnabled(canSendStudentAttachment);
		}
		if (m_studentAttachButton)
		{
			m_studentAttachButton->setEnabled(canSendStudentAttachment);
		}
		showStudentDialog();
		appendStudentMessage(tr("Sistema"), tr("Chat collegata al docente."));
		return true;
	}

	case static_cast<int>(Command::TeacherAttachmentOffer):
	{
		const auto transferId = message.argument(Argument::TransferId).toUuid();
		ClassroomChatAttachmentReceiver::Result result = ClassroomChatAttachmentReceiver::Result::InvalidMetadata;
		if (conversationId == m_studentConversationId && !m_studentConversationSuspended &&
			!m_studentChatGloballyDisabled && !m_studentChatIndividuallyDisabled &&
			!m_studentTeacherMessagesBlocked && !transferId.isNull())
		{
			result = m_attachmentReceiver.begin(transferId,
				message.argument(Argument::FileName).toString(),
				message.argument(Argument::FileSize).toLongLong(),
				message.argument(Argument::Sha256).toByteArray(),
				ClassroomChatAttachmentReceiver::Destination::IncomingTeacherFiles);
		}
		const auto accepted = result == ClassroomChatAttachmentReceiver::Result::Success;
		worker.sendFeatureMessageReply(FeatureMessage{m_chatFeature.uid(),
			accepted ? Command::TeacherAttachmentAccept : Command::TeacherAttachmentReject}
			.addArgument(Argument::ConversationId, conversationId)
			.addArgument(Argument::TransferId, transferId)
			.addArgument(Argument::Status, accepted ? QStringLiteral("ACCEPTED") : QStringLiteral("REJECTED")));
		return true;
	}

	case static_cast<int>(Command::TeacherAttachmentChunk):
	{
		const auto transferId = message.argument(Argument::TransferId).toUuid();
		const auto result = conversationId == m_studentConversationId && !m_studentConversationSuspended &&
			!m_studentChatGloballyDisabled && !m_studentChatIndividuallyDisabled &&
			!m_studentTeacherMessagesBlocked
			? m_attachmentReceiver.append(transferId,
				message.argument(Argument::ChunkIndex).toUInt(),
				message.argument(Argument::Data).toByteArray())
			: ClassroomChatAttachmentReceiver::Result::UnknownTransfer;
		if (result != ClassroomChatAttachmentReceiver::Result::Success)
		{
			m_attachmentReceiver.cancel(transferId);
			worker.sendFeatureMessageReply(FeatureMessage{m_chatFeature.uid(), Command::AttachmentReceipt}
				.addArgument(Argument::ConversationId, conversationId)
				.addArgument(Argument::TransferId, transferId)
				.addArgument(Argument::Status, QStringLiteral("ERROR_CHUNK")));
		}
		else
		{
			worker.sendFeatureMessageReply(FeatureMessage{m_chatFeature.uid(), Command::TeacherAttachmentChunkAck}
				.addArgument(Argument::ConversationId, conversationId)
				.addArgument(Argument::TransferId, transferId)
				.addArgument(Argument::ChunkIndex, static_cast<int>(message.argument(Argument::ChunkIndex).toUInt()))
				.addArgument(Argument::Status, QStringLiteral("CHUNK_ACCEPTED")));
		}
		return true;
	}

	case static_cast<int>(Command::TeacherAttachmentFinish):
	{
		const auto transferId = message.argument(Argument::TransferId).toUuid();
		QString savedPath;
		const auto result = conversationId == m_studentConversationId && !m_studentConversationSuspended &&
			!m_studentChatGloballyDisabled && !m_studentChatIndividuallyDisabled &&
			!m_studentTeacherMessagesBlocked
			? m_attachmentReceiver.finish(transferId, &savedPath)
			: ClassroomChatAttachmentReceiver::Result::UnknownTransfer;
		if (result == ClassroomChatAttachmentReceiver::Result::Success)
		{
			const auto fileName = QFileInfo(savedPath).fileName();
			m_studentLastReceivedAttachmentDirectory = QFileInfo(savedPath).absolutePath();
			if (m_studentOpenAttachmentFolderButton)
			{
				m_studentOpenAttachmentFolderButton->setEnabled(true);
			}
			const bool wasHidden = m_studentDialog && m_studentDialog->isHidden();
			appendStudentMessage(tr("Allegato del docente"),
				tr("File ricevuto: %1. Premi «Apri cartella file» per aprire la cartella di destinazione.")
					.arg(fileName));
			if (wasHidden && m_studentTrayIcon)
			{
				m_studentTrayIcon->showMessage(tr("File ricevuto dal docente"), fileName,
					QSystemTrayIcon::Information, 5000);
			}
		}
		else
		{
			appendStudentMessage(tr("Allegato del docente"), tr("Ricezione del file non riuscita."));
		}
		worker.sendFeatureMessageReply(FeatureMessage{m_chatFeature.uid(), Command::AttachmentReceipt}
			.addArgument(Argument::ConversationId, conversationId)
			.addArgument(Argument::TransferId, transferId)
			.addArgument(Argument::Status, result == ClassroomChatAttachmentReceiver::Result::Success
				? QStringLiteral("SAVED") : QStringLiteral("ERROR_SAVE"))
			.addArgument(Argument::FileName, result == ClassroomChatAttachmentReceiver::Result::Success
				? QFileInfo(savedPath).fileName() : QString()));
		return true;
	}

	case static_cast<int>(Command::TeacherAttachmentCancel):
		m_attachmentReceiver.cancel(message.argument(Argument::TransferId).toUuid());
		return true;

	case static_cast<int>(Command::TeacherText):
		if (m_studentTeacherMessagesBlocked)
		{
			return true;
		}
		if (conversationId == m_studentConversationId)
		{
			const auto text = boundedMessage(message.argument(Argument::Text).toString());
			const bool wasHidden = m_studentDialog && m_studentDialog->isHidden();
			appendStudentMessage(tr("Docente"), text, message.argument(Argument::MessageId).toUuid(), QStringLiteral("R"));
			const auto messageId = message.argument(Argument::MessageId).toUuid();
			if (!messageId.isNull() && m_worker)
			{
				FeatureMessage receipt{m_chatFeature.uid(), Command::DeliveryReceipt};
				receipt.addArgument(Argument::ConversationId, conversationId)
					.addArgument(Argument::MessageId, messageId);
				m_worker->sendFeatureMessageReply(receipt);
			}
			if (m_studentDialog)
			{
				if (wasHidden && m_studentTrayIcon)
				{
					m_studentTrayIcon->showMessage(tr("Nuovo messaggio dal docente"), text,
												QSystemTrayIcon::Information, 5000);
				}
				m_studentDialog->showNormal();
				m_studentDialog->raise();
				m_studentDialog->activateWindow();
			}
		}
		return true;

	case static_cast<int>(Command::PauseConversation):
		if (conversationId == m_studentConversationId)
		{
			// Only an explicit pause from the teacher's administration panel is valid.
			if (message.argument(Argument::Status).toString() != QStringLiteral("MANUAL"))
			{
				qWarning() << "Classroom Chat: ignored non-manual student pause for" << conversationId;
				m_studentConversationSuspended = false;
				const bool canReply = m_studentChatGloballyDisabled == false &&
					m_studentChatIndividuallyDisabled == false && m_studentWritingBlocked == false &&
					m_studentRepliesBlocked == false && m_studentConversationId.isNull() == false;
				if (m_studentAttachButton) m_studentAttachButton->setEnabled(canReply);
				if (m_studentSendButton) m_studentSendButton->setEnabled(canReply);
				return true;
			}
			m_studentConversationSuspended = true;
			if (m_studentAttachButton) m_studentAttachButton->setEnabled(false);
			if (m_studentSendButton) m_studentSendButton->setEnabled(false);
			appendStudentMessage(tr("Sistema"), tr("Chat sospesa dal docente. Puoi comunque inviare una richiesta di aiuto."));
		}
		return true;

	case static_cast<int>(Command::ResumeConversation):
		if (conversationId == m_studentConversationId)
		{
			m_studentConversationSuspended = false;
			if (m_studentAttachButton) m_studentAttachButton->setEnabled(m_studentChatGloballyDisabled == false && m_studentChatIndividuallyDisabled == false && m_studentWritingBlocked == false && m_studentRepliesBlocked == false);
			if (m_studentSendButton)
			{
				m_studentSendButton->setEnabled(m_studentChatGloballyDisabled == false && m_studentChatIndividuallyDisabled == false && m_studentWritingBlocked == false && m_studentRepliesBlocked == false);
			}
			if (message.argument(Argument::Status).toString() != QStringLiteral("SYNC"))
			{
				appendStudentMessage(tr("Sistema"), tr("Chat riattivata dal docente."));
			}
		}
		return true;

	case static_cast<int>(Command::CloseConversation):
		if (conversationId == m_studentConversationId)
		{
			m_studentConversationId = QUuid{};
			m_studentConversationSuspended = false;
			if (m_studentAttachButton) m_studentAttachButton->setEnabled(false);
			const bool canWrite = m_studentChatGloballyDisabled == false &&
				m_studentChatIndividuallyDisabled == false && m_studentWritingBlocked == false;
			if (m_studentSendButton)
			{
				// With no active conversation, the normal send action must stay disabled.
				m_studentSendButton->setEnabled(false);
			}
			if (m_studentInput)
			{
				m_studentInput->setEnabled(canWrite);
			}
			if (m_studentHelpButton)
			{
				m_studentHelpButton->setEnabled(m_studentChatGloballyDisabled == false && m_studentChatIndividuallyDisabled == false);
			}
			appendStudentMessage(tr("Sistema"), tr("Conversazione terminata. Puoi chiedere aiuto quando vuoi."));
		}
		return true;

	default:
		return true;
	}

	return true;
}