// SPDX-FileCopyrightText: 2006-2026 Tobias Junghans <tobydox@veyon.io>
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QObject>
#include <QHostAddress>
#include <QUuid>

#include "ComputerControlInterface.h"

class VncViewWidget;
class DemoAudioReceiver;

class DemoClient : public QObject
{
	Q_OBJECT
public:
	DemoClient(const QString& host, int port, bool fullscreen, QRect viewport,
		   bool audioEnabled, const QHostAddress& audioGroup, quint16 audioPort,
		   const QUuid& audioSessionId, const QByteArray& audioAuthenticationKey,
		   QObject* parent = nullptr);
	~DemoClient() override;

protected:
	bool eventFilter(QObject* watched, QEvent* event) override;

private:
	void viewDestroyed(QObject* obj);
	void resizeToplevelWidget();

	QWidget* m_toplevel{nullptr};

	ComputerControlInterface::Pointer m_computerControlInterface;
	VncViewWidget* m_vncView{nullptr};
	DemoAudioReceiver* m_audioReceiver{nullptr};
};
