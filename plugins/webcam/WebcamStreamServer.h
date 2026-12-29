// SPDX-FileCopyrightText: 2026 Veyon Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QByteArray>
#include <QList>
#include <QTcpServer>

class QTcpSocket;

class WebcamStreamServer : public QTcpServer
{
	Q_OBJECT
public:
	explicit WebcamStreamServer(const QByteArray& accessToken, QObject* parent = nullptr);
	~WebcamStreamServer() override;

	bool startServer();
	void stopServer();

	int connectedClientCount() const;

public Q_SLOTS:
	void broadcastVideoFrame(const QByteArray& jpegData, int width, int height, quint64 timestampMs);
	void broadcastAudioChunk(const QByteArray& pcmData, quint64 timestampMs);

Q_SIGNALS:
	void clientCountChanged(int count);

private:
	struct ClientConnection {
		QTcpSocket* socket{nullptr};
		bool authenticated{false};
		QByteArray readBuffer;
	};

	void onNewConnection();
	void onClientReadyRead(QTcpSocket* socket);
	void onClientDisconnected(QTcpSocket* socket);
	void broadcastPacket(const QByteArray& packet, bool isVideo);

	static constexpr qint64 MaxClientVideoBacklogBytes = 4 * 1024 * 1024;
	static constexpr int SocketSendBufferBytes = 4 * 1024 * 1024;

	QByteArray m_accessToken;
	QList<ClientConnection> m_clients;
};
