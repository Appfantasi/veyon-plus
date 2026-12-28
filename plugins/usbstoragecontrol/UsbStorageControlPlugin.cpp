// SPDX-License-Identifier: GPL-2.0-or-later

#include "UsbStorageControlPlugin.h"

#include <QDebug>
#include <QTimer>
#include <QToolButton>
#include <QAction>
#include <QWidget>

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
			// Keep retrying an Allow operation that could not finish because a
			// USB device was disconnected or Windows was still starting its PnP stack.
			if (UsbControl::restoreUsbStorageDisabledByPlugin())
			{
				qInfo() << "USB Storage Control: all pending USB storage restores completed";
				m_enforcementTimer.stop();
			}
			else
			{
				qWarning() << "USB Storage Control: pending USB restore will be retried";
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
	const bool isBlock = feature.uid() ==
			Feature::Uid("8d3c7f61-0a62-4b9d-9f4e-6b9b01c9b102");
	const bool isAllow = feature.uid() ==
			Feature::Uid("8d3c7f61-0a62-4b9d-9f4e-6b9b01c9b103");
	if (!isBlock && !isAllow)
		return false;

	const bool sent = controlFeature(feature.uid(), Operation::Start, {}, computerControlInterfaces);
	if (!sent)
		return false;

	// Highlight the last USB command in the teacher's toolbar. Keep the
	// original stylesheet so the inactive button returns to its native look.
	if (QWidget* window = master.mainWindow())
	{
		const auto buttons = window->findChildren<QToolButton*>();
		for (QToolButton* button : buttons)
		{
			QString description = button->text() + QLatin1Char(' ') +
					button->toolTip() + QLatin1Char(' ') + button->accessibleName();
			if (QAction* action = button->defaultAction())
				description += QLatin1Char(' ') + action->text() +
						QLatin1Char(' ') + action->toolTip();

			const bool isBlockButton =
					description.contains(QStringLiteral("Blocca USB"), Qt::CaseInsensitive) ||
					description.contains(QStringLiteral("Disattiva USB"), Qt::CaseInsensitive) ||
					description.contains(QStringLiteral("Block USB"), Qt::CaseInsensitive) ||
					description.contains(QStringLiteral("Disable USB"), Qt::CaseInsensitive);
			const bool isAllowButton =
					description.contains(QStringLiteral("Consenti USB"), Qt::CaseInsensitive) ||
					description.contains(QStringLiteral("Attiva USB"), Qt::CaseInsensitive) ||
					description.contains(QStringLiteral("Allow USB"), Qt::CaseInsensitive) ||
					description.contains(QStringLiteral("Enable USB"), Qt::CaseInsensitive);
			if (!isBlockButton && !isAllowButton)
				continue;

			const char originalStyleProperty[] = "usbStorageOriginalStyleSheet";
			if (!button->property(originalStyleProperty).isValid())
				button->setProperty(originalStyleProperty, button->styleSheet());

			if ((isBlock && isBlockButton) || (isAllow && isAllowButton))
			{
				button->setStyleSheet(QStringLiteral(
					"QToolButton { background-color: #c9eaff; "
					"border: 1px solid #78bfe6; border-radius: 4px; }"));
				button->setProperty("usbStorageLastCommand", true);
			}
			else
			{
				button->setStyleSheet(button->property(originalStyleProperty).toString());
				button->setProperty("usbStorageLastCommand", false);
			}
		}
	}

	return true;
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
	// This handler runs in the managed system worker (LocalSystem), so PnP
	// operations and recovery retries are never started from the Master UI.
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
