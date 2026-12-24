// SPDX-FileCopyrightText: 2006-2026 Tobias Junghans <tobydox@veyon.io>
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QByteArray>
#include <QObject>

#include "ComputerControlInterface.h"

class VncViewWidget;
#ifdef VEYON_DEMO_SYSTEM_AUDIO
class DemoAudioPlayer;
#endif

class DemoClient : public QObject
{
	Q_OBJECT
public:
	DemoClient(const QString& host, int port, bool fullscreen, QRect viewport, QObject* parent = nullptr);
	~DemoClient() override;

	ComputerControlInterface::Pointer computerControlInterface() const
	{
		return m_computerControlInterface;
	}

	bool playAudioPacket(const QByteArray& packet, int stream);

protected:
	bool eventFilter(QObject* watched, QEvent* event) override;

private:
	void viewDestroyed(QObject* obj);
	void resizeToplevelWidget();

	QWidget* m_toplevel{nullptr};

	ComputerControlInterface::Pointer m_computerControlInterface;
	VncViewWidget* m_vncView{nullptr};
#ifdef VEYON_DEMO_SYSTEM_AUDIO
	DemoAudioPlayer* m_audioPlayer{nullptr};
#endif
};
