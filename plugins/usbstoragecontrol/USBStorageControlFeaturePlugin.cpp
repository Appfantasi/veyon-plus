// SPDX-License-Identifier: GPL-2.0-or-later
#include "USBStorageControlFeaturePlugin.h"

#include <QMessageBox>
#include <QDialog>
#include <QHeaderView>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <QAbstractItemView>
#include <QTimer>
#include <QUuid>

#include "ComputerControlInterface.h"
#include "FeatureWorkerManager.h"
#include "USBStoragePolicy.h"
#include "VeyonCore.h"
#include "VeyonMasterInterface.h"
#include "VeyonServerInterface.h"
#include "VeyonWorkerInterface.h"

USBStorageControlFeaturePlugin::USBStorageControlFeaturePlugin(QObject* parent) :
	QObject(parent),
	m_feature(QStringLiteral("USBStorageControl"),
			  Feature::Flag::Action | Feature::Flag::AllComponents,
			  Feature::Uid("8d3c7f61-0a62-4b9d-9f4e-6b9b01c9b102"),
			  Feature::Uid(),
			  tr("USB Storage Control"), {},
			  tr("Block or restore USB storage devices on selected computers."),
			  QStringLiteral(":/usbstoragecontrol/usb-storage.xpm")),
	m_features({m_feature})
{
	connect(&m_enforcementTimer, &QTimer::timeout, this,
			&USBStorageControlFeaturePlugin::enforceWhileBlocked);
	m_enforcementTimer.setInterval(500);
	if (VeyonCore::component() == VeyonCore::Component::Worker)
	{
		if (USBStoragePolicy::isBlocked())
		{
			USBStoragePolicy::enforceOnPresentDevices();
			m_enforcementTimer.start();
		}
		else if (!USBStoragePolicy::restoreDevicesDisabledByPlugin())
			m_enforcementTimer.start();
	}
}

void USBStorageControlFeaturePlugin::enforceWhileBlocked()
{
#ifdef _WIN32
	if (USBStoragePolicy::isBlocked())
		USBStoragePolicy::enforceOnPresentDevices();
	else if (USBStoragePolicy::restoreDevicesDisabledByPlugin())
		m_enforcementTimer.stop();
#endif
}

bool USBStorageControlFeaturePlugin::controlFeature(Feature::Uid featureUid, Operation operation,
													const QVariantMap& arguments,
													const ComputerControlInterfaceList& interfaces)
{
	Q_UNUSED(arguments)
	if (featureUid != m_feature.uid() || operation == Operation::Initialize)
		return false;
	Command command = Command::BlockStorage;
	if (operation == Operation::Stop)
		command = Command::AllowStorage;
	else
	{
		const auto answer = QMessageBox::question(nullptr, tr("USB Storage Control"),
			tr("Sì: blocca i dispositivi di archiviazione USB sui computer selezionati.\nNo: ripristina i dispositivi bloccati."),
			QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, QMessageBox::Yes);
		if (answer == QMessageBox::Cancel)
			return false;
		command = answer == QMessageBox::Yes ? Command::BlockStorage : Command::AllowStorage;
	}
	auto targetInterfaces = interfaces;
	targetInterfaces.removeLocalHostInterfaces();
	const auto requestId = QUuid::createUuid().toString(QUuid::WithoutBraces);
	FeatureMessage message{m_feature.uid(), command};
	message.addArgument(0, requestId);
	for (const auto& computerInterface : targetInterfaces)
	{
		markMasterRequestPending(requestId, computerInterface->computerName());
		computerInterface->sendFeatureMessage(message);
	}
	return true;
}

