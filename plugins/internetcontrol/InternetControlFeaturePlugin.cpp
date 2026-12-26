// SPDX-License-Identifier: GPL-2.0-or-later
#include "InternetControlFeaturePlugin.h"

#include <QMessageBox>
#include <QPushButton>
#include <QAbstractButton>
#include <QStringList>
#include <QDateTime>
#include <QSettings>
#include <QUuid>
#include <QDialog>
#include <QHeaderView>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <QAbstractItemView>
#include <QTimer>

#include "InternetControlSubnetCalculatorDialog.h"
#include "InternetControlNetworkProfilesDialog.h"

#include "ComputerControlInterface.h"
#include "InternetControlPolicy.h"
#include "VeyonMasterInterface.h"
#include "VeyonServerInterface.h"
#include "FeatureWorkerManager.h"
#include "VeyonWorkerInterface.h"
#include "VeyonCore.h"


namespace
{
QMessageBox::StandardButton askInternetControl(QWidget* parent, QStringList* trustedSubnets)
{
	for (;;)
	{
		QMessageBox box(QMessageBox::Question, QObject::tr("Internet Control"),
			QObject::tr("Sì: blocca Internet sui computer selezionati.\nNo: ripristina l'accesso a Internet."),
			QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, parent);
		QAbstractButton* calculator = box.addButton(QObject::tr("Calcola subnet"), QMessageBox::ActionRole);
		QAbstractButton* networks = box.addButton(QObject::tr("Configura reti"), QMessageBox::ActionRole);
		box.exec();
		if (box.clickedButton() == networks)
		{
			InternetControlNetworkProfilesDialog dialog(parent);
			if (dialog.exec() == QDialog::Accepted && trustedSubnets)
				*trustedSubnets = dialog.subnets();
			continue;
		}
		if (box.clickedButton() == calculator)
		{
			InternetControlSubnetCalculatorDialog dialog(parent);
			dialog.exec();
			continue;
		}
		if (box.clickedButton() == box.button(QMessageBox::Yes))
			return QMessageBox::Yes;
		if (box.clickedButton() == box.button(QMessageBox::No))
			return QMessageBox::No;
		return QMessageBox::Cancel;
	}
}
}

