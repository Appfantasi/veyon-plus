// SPDX-License-Identifier: GPL-2.0-or-later

#include "UsbStorageControlPlugin.h"

#include <QDebug>

#include "ComputerControlInterface.h"
#include "FeatureWorkerManager.h"
#include "UsbControl.h"
#include "UsbPolicy.h"
#include "VeyonMasterInterface.h"
#include "VeyonServerInterface.h"
#include "VeyonWorkerInterface.h"

UsbStorageControlPlugin::UsbStorageControlPlugin(QObject* parent) :
	QObject(parent),
	m_blockUsbFeature(
		QStringLiteral("UsbStorageBlock"),
		Feature::Flag::Action | Feature::Flag::AllComponents,
		Feature::Uid("8d3c7f61-0a62-4b9d-9f4e-6b9b01c9b102"),
		Feature::Uid(),
		tr("Blocca USB"),
		{},
		tr("Blocca i dispositivi di archiviazione USB sui computer selezionati."),
		QStringLiteral(":/usbstoragecontrol/usb-storage.xpm")),
	m_allowUsbFeature(
		QStringLiteral("UsbStorageAllow"),
		Feature::Flag::Action | Feature::Flag::AllComponents,
		Feature::Uid("8d3c7f61-0a62-4b9d-9f4e-6b9b01c9b103"),
		Feature::Uid(),
		tr("Consenti USB"),
		{},
		tr("Consente nuovamente l'uso dei dispositivi di archiviazione USB sui computer selezionati."),
		QStringLiteral(":/usbstoragecontrol/usb-storage.xpm")),
	m_features({m_blockUsbFeature, m_allowUsbFeature})
{
}

const FeatureList& UsbStorageControlPlugin::featureList() const
{
	return m_features;
}

bool UsbStorageControlPlugin::isUsbFeature(Feature::Uid featureUid)
{
	return featureUid == Feature::Uid("8d3c7f61-0a62-4b9d-9f4e-6b9b01c9b102") ||
			featureUid == Feature::Uid("8d3c7f61-0a62-4b9d-9f4e-6b9b01c9b103");
}

bool UsbStorageControlPlugin::controlFeature(
	Feature::Uid featureUid,
	Operation operation,
	const QVariantMap& arguments,
	const ComputerControlInterfaceList& computerControlInterfaces)
{
	Q_UNUSED(arguments)

	if (operation != Operation::Start || !isUsbFeature(featureUid))
		return false;

	const FeatureMessage message{featureUid, Command::Execute};
	sendFeatureMessage(message, computerControlInterfaces);
	return true;
}

bool UsbStorageControlPlugin::startFeature(
	VeyonMasterInterface& master,
	const Feature& feature,
	const ComputerControlInterfaceList& computerControlInterfaces)
{
	Q_UNUSED(master)

	return controlFeature(
		feature.uid(), Operation::Start, {}, computerControlInterfaces);
}

bool UsbStorageControlPlugin::handleFeatureMessage(
	VeyonServerInterface& server,
	const MessageContext& messageContext,
	const FeatureMessage& message)
{
	if (!isUsbFeature(message.featureUid()))
		return false;

	// Reject feature requests that do not originate from an authorized client.
	if (!server.isMessageContextAuthorized(messageContext))
	{
		qWarning() << "USB Storage Control: rejected unauthorised feature request";
		return true;
	}

	// This starts the managed system Worker when required. It runs with SYSTEM privileges.
	server.featureWorkerManager().sendMessageToManagedSystemWorker(message);
	return true;
}

bool UsbStorageControlPlugin::handleFeatureMessage(
	VeyonWorkerInterface& worker,
	const FeatureMessage& message)
{
	Q_UNUSED(worker)

	if (!isUsbFeature(message.featureUid()))
		return false;

#ifdef _WIN32
	const bool block = message.featureUid() ==
			Feature::Uid("8d3c7f61-0a62-4b9d-9f4e-6b9b01c9b102");

	// Apply both layers even if one reports an error, so the logs identify all failures.
	const bool policyOk = UsbPolicy::apply(block);
	const bool pnpOk = UsbControl::apply(block);

	if (policyOk && pnpOk)
	{
		qInfo() << "USB Storage Control:" << (block ? "USB storage blocked" : "USB storage allowed");
	}
	else
	{
		qWarning() << "USB Storage Control: operation completed with errors."
				   << "policyOk=" << policyOk << "pnpOk=" << pnpOk;
	}

	return true;
#else
	qWarning() << "USB Storage Control is only supported on Windows.";
	return true;
#endif
}