bool USBStorageControlFeaturePlugin::startFeature(VeyonMasterInterface& master, const Feature& feature,
												   const ComputerControlInterfaceList& interfaces)
{
	Q_UNUSED(master)
	if (feature.uid() != m_feature.uid())
		return false;
	const auto answer = QMessageBox::question(nullptr, tr("USB Storage Control"),
		tr("Sì: blocca i dispositivi di archiviazione USB sui computer selezionati.\nNo: ripristina i dispositivi bloccati."),
		QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, QMessageBox::Yes);
	if (answer == QMessageBox::Cancel)
		return false;
	const auto command = answer == QMessageBox::Yes ? Command::BlockStorage : Command::AllowStorage;
	auto targetInterfaces = interfaces;
	targetInterfaces.removeLocalHostInterfaces();
	const auto requestId = QUuid::createUuid().toString(QUuid::WithoutBraces);
	FeatureMessage message{m_feature.uid(), command};
	message.addArgument(0, requestId);
	for (const auto& computerInterface : targetInterfaces)
	{
		markMasterRequestPending(requestId, computerInterface->computerName());
		computerInterface->sendFeatureMessage(message);
	}
	return true;
}

void USBStorageControlFeaturePlugin::markMasterRequestPending(const QString& requestId, const QString& computerName)
{
	m_latestRequestByComputer.insert(computerName, requestId);
	updateMasterStatus(computerName, tr("In attesa"), tr("Richiesta inviata al PC studente. Attendo conferma per 30 secondi."));
	QTimer::singleShot(30000, this, [this, requestId, computerName]() {
		if (m_latestRequestByComputer.value(computerName) != requestId)
			return;
		m_latestRequestByComputer.remove(computerName);
		updateMasterStatus(computerName, tr("Nessuna risposta"),
						  tr("Nessuna conferma entro 30 secondi. Verifica che il PC sia acceso e che i servizi Veyon siano attivi."));
	});
}

void USBStorageControlFeaturePlugin::updateMasterStatus(const QString& computerName, const QString& status, const QString& details)
{
	if (m_statusDialog.isNull())
	{
		auto* dialog = new QDialog;
		dialog->setAttribute(Qt::WA_DeleteOnClose);
		dialog->setWindowTitle(tr("USB Storage Control - Stato computer"));
		dialog->resize(620, 280);
		auto* layout = new QVBoxLayout(dialog);
		auto* table = new QTableWidget(dialog);
		table->setColumnCount(3);
		table->setHorizontalHeaderLabels({tr("Computer"), tr("Stato"), tr("Dettagli")});
		table->setEditTriggers(QAbstractItemView::NoEditTriggers);
		table->setSelectionBehavior(QAbstractItemView::SelectRows);
		table->horizontalHeader()->setStretchLastSection(true);
		layout->addWidget(table);
		m_statusDialog = dialog;
		m_statusTable = table;
		connect(dialog, &QObject::destroyed, this, [this]() {
			m_statusDialog = nullptr;
			m_statusTable = nullptr;
		});
	}
	if (m_statusTable.isNull())
		return;
	int row = -1;
	for (int i = 0; i < m_statusTable->rowCount(); ++i)
	{
		const auto* item = m_statusTable->item(i, 0);
		if (item && item->text() == computerName)
		{
			row = i;
			break;
		}
	}
	if (row < 0)
	{
		row = m_statusTable->rowCount();
		m_statusTable->insertRow(row);
	}
	m_statusTable->setItem(row, 0, new QTableWidgetItem(computerName));
	m_statusTable->setItem(row, 1, new QTableWidgetItem(status));
	m_statusTable->setItem(row, 2, new QTableWidgetItem(details));
	m_statusTable->resizeColumnsToContents();
	m_statusDialog->show();
	m_statusDialog->raise();
}

