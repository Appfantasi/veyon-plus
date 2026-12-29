// SPDX-FileCopyrightText: 2026 Veyon Contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "WebcamStreamClient.h"
#include "WebcamAudioPlayer.h"
#include "WebcamProtocol.h"

#include <QAbstractSocket>
#include <QTcpSocket>
#include <QtEndian>

WebcamStreamClient::WebcamStreamClient(const QString& host, int port, const QByteArray& accessToken, QObject* parent) :
	QObject(parent),
	m_host(host),
	m_port(port),
	m_accessToken(accessToken),
	m_socket(new QTcpSocket(this)),
	m_audioPlayer(new WebcamAudioPlayer(this))
{
	m_socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);
	m_socket->setSocketOption(QAbstractSocket::ReceiveBufferSizeSocketOption, SocketReceiveBufferBytes);

	connect(m_socket, &QTcpSocket::connected, this, &WebcamStreamClient::onConnected);
	connect(m_socket, &QTcpSocket::readyRead, this, &WebcamStreamClient::onReadyRead);
	connect(m_socket, &QTcpSocket::disconnected, this, &WebcamStreamClient::onDisconnected);
}

WebcamStreamClient::~WebcamStreamClient()
{
	stop();
}

void WebcamStreamClient::start()
{
	m_authenticated = false;
	m_readBuffer.clear();
	m_audioPlayer->start();
	m_socket->connectToHost(m_host, static_cast<quint16>(m_port));
}

void WebcamStreamClient::stop()
{
	m_socket->disconnect(this);
	m_socket->abort();
	m_audioPlayer->stop();
}

void WebcamStreamClient::setAudioMuted(bool muted)
{
	m_audioPlayer->setMuted(muted);
}

bool WebcamStreamClient::isAudioMuted() const
{
	return m_audioPlayer->isMuted();
}

void WebcamStreamClient::onConnected()
{
	m_socket->write(WebcamProtocol::buildPacket(WebcamProtocol::PacketType::AuthRequest, m_accessToken));
}

void WebcamStreamClient::onReadyRead()
{
	m_readBuffer.append(m_socket->readAll());

	while (m_readBuffer.size() >= WebcamProtocol::HeaderSize)
	{
		const auto* hdr = reinterpret_cast<const uchar*>(m_readBuffer.constData());
		const quint32 magic = qFromLittleEndian<quint32>(hdr);
		if (magic != WebcamProtocol::Magic)
		{
			m_socket->abort();
			return;
		}

		const auto type = static_cast<WebcamProtocol::PacketType>(hdr[4]);
		const quint32 payloadSize = qFromLittleEndian<quint32>(hdr + 5);
		if (payloadSize > 16 * 1024 * 1024)
		{
			m_socket->abort();
			return;
		}

		if (m_readBuffer.size() < WebcamProtocol::HeaderSize + static_cast<int>(payloadSize))
		{
			break;
		}

		const QByteArray payload = m_readBuffer.mid(WebcamProtocol::HeaderSize, static_cast<int>(payloadSize));
		m_readBuffer.remove(0, WebcamProtocol::HeaderSize + static_cast<int>(payloadSize));

		switch (type)
		{
		case WebcamProtocol::PacketType::AuthOk:
			m_authenticated = true;
			Q_EMIT connectedAndAuthenticated();
			break;

		case WebcamProtocol::PacketType::VideoFrame:
			if (m_authenticated && payload.size() > 16)
			{
				const QByteArray jpegBytes = payload.mid(16);
				QImage img;
				if (img.loadFromData(jpegBytes, "JPEG"))
				{
					Q_EMIT videoFrameReceived(img);
				}
			}
			break;

		case WebcamProtocol::PacketType::AudioChunk:
			if (m_authenticated && payload.size() > 8)
			{
				m_audioPlayer->enqueuePcm(payload.mid(8));
			}
			break;

		default:
			break;
		}
	}
}

void WebcamStreamClient::onDisconnected()
{
	m_audioPlayer->stop();
	Q_EMIT disconnectedFromServer();
}
