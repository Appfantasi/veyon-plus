// SPDX-License-Identifier: GPL-2.0-or-later
#include "InternetControlFeaturePlugin.h"

#include <QMessageBox>
#include <QAbstractButton>
#include <QStringList>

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
	if (operation == Operation::Stop)
		command = Command::AllowInternet;
	else
	{
		QStringList trustedSubnets;
		const auto answer = askInternetControl(nullptr, &trustedSubnets);
		if (answer == QMessageBox::Cancel)
			return false;
		command = answer == QMessageBox::Yes ? Command::BlockInternet : Command::AllowInternet;
	}
	auto targetInterfaces = interfaces;
	targetInterfaces.removeLocalHostInterfaces();
	FeatureMessage message{m_feature.uid(), command};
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
	if (command == Command::BlockInternet)
		message.addArgument(0, trustedSubnets);
	for (const auto& interface : targetInterfaces)
		interface->sendFeatureMessage(message);
	return true;
}

bool InternetControlFeaturePlugin::handleFeatureMessage(VeyonServerInterface& server, const MessageContext& messageContext, const FeatureMessage& message)
{
	Q_UNUSED(messageContext)
	if (message.featureUid() != m_feature.uid())
		return false;
	server.featureWorkerManager().sendMessageToManagedSystemWorker(message);
	return true;
}

bool InternetControlFeaturePlugin::handleFeatureMessage(VeyonWorkerInterface& worker, const FeatureMessage& message)
{
	Q_UNUSED(worker)
	if (message.featureUid() != m_feature.uid())
		return false;
#ifdef Q_OS_WIN
	const auto command = message.command<Command>();
	if (command == Command::BlockInternet)
		return InternetControlPolicy::setInternetBlocked(true, message.argument<QStringList>(0));
	if (command == Command::AllowInternet)
		return InternetControlPolicy::setInternetBlocked(false);
#endif
	return false;
}