bool USBStorageControlFeaturePlugin::handleFeatureMessage(ComputerControlInterface::Pointer computerControlInterface,
													const FeatureMessage& message)
{
	if (message.featureUid() != m_feature.uid())
		return false;
	const auto command = message.command<Command>();
	if (command != Command::PolicyApplied && command != Command::PolicyFailed)
		return false;
	if (computerControlInterface.isNull())
		return true;
	const auto computerName = computerControlInterface->computerName();
	const auto requestId = message.argument(1).toString();
	if (m_latestRequestByComputer.value(computerName) != requestId)
		return true;
	m_latestRequestByComputer.remove(computerName);
	const bool applied = command == Command::PolicyApplied;
	const bool blocked = message.argument(0).toBool();
	const auto status = applied
		? (blocked ? tr("Archiviazione USB bloccata") : tr("Archiviazione USB ripristinata"))
		: tr("Operazione non riuscita");
	const auto details = message.argument(2).toString();
	updateMasterStatus(computerName, status,
					   details.isEmpty() ? tr("Conferma ricevuta dal Worker.") : details);
	return true;
}

bool USBStorageControlFeaturePlugin::handleFeatureMessageFromWorker(VeyonServerInterface& server,
														 const FeatureMessage& message)
{
	if (message.featureUid() != m_feature.uid())
		return false;
	const auto command = message.command<Command>();
	if (command != Command::PolicyApplied && command != Command::PolicyFailed)
		return false;
	const auto requestId = QUuid(message.argument(1).toString());
	if (requestId.isNull())
		return true;
	auto context = m_pendingMasterContexts.find(requestId);
	if (context != m_pendingMasterContexts.end())
	{
		if (server.isMessageContextAuthorized(context.value()))
			server.sendFeatureMessageReply(context.value(), message);
		m_pendingMasterContexts.erase(context);
	}
	return true;
}

bool USBStorageControlFeaturePlugin::handleFeatureMessage(VeyonServerInterface& server,
														   const MessageContext& messageContext,
														   const FeatureMessage& message)
{
	if (message.featureUid() != m_feature.uid())
		return false;
	if (!server.isMessageContextAuthorized(messageContext))
		return true;
	const auto requestedCommand = message.command<Command>();
	if (requestedCommand != Command::BlockStorage && requestedCommand != Command::AllowStorage)
		return true;

	const auto requestId = QUuid(message.argument(0).toString());
	if (requestId.isNull())
		return true;
	if (m_pendingMasterContexts.contains(requestId) || m_pendingMasterContexts.size() >= 256)
	{
		server.sendFeatureMessageReply(messageContext,
			FeatureMessage{m_feature.uid(), Command::PolicyFailed}
				.addArgument(0, false)
				.addArgument(1, requestId.toString(QUuid::WithoutBraces))
				.addArgument(2, QStringLiteral("duplicate-or-too-many-pending-requests")));
		return true;
	}

	m_pendingMasterContexts.insert(requestId, messageContext);
	QTimer::singleShot(30000, this, [this, requestId]() {
		m_pendingMasterContexts.remove(requestId);
	});
	server.featureWorkerManager().sendMessageToManagedSystemWorker(message);
	return true;
}

bool USBStorageControlFeaturePlugin::handleFeatureMessage(VeyonWorkerInterface& worker,
														   const FeatureMessage& message)
{
	Q_UNUSED(worker)
	if (message.featureUid() != m_feature.uid())
		return false;
#ifdef _WIN32
	const auto command = message.command<Command>();
	if (command != Command::BlockStorage && command != Command::AllowStorage)
		return false;
	const bool blocked = command == Command::BlockStorage;
	const bool success = USBStoragePolicy::setBlocked(blocked);
	if (blocked || !success)
		m_enforcementTimer.start();
	else
		m_enforcementTimer.stop();

	FeatureMessage reply{m_feature.uid(), success ? Command::PolicyApplied : Command::PolicyFailed};
	reply.addArgument(0, blocked)
		.addArgument(1, message.argument(0).toString())
		.addArgument(2, success ? QString() : QStringLiteral("USB storage devnode could not be disabled; see Worker log for Windows PnP error codes; retrying"));
	worker.sendFeatureMessageReply(reply);
	return success;
#endif
	return false;
}
