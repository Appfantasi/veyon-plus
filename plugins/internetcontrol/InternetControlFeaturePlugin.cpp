// SPDX-License-Identifier: GPL-2.0-or-later
#include "InternetControlFeaturePlugin.h"

#include <QMessageBox>
#include <QAbstractButton>
#include <QStringList>
#include <QDateTime>
#include <QSettings>
#include <QUuid>

#include "InternetControlSubnetCalculatorDialog.h"
#include "InternetControlNetworkProfilesDialog.h"

#include "ComputerControlInterface.h"
#include "InternetControlPolicy.h"
#include "VeyonMasterInterface.h"
#include "VeyonServerInterface.h"
#include "FeatureWorkerManager.h"
#include "VeyonWorkerInterface.h"


namespace
{
QMessageBox::StandardButton askInternetControl(QWidget* parent, QStringList* trustedSubnets)
{
	for (;;)
	{
		QMessageBox box(QMessageBox::Question, QObject::tr("Internet Control"),
			QObject::tr("Sì: blocca Internet sui computer selezionati.\nNo: ripristina l'accesso a Internet."),
			QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, parent);
		auto* calculator = box.addButton(QObject::tr("Calcola subnet"), QMessageBox::ActionRole);
		auto* networks = box.addButton(QObject::tr("Configura reti"), QMessageBox::ActionRole);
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
			  QStringLiteral(":/internetcontrol/internet.png")),
	m_features({m_feature})
{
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
	message.addArgument(1, QUuid::createUuid().toString(QUuid::WithoutBraces));
	if (command == Command::BlockInternet)
		message.addArgument(0, trustedSubnets);
	for (const auto& interface : targetInterfaces)
		interface->sendFeatureMessage(message);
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
	message.addArgument(1, QUuid::createUuid().toString(QUuid::WithoutBraces));
	if (command == Command::BlockInternet)
		message.addArgument(0, trustedSubnets);
	for (const auto& interface : targetInterfaces)
		interface->sendFeatureMessage(message);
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
	const auto requestId = QUuid(message.argument<QString>(1));
	if (requestId.isNull())
	{
		server.sendFeatureMessageReply(messageContext,
			FeatureMessage{m_feature.uid(), Command::PolicyFailed}
				.addArgument(1, QStringLiteral("invalid-request-id")));
		return true;
	}
	if (command == Command::BlockInternet)
	{
		const auto subnets = message.argument<QStringList>(0);
		if (subnets.size() > 32)
		{
			server.sendFeatureMessageReply(messageContext,
				FeatureMessage{m_feature.uid(), Command::PolicyFailed}
					.addArgument(1, requestId.toString(QUuid::WithoutBraces))
					.addArgument(2, QStringLiteral("too-many-subnets")));
			return true;
		}
	}
	server.featureWorkerManager().sendMessageToManagedSystemWorker(message);
	return true;
}

bool InternetControlFeaturePlugin::handleFeatureMessageFromWorker(VeyonServerInterface& server, const FeatureMessage& message)
{
	Q_UNUSED(server)
	if (message.featureUid() != m_feature.uid())
		return false;
	const auto command = message.command<Command>();
	if (command != Command::PolicyApplied && command != Command::PolicyFailed)
		return false;

	const auto requestId = QUuid(message.argument<QString>(1));
	if (requestId.isNull())
		return true;

	QSettings settings(QSettings::SystemScope, QStringLiteral("Appfantasi"), QStringLiteral("VeyonPlus-InternetControl"));
	settings.setValue(QStringLiteral("lastRequestId"), requestId.toString(QUuid::WithoutBraces));
	settings.setValue(QStringLiteral("lastResult"), command == Command::PolicyApplied ? QStringLiteral("applied") : QStringLiteral("failed"));
	settings.setValue(QStringLiteral("lastError"), message.argument<QString>(2));
	settings.setValue(QStringLiteral("lastUpdatedUtc"), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
	if (command == Command::PolicyApplied)
	{
		settings.setValue(QStringLiteral("blocked"), message.argument<bool>(0));
		settings.setValue(QStringLiteral("trustedSubnets"), message.argument<QStringList>(3));
	}
	settings.sync();
	if (settings.status() != QSettings::NoError)
		qWarning() << "Internet Control: unable to persist worker policy acknowledgement.";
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
	const auto requestId = message.argument<QString>(1);
	const auto trustedSubnets = command == Command::BlockInternet ? message.argument<QStringList>(0) : QStringList{};
	const bool applied = InternetControlPolicy::setInternetBlocked(command == Command::BlockInternet, trustedSubnets);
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
