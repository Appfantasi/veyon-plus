// SPDX-FileCopyrightText: 2026 Veyon Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "WebcamStreamServer.h"
#include "WebcamProtocol.h"

#include <QAbstractSocket>
#include <QTcpSocket>
#include <QtEndian>

WebcamStreamServer::WebcamStreamServer(const QByteArray& accessToken, QObject* parent) :
	QTcpServer(parent),
	m_accessToken(accessToken)
{
	connect(this, &QTcpServer::newConnection, this, &WebcamStreamServer::onNewConnection);
}

WebcamStreamServer::~WebcamStreamServer()
{
	stopServer();
}

bool WebcamStreamServer::startServer()
{
	if (isListening())
	{
		return true;
	}
	return listen(QHostAddress::Any, 0);
}

void WebcamStreamServer::stopServer()
{
	close();

	for (auto& client : m_clients)
	{
		if (client.socket)
		{
			client.socket->disconnect(this);
			client.socket->abort();
			client.socket->deleteLater();
		}
	}
	m_clients.clear();
	Q_EMIT clientCountChanged(0);
}

int WebcamStreamServer::connectedClientCount() const
{
	int count = 0;
	for (const auto& client : m_clients)
	{
		if (client.authenticated)
		{
			++count;
		}
	}
	return count;
}

void WebcamStreamServer::broadcastVideoFrame(const QByteArray& jpegData, int width, int height, quint64 timestampMs)
{
	const auto payload = WebcamProtocol::buildVideoPayload(timestampMs,
														   static_cast<quint32>(width),
														   static_cast<quint32>(height),
														   jpegData);
	const auto packet = WebcamProtocol::buildPacket(WebcamProtocol::PacketType::VideoFrame, payload);
	broadcastPacket(packet, true);
}

void WebcamStreamServer::broadcastAudioChunk(const QByteArray& pcmData, quint64 timestampMs)
{
	const auto payload = WebcamProtocol::buildAudioPayload(timestampMs, pcmData);
	const auto packet = WebcamProtocol::buildPacket(WebcamProtocol::PacketType::AudioChunk, payload);
	broadcastPacket(packet, false);
}

void WebcamStreamServer::onNewConnection()
{
	while (hasPendingConnections())
	{
		auto* socket = nextPendingConnection();
		if (!socket)
		{
			continue;
		}

		socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);
		socket->setSocketOption(QAbstractSocket::SendBufferSizeSocketOption, SocketSendBufferBytes);

		ClientConnection conn;
		conn.socket = socket;
		m_clients.append(conn);

		connect(socket, &QTcpSocket::readyRead, this, [this, socket]() {
			onClientReadyRead(socket);
		});
		connect(socket, &QTcpSocket::disconnected, this, [this, socket]() {
			onClientDisconnected(socket);
		});
	}
}

void WebcamStreamServer::onClientReadyRead(QTcpSocket* socket)
{
	for (auto& client : m_clients)
	{
		if (client.socket != socket)
		{
			continue;
		}

		client.readBuffer.append(socket->readAll());

		while (client.readBuffer.size() >= WebcamProtocol::HeaderSize)
		{
			const auto* hdr = reinterpret_cast<const uchar*>(client.readBuffer.constData());
			const quint32 magic = qFromLittleEndian<quint32>(hdr);
			if (magic != WebcamProtocol::Magic)
			{
				socket->abort();
				return;
			}

			const auto type = static_cast<WebcamProtocol::PacketType>(hdr[4]);
			const quint32 payloadSize = qFromLittleEndian<quint32>(hdr + 5);
			if (payloadSize > 1024 * 1024)
			{
				socket->abort();
				return;
			}

			if (client.readBuffer.size() < WebcamProtocol::HeaderSize + static_cast<int>(payloadSize))
			{
				break;
			}

			const QByteArray payload = client.readBuffer.mid(WebcamProtocol::HeaderSize, static_cast<int>(payloadSize));
			client.readBuffer.remove(0, WebcamProtocol::HeaderSize + static_cast<int>(payloadSize));

			if (type == WebcamProtocol::PacketType::AuthRequest)
			{
				if (payload == m_accessToken)
				{
					client.authenticated = true;
					socket->write(WebcamProtocol::buildPacket(WebcamProtocol::PacketType::AuthOk, {}));
					Q_EMIT clientCountChanged(connectedClientCount());
				}
				else
				{
					socket->abort();
					return;
				}
			}
		}
		break;
	}
}

void WebcamStreamServer::onClientDisconnected(QTcpSocket* socket)
{
	bool wasAuthenticated = false;
	for (int i = 0; i < m_clients.size(); ++i)
	{
		if (m_clients[i].socket == socket)
		{
			wasAuthenticated = m_clients[i].authenticated;
			m_clients.removeAt(i);
			break;
		}
	}
	socket->deleteLater();
	if (wasAuthenticated)
	{
		Q_EMIT clientCountChanged(connectedClientCount());
	}
}

void WebcamStreamServer::broadcastPacket(const QByteArray& packet, bool isVideo)
{
	for (const auto& client : std::as_const(m_clients))
	{
		if (!client.authenticated || !client.socket || client.socket->state() != QAbstractSocket::ConnectedState)
		{
			continue;
		}

		// Never throttle bandwidth; only drop stale video frames for a single lagging client
		if (isVideo && client.socket->bytesToWrite() > MaxClientVideoBacklogBytes)
		{
			continue;
		}

		client.socket->write(packet);
	}
}
