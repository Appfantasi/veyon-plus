// SPDX-License-Identifier: GPL-2.0-or-later
#include "InternetControlPlugin.h"

#include <QAbstractItemView>
#include <QDebug>
#include <QDialog>
#include <QHeaderView>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTimer>
#include <QVBoxLayout>

#include "ComputerControlInterface.h"
#include "FeatureWorkerManager.h"
#include "InternetControl.h"
#include "VeyonMasterInterface.h"
#include "VeyonServerInterface.h"
#include "VeyonWorkerInterface.h"

namespace
{
const Feature::Uid BlockInternetFeatureUid("8d3c7f61-0a62-4b9d-9f4e-6b9b01c9a102");
const Feature::Uid RestoreInternetFeatureUid("8d3c7f61-0a62-4b9d-9f4e-6b9b01c9a103");
}

InternetControlPlugin::InternetControlPlugin(QObject* parent) :
	QObject(parent),
	m_blockInternetFeature(
		QStringLiteral("InternetBlock"),
		Feature::Flag::Action | Feature::Flag::AllComponents,
		BlockInternetFeatureUid, Feature::Uid(),
		tr("Blocca Internet"), {},
		tr("Blocca l'accesso a Internet mantenendo la comunicazione sulla rete locale."),
		QStringLiteral(":/internetcontrol/internet.xpm")),
	m_restoreInternetFeature(
		QStringLiteral("InternetRestore"),
		Feature::Flag::Action | Feature::Flag::AllComponents,
		RestoreInternetFeatureUid, Feature::Uid(),
		tr("Ripristina Internet"), {},
		tr("Rimuove la regola Veyon e ripristina l'accesso a Internet."),
		QStringLiteral(":/internetcontrol/internet.xpm")),
	m_features({m_blockInternetFeature, m_restoreInternetFeature})
{
}

const FeatureList& InternetControlPlugin::featureList() const
{
	return m_features;
}

bool InternetControlPlugin::isInternetFeature(Feature::Uid featureUid)
{
	return featureUid == BlockInternetFeatureUid || featureUid == RestoreInternetFeatureUid;
}

bool InternetControlPlugin::controlFeature(
	Feature::Uid featureUid, Operation operation, const QVariantMap& arguments,
	const ComputerControlInterfaceList& computerControlInterfaces)
{
	Q_UNUSED(arguments)
	if (operation != Operation::Start || !isInternetFeature(featureUid))
		return false;

	const auto requestId = QUuid::createUuid().toString(QUuid::WithoutBraces);
	FeatureMessage message{featureUid, Command::Execute};
	message.addArgument(0, requestId);

	auto targets = computerControlInterfaces;
	targets.removeLocalHostInterfaces();
	for (const auto& computerInterface : targets)
	{
		if (computerInterface.isNull())
			continue;
		markMasterRequestPending(requestId, computerInterface->computerName());
		computerInterface->sendFeatureMessage(message);
	}
	return true;
}

bool InternetControlPlugin::startFeature(
	VeyonMasterInterface& master, const Feature& feature,
	const ComputerControlInterfaceList& computerControlInterfaces)
{
	Q_UNUSED(master)
	return controlFeature(feature.uid(), Operation::Start, {}, computerControlInterfaces);
}

void InternetControlPlugin::markMasterRequestPending(const QString& requestId, const QString& computerName)
{
	m_latestRequestByComputer.insert(computerName, requestId);
	updateMasterStatus(computerName, tr("In attesa"),
		tr("Richiesta inviata. Attendo la conferma del Worker di sistema."));
	QTimer::singleShot(30000, this, [this, requestId, computerName]() {
		if (m_latestRequestByComputer.value(computerName) != requestId)
			return;
		m_latestRequestByComputer.remove(computerName);
		updateMasterStatus(computerName, tr("Nessuna risposta"),
			tr("Nessuna conferma entro 30 secondi. Verifica PC e servizio Veyon."));
	});
}

void InternetControlPlugin::updateMasterStatus(
	const QString& computerName, const QString& status, const QString& details)
{
	if (m_statusDialog.isNull())
	{
		auto* dialog = new QDialog;
		dialog->setAttribute(Qt::WA_DeleteOnClose);
		dialog->setWindowTitle(tr("Internet Control - Stato computer"));
		dialog->resize(680, 300);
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
		if (item && item->text() == computerName) { row = i; break; }
	}
	if (row < 0) { row = m_statusTable->rowCount(); m_statusTable->insertRow(row); }
	m_statusTable->setItem(row, 0, new QTableWidgetItem(computerName));
	m_statusTable->setItem(row, 1, new QTableWidgetItem(status));
	m_statusTable->setItem(row, 2, new QTableWidgetItem(details));
	m_statusTable->resizeColumnsToContents();
	m_statusDialog->show();
	m_statusDialog->raise();
}

