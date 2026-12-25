// SPDX-License-Identifier: GPL-2.0-or-later
#include "USBStorageControlFeaturePlugin.h"

#include <QMessageBox>

#include "ComputerControlInterface.h"
#include "FeatureWorkerManager.h"
#include "USBStoragePolicy.h"
#include "VeyonCore.h"
#include "VeyonMasterInterface.h"
#include "VeyonServerInterface.h"

USBStorageControlFeaturePlugin::USBStorageControlFeaturePlugin(QObject* parent) :
	QObject(parent),
	m_feature(QStringLiteral("USBStorageControl"),
			  Feature::Flag::Action | Feature::Flag::AllComponents,
			  Feature::Uid("8d3c7f61-0a62-4b9d-9f4e-6b9b01c9b102"),
			  Feature::Uid(),
			  tr("USB Storage Control"), {},
			  tr("Block or restore USB storage devices on selected computers."),
			  QStringLiteral(":/usbstoragecontrol/usb-storage.png")),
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
			tr("Sì: blocca i dispositivi di archiviazione USB sui computer selezionati.\\nNo: ripristina i dispositivi bloccati."),
			QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, QMessageBox::Yes);
		if (answer == QMessageBox::Cancel)
			return false;
		command = answer == QMessageBox::Yes ? Command::BlockStorage : Command::AllowStorage;
	}
	auto targetInterfaces = interfaces;
	targetInterfaces.removeLocalHostInterfaces();
	const FeatureMessage message{m_feature.uid(), command};
	for (const auto& interface : targetInterfaces)
		interface->sendFeatureMessage(message);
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
	const FeatureMessage message{m_feature.uid(), command};
	for (const auto& interface : targetInterfaces)
		interface->sendFeatureMessage(message);
	return true;
}

bool USBStorageControlFeaturePlugin::handleFeatureMessage(VeyonServerInterface& server,
														   const MessageContext& messageContext,
														   const FeatureMessage& message)
{
	Q_UNUSED(messageContext)
	if (message.featureUid() != m_feature.uid())
		return false;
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
	if (command == Command::BlockStorage)
	{
		const bool success = USBStoragePolicy::setBlocked(true);
		m_enforcementTimer.start();
		return success;
	}
	if (command == Command::AllowStorage)
	{
		m_enforcementTimer.stop();
		const bool success = USBStoragePolicy::setBlocked(false);
		if (!success)
			m_enforcementTimer.start();
		return success;
	}
#endif
	return false;
}
