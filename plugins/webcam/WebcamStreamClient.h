// SPDX-FileCopyrightText: 2026 Veyon Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QByteArray>
#include <QImage>
#include <QObject>

class QTcpSocket;
class WebcamAudioPlayer;

class WebcamStreamClient : public QObject
{
	Q_OBJECT
public:
	WebcamStreamClient(const QString& host, int port, const QByteArray& accessToken, QObject* parent = nullptr);
	~WebcamStreamClient() override;

	void start();
	void stop();

	void setAudioMuted(bool muted);
	bool isAudioMuted() const;

Q_SIGNALS:
	void connectedAndAuthenticated();
	void videoFrameReceived(const QImage& frame);
	void disconnectedFromServer();

private:
	void onConnected();
	void onReadyRead();
	void onDisconnected();

	static constexpr int SocketReceiveBufferBytes = 4 * 1024 * 1024;

	QString m_host;
	int m_port{0};
	QByteArray m_accessToken;
	QTcpSocket* m_socket{nullptr};
	WebcamAudioPlayer* m_audioPlayer{nullptr};
	QByteArray m_readBuffer;
	bool m_authenticated{false};
};
