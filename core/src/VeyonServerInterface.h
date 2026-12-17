// SPDX-FileCopyrightText: 2018-2026 Tobias Junghans <tobydox@veyon.io>
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QString>

#include "VeyonCore.h"

class FeatureMessage;
class FeatureWorkerManager;
class MessageContext;

// clazy:excludeall=copyable-polymorphic

class VEYON_CORE_EXPORT VeyonServerInterface : public QObject
{
	Q_OBJECT
public:
	explicit VeyonServerInterface(QObject* parent) :
		QObject(parent)
	{
	}

	virtual ~VeyonServerInterface() = default;

	virtual FeatureWorkerManager& featureWorkerManager() = 0;
	virtual bool sendFeatureMessageReply(const MessageContext& context, const FeatureMessage& reply) = 0;

	// Returns the authenticated remote user only after both authentication and access control succeeded.
	virtual QString authenticatedClientUser(const MessageContext& context) const
	{
		Q_UNUSED(context)
		return {};
	}

	virtual int vncServerBasePort() const = 0;

	virtual void setMinimumFramebufferUpdateInterval(const MessageContext& context, int interval) = 0;

Q_SIGNALS:
	// Emitted when a remote client connection is closed; the pointer is only an identity token.
	void clientConnectionClosed(QObject* connection);
};
