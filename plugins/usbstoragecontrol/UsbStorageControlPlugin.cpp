// SPDX-License-Identifier: GPL-2.0-or-later

#include "UsbStorageControlPlugin.h"

#include <QDebug>
#include <QTimer>

#include "ComputerControlInterface.h"
#include "FeatureWorkerManager.h"
#include "UsbControl.h"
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
		QStringLiteral(":/usbstoragecontrol/usb-storage-blocked.xpm")),
	m_allowUsbFeature(
		QStringLiteral("UsbStorageAllow"),
		Feature::Flag::Action | Feature::Flag::AllComponents,
		Feature::Uid("8d3c7f61-0a62-4b9d-9f4e-6b9b01c9b103"),
		Feature::Uid(),
		tr("Consenti USB"),
		{},
		tr("Consente nuovamente l'uso dei dispositivi di archiviazione USB sui computer selezionati."),
		QStringLiteral(":/usbstoragecontrol/usb-storage-allowed.xpm")),
	m_features({m_blockUsbFeature, m_allowUsbFeature})
{
	m_enforcementTimer.setInterval(3000);
	connect(&m_enforcementTimer, &QTimer::timeout, this, [this]() {
#ifdef _WIN32
		if (UsbControl::isBlockActive())
		{
			if (!UsbControl::blockPresentUsbStorage())
				qWarning() << "USB Storage Control: periodic enforcement completed with errors";
		}
		else if (UsbControl::hasPendingRestore())
		{
			if (UsbControl::restoreUsbStorageDisabledByPlugin())
			{
				qInfo() << "USB Storage Control: all pending USB restores completed";
				m_enforcementTimer.stop();
			}
			else
			{
				qWarning() << "USB Storage Control: restore remains pending; retrying";
			}
		}
		else
		{
			m_enforcementTimer.stop();
		}
#endif
	});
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
	return controlFeature(feature.uid(), Operation::Start, {}, computerControlInterfaces);
}

bool UsbStorageControlPlugin::handleFeatureMessage(
	VeyonServerInterface& server,
	const MessageContext& messageContext,
	const FeatureMessage& message)
{
	if (!isUsbFeature(message.featureUid()))
		return false;

	if (!server.isMessageContextAuthorized(messageContext))
	{
		qWarning() << "USB Storage Control: rejected unauthorised feature request";
		return true;
	}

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
	// This callback is executed by the managed system worker (LocalSystem).
	// Resume block enforcement or unfinished restore work only in this context.
	if (UsbControl::isBlockActive() || UsbControl::hasPendingRestore())
		m_enforcementTimer.start();

	const bool block = message.featureUid() ==
			Feature::Uid("8d3c7f61-0a62-4b9d-9f4e-6b9b01c9b102");

	if (block)
	{
		const bool ok = UsbControl::apply(true);
		if (ok)
			qInfo() << "USB Storage Control: blocking enabled";
		else
			qWarning() << "USB Storage Control: initial block scan reported errors";
		if (!m_enforcementTimer.isActive())
			m_enforcementTimer.start();
	}
	else
	{
		m_enforcementTimer.stop();
		const bool ok = UsbControl::apply(false);
		if (ok)
		{
			qInfo() << "USB Storage Control: blocking disabled and owned devices restored";
		}
		else
		{
			qWarning() << "USB Storage Control: restore incomplete; pending device IDs retained";
			if (!UsbControl::isBlockActive() && UsbControl::hasPendingRestore())
				m_enforcementTimer.start();
		}
	}
	return true;
#else
	qWarning() << "USB Storage Control is only supported on Windows.";
	return true;
#endif
}