bool InternetControlPlugin::handleFeatureMessage(
	VeyonServerInterface& server, const MessageContext& messageContext, const FeatureMessage& message)
{
	if (!isInternetFeature(message.featureUid()))
		return false;
	if (message.command<Command>() != Command::Execute)
		return true;
	if (!server.isMessageContextAuthorized(messageContext))
	{
		qWarning() << "Internet Control: rejected unauthorised feature request.";
		return true;
	}

	const auto requestId = QUuid(message.argument(0).toString());
	if (requestId.isNull())
	{
		qWarning() << "Internet Control: rejected request with invalid request ID.";
		return true;
	}
	if (m_pendingMasterContexts.contains(requestId) || m_pendingMasterContexts.size() >= 256)
	{
		server.sendFeatureMessageReply(messageContext,
			FeatureMessage{message.featureUid(), Command::Failed}
				.addArgument(0, requestId.toString(QUuid::WithoutBraces))
				.addArgument(1, QStringLiteral("duplicate-request-or-pending-limit-reached")));
		return true;
	}

	m_pendingMasterContexts.insert(requestId, messageContext);
	QTimer::singleShot(30000, this, [this, requestId]() { m_pendingMasterContexts.remove(requestId); });

	// Veyon starts the managed system Worker, which executes with SYSTEM privileges.
	server.featureWorkerManager().sendMessageToManagedSystemWorker(message);
	return true;
}

bool InternetControlPlugin::handleFeatureMessageFromWorker(
	VeyonServerInterface& server, const FeatureMessage& message)
{
	if (!isInternetFeature(message.featureUid()))
		return false;
	const auto command = message.command<Command>();
	if (command != Command::Applied && command != Command::Failed)
		return false;

	const auto requestId = QUuid(message.argument(0).toString());
	if (requestId.isNull())
		return true;
	auto context = m_pendingMasterContexts.find(requestId);
	if (context == m_pendingMasterContexts.end())
		return true;

	if (server.isMessageContextAuthorized(context.value()))
	{
		if (!server.sendFeatureMessageReply(context.value(), message))
			qWarning() << "Internet Control: unable to return Worker result to Master.";
	}
	m_pendingMasterContexts.erase(context);
	return true;
}

bool InternetControlPlugin::handleFeatureMessage(
	ComputerControlInterface::Pointer computerControlInterface, const FeatureMessage& message)
{
	if (!isInternetFeature(message.featureUid()))
		return false;
	const auto command = message.command<Command>();
	if (command != Command::Applied && command != Command::Failed)
		return false;
	if (computerControlInterface.isNull())
		return true;

	const auto computerName = computerControlInterface->computerName();
	const auto requestId = message.argument(0).toString();
	if (m_latestRequestByComputer.value(computerName) != requestId)
		return true;
	m_latestRequestByComputer.remove(computerName);

	const bool blocked = message.featureUid() == BlockInternetFeatureUid;
	const QString status = command == Command::Applied
		? (blocked ? tr("Internet bloccato") : tr("Internet ripristinato"))
		: tr("Operazione non riuscita");
	updateMasterStatus(computerName, status, message.argument(1).toString());
	return true;
}

bool InternetControlPlugin::handleFeatureMessage(
	VeyonWorkerInterface& worker, const FeatureMessage& message)
{
	if (!isInternetFeature(message.featureUid()))
		return false;
	if (message.command<Command>() != Command::Execute)
		return false;

#ifdef _WIN32
	const bool block = message.featureUid() == BlockInternetFeatureUid;
	QString details;
	const bool applied = block
		? InternetControl::blockInternet(&details)
		: InternetControl::restoreInternet(&details);
	if (applied)
		qInfo() << "Internet Control:" << (block ? "Internet block rule applied." : "Internet access restored.");
	else
		qWarning() << "Internet Control: operation failed:" << details;

	FeatureMessage reply{message.featureUid(), applied ? Command::Applied : Command::Failed};
	reply.addArgument(0, message.argument(0).toString()).addArgument(1, details);
	worker.sendFeatureMessageReply(reply);
	return true;
#else
	Q_UNUSED(worker)
	return false;
#endif
}