InternetControlFeaturePlugin::InternetControlFeaturePlugin(QObject* parent) :
	QObject(parent),
	m_feature(QStringLiteral("InternetControl"),
			  Feature::Flag::Action | Feature::Flag::AllComponents,
			  Feature::Uid("8d3c7f61-0a62-4b9d-9f4e-6b9b01c9a102"),
			  Feature::Uid(),
			  tr("Internet Control"), {}, tr("Block or restore Internet access on selected computers."),
			  QStringLiteral(":/internetcontrol/internet.xpm")),
	m_features({m_feature})
{
#ifdef Q_OS_WIN
	// A managed system worker can be restarted independently of the server.
	// Reconcile only this plugin's persisted WFP policy when the worker starts.
	if (VeyonCore::component() == VeyonCore::Component::Worker)
	{
		QSettings settings(QSettings::SystemScope, QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-InternetControl"));
		if (settings.contains(QStringLiteral("blocked")))
		{
			const bool blocked = settings.value(QStringLiteral("blocked")).toBool();
			const auto subnets = settings.value(QStringLiteral("trustedSubnets")).toStringList();
			if (InternetControlPolicy::setInternetBlocked(blocked, blocked ? subnets : QStringList{}) == false)
				qWarning() << "Internet Control: unable to reconcile persisted WFP policy when worker starts.";
		}
	}
#endif
}

bool InternetControlFeaturePlugin::controlFeature(Feature::Uid featureUid, Operation operation,
												  const QVariantMap& arguments,
												  const ComputerControlInterfaceList& interfaces)
{
	Q_UNUSED(arguments)
	if (featureUid != m_feature.uid() || operation == Operation::Initialize)
		return false;
	Command command = Command::BlockInternet;
	QStringList trustedSubnets;
	if (operation == Operation::Stop)
		command = Command::AllowInternet;
	else
	{
		const auto answer = askInternetControl(nullptr, &trustedSubnets);
		if (answer == QMessageBox::Cancel)
			return false;
		command = answer == QMessageBox::Yes ? Command::BlockInternet : Command::AllowInternet;
	}
	auto targetInterfaces = interfaces;
	targetInterfaces.removeLocalHostInterfaces();
	FeatureMessage message{m_feature.uid(), command};
	const auto requestId = QUuid::createUuid().toString(QUuid::WithoutBraces);
	message.addArgument(1, requestId);
	if (command == Command::BlockInternet)
		message.addArgument(0, trustedSubnets);
	for (const auto& computerInterface : targetInterfaces)
	{
		markMasterRequestPending(requestId, computerInterface->computerName());
		computerInterface->sendFeatureMessage(message);
	}
	return true;
}

bool InternetControlFeaturePlugin::startFeature(VeyonMasterInterface& master, const Feature& feature,
												const ComputerControlInterfaceList& interfaces)
{
	Q_UNUSED(master)
	if (feature.uid() != m_feature.uid())
		return false;
	QStringList trustedSubnets;
	const auto answer = askInternetControl(nullptr, &trustedSubnets);
	if (answer == QMessageBox::Cancel)
		return false;
	const auto command = answer == QMessageBox::Yes ? Command::BlockInternet : Command::AllowInternet;
	auto targetInterfaces = interfaces;
	targetInterfaces.removeLocalHostInterfaces();
	FeatureMessage message{m_feature.uid(), command};
	const auto requestId = QUuid::createUuid().toString(QUuid::WithoutBraces);
	message.addArgument(1, requestId);
	if (command == Command::BlockInternet)
		message.addArgument(0, trustedSubnets);
	for (const auto& computerInterface : targetInterfaces)
	{
		markMasterRequestPending(requestId, computerInterface->computerName());
		computerInterface->sendFeatureMessage(message);
	}
	return true;
}

void InternetControlFeaturePlugin::markMasterRequestPending(const QString& requestId, const QString& computerName)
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

void InternetControlFeaturePlugin::updateMasterStatus(const QString& computerName, const QString& status, const QString& details)
{
	if (m_statusDialog.isNull())
	{
		auto* dialog = new QDialog;
		dialog->setAttribute(Qt::WA_DeleteOnClose);
		dialog->setWindowTitle(tr("Internet Control - Stato computer"));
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

bool InternetControlFeaturePlugin::handleFeatureMessage(ComputerControlInterface::Pointer computerControlInterface,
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
	// Ignore late replies belonging to an older command for the same computer.
	if (m_latestRequestByComputer.value(computerName) != requestId)
		return true;
	m_latestRequestByComputer.remove(computerName);

	const bool applied = command == Command::PolicyApplied;
	const bool blocked = message.argument(0).toBool();
	const auto status = applied
		? (blocked ? tr("Internet bloccato") : tr("Internet ripristinato"))
		: tr("Operazione non riuscita");
	const auto details = message.argument(2).toString();
	updateMasterStatus(computerName, status,
					   details.isEmpty() ? tr("Conferma ricevuta dal Worker.") : details);
	return true;
}

bool InternetControlFeaturePlugin::handleFeatureMessage(VeyonServerInterface& server, const MessageContext& messageContext, const FeatureMessage& message)
{
	if (message.featureUid() != m_feature.uid())
		return false;
	if (server.isMessageContextAuthorized(messageContext) == false)
		return true;

	const auto command = message.command<Command>();
	if (command != Command::BlockInternet && command != Command::AllowInternet)
		return true;
	const auto requestId = QUuid(message.argument(1).toString());
	if (requestId.isNull())
	{
		qWarning() << "Internet Control: rejecting request without a valid request ID.";
		return true;
	}
	if (command == Command::BlockInternet)
	{
		const auto subnets = message.argument(0).toStringList();
		if (subnets.size() > 32)
		{
			server.sendFeatureMessageReply(messageContext,
				FeatureMessage{m_feature.uid(), Command::PolicyFailed}
					.addArgument(1, requestId.toString(QUuid::WithoutBraces))
					.addArgument(2, QStringLiteral("too-many-subnets")));
			return true;
		}
	}

	// Discard contexts whose Master connection has gone away before adding another request.
	for (auto it = m_pendingMasterContexts.begin(); it != m_pendingMasterContexts.end();)
	{
		if (it.value().connection() == nullptr || it.value().ioDevice() == nullptr ||
			server.isMessageContextAuthorized(it.value()) == false)
		{
			it = m_pendingMasterContexts.erase(it);
		}
		else
		{
			++it;
		}
	}
	if (m_pendingMasterContexts.contains(requestId) || m_pendingMasterContexts.size() >= 256)
	{
		server.sendFeatureMessageReply(messageContext,
			FeatureMessage{m_feature.uid(), Command::PolicyFailed}
				.addArgument(1, requestId.toString(QUuid::WithoutBraces))
				.addArgument(2, QStringLiteral("too-many-pending-requests-or-duplicate-id")));
		return true;
	}

	// Keep the originating authenticated Master context so the Worker result can be
	// routed back to the exact computer tile that initiated this operation.
	m_pendingMasterContexts.insert(requestId, messageContext);
	// Bound retained Master contexts even if the Worker never returns a reply.
	QTimer::singleShot(30000, this, [this, requestId]() {
		m_pendingMasterContexts.remove(requestId);
	});
	server.featureWorkerManager().sendMessageToManagedSystemWorker(message);
	return true;
}

bool InternetControlFeaturePlugin::handleFeatureMessageFromWorker(VeyonServerInterface& server, const FeatureMessage& message)
{
	if (message.featureUid() != m_feature.uid())
		return false;
	const auto command = message.command<Command>();
	if (command != Command::PolicyApplied && command != Command::PolicyFailed)
		return false;

	const auto requestId = QUuid(message.argument(1).toString());
	if (requestId.isNull())
		return true;

	QSettings settings(QSettings::SystemScope, QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-InternetControl"));
	settings.setValue(QStringLiteral("lastRequestId"), requestId.toString(QUuid::WithoutBraces));
	settings.setValue(QStringLiteral("lastResult"), command == Command::PolicyApplied ? QStringLiteral("applied") : QStringLiteral("failed"));
	settings.setValue(QStringLiteral("lastError"), message.argument(2).toString());
	settings.setValue(QStringLiteral("lastUpdatedUtc"), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
	if (command == Command::PolicyApplied)
	{
		settings.setValue(QStringLiteral("blocked"), message.argument(0).toBool());
		settings.setValue(QStringLiteral("trustedSubnets"), message.argument(3).toStringList());
	}
	settings.sync();
	if (settings.status() != QSettings::NoError)
		qWarning() << "Internet Control: unable to persist worker policy acknowledgement.";

	// Route the application-level result back to the Master that requested this change.
	auto context = m_pendingMasterContexts.find(requestId);
	if (context != m_pendingMasterContexts.end())
	{
		if (server.isMessageContextAuthorized(context.value()))
		{
			const bool delivered = server.sendFeatureMessageReply(context.value(), message);
			if (delivered == false)
				qWarning() << "Internet Control: unable to deliver policy acknowledgement to Master.";
		}
		m_pendingMasterContexts.erase(context);
	}
	return true;
}

bool InternetControlFeaturePlugin::handleFeatureMessage(VeyonWorkerInterface& worker, const FeatureMessage& message)
{
	if (message.featureUid() != m_feature.uid())
		return false;
#ifdef Q_OS_WIN
	const auto command = message.command<Command>();
	if (command != Command::BlockInternet && command != Command::AllowInternet)
		return false;
	const auto requestId = message.argument(1).toString();
	const auto trustedSubnets = command == Command::BlockInternet ? message.argument(0).toStringList() : QStringList{};
	const bool blocked = command == Command::BlockInternet;
	const bool applied = InternetControlPolicy::setInternetBlocked(blocked, trustedSubnets);
	if (applied)
	{
		// Persist from the privileged worker before acknowledging the server. This
		// closes the crash window between WFP commit and the server receiving the reply.
		QSettings settings(QSettings::SystemScope, QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-InternetControl"));
		settings.setValue(QStringLiteral("blocked"), blocked);
		settings.setValue(QStringLiteral("trustedSubnets"), blocked ? trustedSubnets : QStringList{});
		settings.setValue(QStringLiteral("workerPolicyUpdatedUtc"), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
		settings.sync();
		if (settings.status() != QSettings::NoError)
			qWarning() << "Internet Control: unable to persist worker policy state.";
	}
	FeatureMessage reply{m_feature.uid(), applied ? Command::PolicyApplied : Command::PolicyFailed};
	reply.addArgument(0, command == Command::BlockInternet)
		.addArgument(1, requestId)
		.addArgument(2, applied ? QString() : QStringLiteral("wfp-policy-application-failed"))
		.addArgument(3, trustedSubnets);
	worker.sendFeatureMessageReply(reply);
	return applied;
#else
	Q_UNUSED(worker)
	return false;
#endif
}
