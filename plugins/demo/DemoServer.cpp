// SPDX-FileCopyrightText: 2006-2026 Tobias Junghans <tobydox@veyon.io>
// SPDX-License-Identifier: GPL-2.0-or-later

#include <QTcpSocket>

#include "DemoConfiguration.h"
#include "DemoServer.h"
#ifdef VEYON_DEMO_SYSTEM_AUDIO
#include "DemoAudioProtocol.h"
#include <QtEndian>
#endif
#include "DemoServerConnection.h"
#include "PlatformNetworkFunctions.h"
#include "PlatformPluginInterface.h"
#include "VncClientProtocol.h"
#include "rfb/rfbproto.h"


DemoServer::DemoServer(int vncServerPort, const Password& vncServerPassword, const Password& demoAccessToken,
					   const DemoConfiguration& configuration, int demoServerPort, bool systemAudioEnabled, QObject* parent) :
	QTcpServer(parent),
	m_configuration(configuration),
	m_memoryLimit(m_configuration.memoryLimit() * BytesPerMB),
	m_keyFrameInterval(m_configuration.keyFrameInterval() * 1000),
	m_vncServerPort(vncServerPort),
	m_demoAccessToken(demoAccessToken),
	m_vncServerSocket(new QTcpSocket(this)),
	m_vncClientProtocol(new VncClientProtocol(m_vncServerSocket, vncServerPassword)),
	m_framebufferUpdateTimer(this),
	m_lastFullFramebufferUpdate(),
	m_requestFullFramebufferUpdate(false)
{
	auto bandwidthLimit = m_configuration.bandwidthLimit();
	if (bandwidthLimit == DefaultBandwidthLimit)
	{
		const auto networkSpeed = VeyonCore::platform().networkFunctions().networkInterfaceSpeedInMBitPerSecond(
			VeyonCore::platform().networkFunctions().defaultRouteNetworkInterface());
		if (networkSpeed > 10)
		{
			// standard Ethernet speeds?
			if (networkSpeed == 100 || networkSpeed == 1000 || networkSpeed == 2500)
			{
				// use half of the available bandwidth
				bandwidthLimit = (networkSpeed / 2) / 8;
			}
			else
			{
				// likely Wi-fi, so only use a quarter of the available bandwidth
				bandwidthLimit = (networkSpeed / 4) / 8;
			}
		}
	}

	m_maxKBytesPerSecond = std::max(1, bandwidthLimit) * BytesPerMB / BytesPerKB;

	connect(m_vncServerSocket, &QTcpSocket::readyRead, this, &DemoServer::readFromVncServer);

	connect(&m_framebufferUpdateTimer, &QTimer::timeout, this, &DemoServer::requestFramebufferUpdate);

	if (listen(QHostAddress::Any, demoServerPort) == false)
	{
		vCritical() << "could not listen to demo server port";
		return;
	}

	m_framebufferUpdateTimer.start(m_configuration.framebufferUpdateInterval());

	reconnectToVncServer();

#ifdef VEYON_DEMO_SYSTEM_AUDIO
	if (systemAudioEnabled)
	{
		const auto audioPortValue = demoServerPort + static_cast<int>(DemoAudioProtocol::AudioPortOffset);
		if (audioPortValue > 0 && audioPortValue <= 65535)
		{
			connect(&m_audioSourceServer, &QTcpServer::newConnection,
					this, &DemoServer::acceptAudioSourceConnections);

			const auto audioPort = static_cast<quint16>(audioPortValue);
			if (!m_audioSourceServer.listen(QHostAddress::LocalHost, audioPort))
			{
				vWarning() << "could not listen for local Demo audio source on port"
						   << audioPort << ":" << m_audioSourceServer.errorString();
			}
			else
			{
				vInfo() << "listening for authenticated local Demo audio source on port" << audioPort;
			}
		}
		else
		{
			vWarning() << "invalid local Demo audio port" << audioPortValue;
		}
	}
#else
	Q_UNUSED(systemAudioEnabled)
#endif
}



DemoServer::~DemoServer()
{
#ifdef VEYON_DEMO_SYSTEM_AUDIO
	m_audioSourceServer.close();
	if (m_audioSourceSocket)
	{
		m_audioSourceSocket->abort();
		m_audioSourceSocket = nullptr;
	}
#endif
	delete m_vncClientProtocol;
	delete m_vncServerSocket;
}



void DemoServer::terminate()
{
#ifdef VEYON_DEMO_SYSTEM_AUDIO
	m_audioSourceServer.close();
	if (m_audioSourceSocket)
	{
		m_audioSourceSocket->abort();
	}
#endif
	m_vncServerSocket->disconnect(this);

	const auto connections = findChildren<DemoServerConnection*>();
	if (connections.isEmpty())
	{
		deleteLater();
	}
	else
	{
		for (auto connection : connections)
		{
			connection->quit();
		}

		for (auto connection : connections)
		{
			connection->wait(ConnectionThreadWaitTime);
		}

		QTimer::singleShot(TerminateRetryInterval, this, &DemoServer::terminate);
	}
}



const QByteArray& DemoServer::serverInitMessage() const
{
	return m_vncClientProtocol->serverInitMessage();
}



void DemoServer::lockDataForRead()
{
	QElapsedTimer readLockTimer;
	readLockTimer.restart();

	m_dataLock.lockForRead();

	if (readLockTimer.elapsed() > 100)
	{
		vDebug() << "locking for read took" << readLockTimer.elapsed() << "ms in thread"
				 << QThread::currentThreadId();
	}
}



void DemoServer::incomingConnection(qintptr socketDescriptor)
{
	vDebug() << socketDescriptor;

	m_pendingConnectionSockets.append(socketDescriptor);

	if (m_vncClientProtocol->state() == VncClientProtocol::State::Running)
	{
		acceptPendingConnections();
	}
}



void DemoServer::acceptPendingConnections()
{
	while (m_pendingConnectionSockets.isEmpty() == false)
	{
		auto connection = new DemoServerConnection(this, m_demoAccessToken, m_pendingConnectionSockets.takeFirst());
		connect(connection, &DemoServerConnection::synchronizationLost, this, [this](int epochId) {
			if (epochId == m_epochId)
			{
				reconnectToVncServer();
			}
		});
		connect(connection, &QObject::destroyed, this, [this, connection]() {
			m_connections.removeAll(connection);
		});
		m_connections.append(connection);
	}
}



void DemoServer::reconnectToVncServer()
{
	vDebug();

	++m_epochId;

	for (const auto& connection : std::as_const(m_connections))
	{
		if (connection)
		{
			connection->quit();
		}
	}
	m_connections.clear();

	m_dataLock.lockForWrite();
	m_framebufferUpdateMessages.clear();
	m_fbuSequenceNumber = 0;
	m_bytesSinceLastQualityAdjust = 0;
	m_dataLock.unlock();

	disconnect(m_vncServerSocket, &QTcpSocket::disconnected, this, &DemoServer::reconnectToVncServer);
	m_vncServerSocket->abort();

	m_vncClientProtocol->reset();

	m_vncClientProtocol->start();

	m_vncServerSocket->connectToHost(QHostAddress::LocalHost, static_cast<quint16>(m_vncServerPort));

	connect(m_vncServerSocket, &QTcpSocket::disconnected, this, &DemoServer::reconnectToVncServer);
}



void DemoServer::readFromVncServer()
{
	if (m_vncClientProtocol->state() != VncClientProtocol::Running)
	{
		while (m_vncClientProtocol->read())
		{
		}

		if (m_vncClientProtocol->state() == VncClientProtocol::Running)
		{
			start();
		}
	}
	else
	{
		while (receiveVncServerMessage())
		{
		}
	}
}



void DemoServer::requestFramebufferUpdate()
{
	if (m_vncClientProtocol->state() != VncClientProtocol::Running)
	{
		vDebug() << "VNC client protocol not yet running";
		return;
	}

	if (m_requestFullFramebufferUpdate ||
		m_lastFullFramebufferUpdate.elapsed() >= m_keyFrameInterval)
	{
		vDebug() << "Requesting full framebuffer update";
		m_vncClientProtocol->requestFramebufferUpdate(false);
		m_lastFullFramebufferUpdate.restart();
		m_requestFullFramebufferUpdate = false;
	}
	else
	{
		m_vncClientProtocol->requestFramebufferUpdate(true);
	}
}



bool DemoServer::receiveVncServerMessage()
{
	if (m_vncClientProtocol->receiveMessage())
	{
		if (m_vncClientProtocol->lastMessageType() == rfbFramebufferUpdate)
		{
			enqueueFramebufferUpdateMessage(m_vncClientProtocol->lastMessage());
		}
		else
		{
			vWarning() << "skipping server message of type" << static_cast<int>(m_vncClientProtocol->lastMessageType());
		}

		return true;
	}

	return false;
}



void DemoServer::enqueueFramebufferUpdateMessage(const QByteArray& message)
{
	QElapsedTimer writeLockTime;
	writeLockTime.start();

	m_dataLock.lockForWrite();

	if (writeLockTime.elapsed() > 10)
	{
		vDebug() << "locking for write took" << writeLockTime.elapsed() << "ms";
	}

	discardUnusedFramebufferUpdateMessages();

	if (m_qualityAdjustTimer.elapsed() >= QualityAdjustInterval)
	{
		const auto totalKBytes = m_bytesSinceLastQualityAdjust / BytesPerKB;
		const auto kbytesPerSecond = qMax<int>(1, (totalKBytes * 1000) / m_qualityAdjustTimer.elapsed());
		const auto clientCount = qMax(1, m_connections.count());
		const auto totalKBytesPerSecond = kbytesPerSecond * clientCount;

		auto newQuality = m_quality;
		if (totalKBytesPerSecond > m_maxKBytesPerSecond)
		{
			newQuality = qMax(int(MinimumQuality),
							  m_quality - qMax(1, int(totalKBytesPerSecond / m_maxKBytesPerSecond)));
		}
		else if (totalKBytesPerSecond < m_maxKBytesPerSecond * 4 / 5)
		{
			newQuality = qMin(int(MaximumQuality),
							  m_quality + qMax(1, int(m_maxKBytesPerSecond / totalKBytesPerSecond)));
		}

		if (newQuality != m_quality)
		{
			setVncServerEncodings(newQuality);
		}

		vDebug() << "currently queued messages:" << m_framebufferUpdateMessages.size()
				 << "current queue size (KB):" << framebufferUpdateMessageQueueSize() / BytesPerKB
				 << "transferred in total (KB):" << totalKBytes
				 << "total bandwidth (KB/s):" << totalKBytesPerSecond << "of" << m_maxKBytesPerSecond
				 << "bandwidth per client (KB/s):" << kbytesPerSecond
				 << "quality" << m_quality;

		m_qualityAdjustTimer.restart();
		m_bytesSinceLastQualityAdjust = 0;
	}

	// one or more clients lagging so much behind that the message queue cannot be shrinked enough?
	const auto timestamp = QDateTime::currentMSecsSinceEpoch();
	const auto needReconnect = m_framebufferUpdateMessages.isEmpty() == false &&
		timestamp - m_framebufferUpdateMessages.constFirst().first > FramebufferUpdateMessageMaxAge;
	if (!needReconnect)
	{
		m_framebufferUpdateMessages.append({timestamp, message});
		m_bytesSinceLastQualityAdjust += message.size();
	}

	m_dataLock.unlock();

	if (needReconnect)
	{
		vWarning() << "restarting due to lagging or reconnected client";
		reconnectToVncServer();
	}
}



void DemoServer::discardUnusedFramebufferUpdateMessages()
{
	auto lowestFbuSequenceNumber = m_fbuSequenceNumber + m_framebufferUpdateMessages.count();

	for (const auto& connection : std::as_const(m_connections))
	{
		if (connection)
		{
			lowestFbuSequenceNumber = std::min(connection->fbuSequenceNumber(), lowestFbuSequenceNumber);
		}
	}

	if (lowestFbuSequenceNumber > m_fbuSequenceNumber)
	{
		const auto timestamp = QDateTime::currentMSecsSinceEpoch();

		const auto unusedMessagesCount = lowestFbuSequenceNumber - m_fbuSequenceNumber;
		for (qsizetype i = 0; i < unusedMessagesCount; ++i)
		{
			const auto age = timestamp - m_framebufferUpdateMessages.constFirst().first;
			if (age >= FramebufferUpdateMessageMinAge)
			{
				m_framebufferUpdateMessages.removeFirst();
				m_fbuSequenceNumber++;
			}
			else
			{
				break;
			}
		}
	}
}



qint64 DemoServer::framebufferUpdateMessageQueueSize() const
{
	qint64 size = 0;

	for (const auto& message : std::as_const(m_framebufferUpdateMessages))
	{
		size += message.second.size();
	}

	return size;
}


void DemoServer::enqueueAudioFrame(const QByteArray& packet)
{
	if (packet.isEmpty())
	{
		return;
	}

	QWriteLocker locker(&m_audioLock);
	m_audioFrames.append({m_nextAudioSequence++, packet});

	// Keep at most two seconds of encoded audio for clients that briefly lag.
	while (m_audioFrames.size() > 100)
	{
		m_audioFrames.removeFirst();
	}
}


quint64 DemoServer::nextAudioSequence() const
{
	QReadLocker locker(&m_audioLock);
	return m_nextAudioSequence;
}


QList<DemoServer::AudioFrame> DemoServer::audioFramesAfter(quint64& sequence) const
{
	QList<AudioFrame> frames;

	QReadLocker locker(&m_audioLock);
	if (m_audioFrames.isEmpty())
	{
		return frames;
	}

	if (sequence < m_audioFrames.constFirst().sequence)
	{
		sequence = m_audioFrames.constFirst().sequence;
	}

	for (const auto& frame : m_audioFrames)
	{
		if (frame.sequence >= sequence)
		{
			frames.append(frame);
			sequence = frame.sequence + 1;
		}
	}

	return frames;
}


#ifdef VEYON_DEMO_SYSTEM_AUDIO
void DemoServer::acceptAudioSourceConnections()
{
	while (m_audioSourceServer.hasPendingConnections())
	{
		auto socket = m_audioSourceServer.nextPendingConnection();
		if (m_audioSourceSocket)
		{
			auto previousSocket = m_audioSourceSocket;
			m_audioSourceSocket = nullptr;
			previousSocket->disconnect(this);
			previousSocket->abort();
			previousSocket->deleteLater();
		}

		m_audioSourceSocket = socket;
		m_audioSourceBuffer.clear();
		m_audioSourceAuthenticated = false;

		connect(socket, &QTcpSocket::readyRead,
				this, &DemoServer::readAudioSourceData);
		connect(socket, &QTcpSocket::disconnected, this, [this, socket]() {
			if (m_audioSourceSocket == socket)
			{
				m_audioSourceSocket = nullptr;
				m_audioSourceBuffer.clear();
				m_audioSourceAuthenticated = false;
			}
			socket->deleteLater();
		});
	}
}


void DemoServer::readAudioSourceData()
{
	if (m_audioSourceSocket == nullptr)
	{
		return;
	}

	m_audioSourceBuffer.append(m_audioSourceSocket->readAll());
	if (m_audioSourceBuffer.size() > 64 * 1024)
	{
		vWarning() << "local Demo audio source exceeded the input buffer limit";
		m_audioSourceSocket->abort();
		return;
	}

	if (!m_audioSourceAuthenticated)
	{
		constexpr qsizetype HeaderSize = 6;
		if (m_audioSourceBuffer.size() < HeaderSize)
		{
			return;
		}

		const auto* data = reinterpret_cast<const uchar*>(m_audioSourceBuffer.constData());
		const auto magic = qFromBigEndian<quint32>(data);
		const auto tokenSize = qFromBigEndian<quint16>(data + sizeof(quint32));
		if (tokenSize == 0 || tokenSize > 256)
		{
			vWarning() << "invalid local Demo audio authentication header";
			m_audioSourceSocket->abort();
			return;
		}

		if (m_audioSourceBuffer.size() < HeaderSize + tokenSize)
		{
			return;
		}

		const auto token = m_audioSourceBuffer.mid(HeaderSize, tokenSize);
		if (magic != DemoAudioProtocol::StreamMagic || token != m_demoAccessToken.toByteArray())
		{
			vWarning() << "rejected unauthenticated local Demo audio source";
			m_audioSourceSocket->abort();
			return;
		}

		m_audioSourceBuffer.remove(0, HeaderSize + tokenSize);
		m_audioSourceAuthenticated = true;
		vDebug() << "authenticated local Demo audio source";
	}

	while (m_audioSourceBuffer.size() >= static_cast<qsizetype>(sizeof(quint16)))
	{
		const auto* data = reinterpret_cast<const uchar*>(m_audioSourceBuffer.constData());
		const auto packetSize = qFromBigEndian<quint16>(data);
		if (packetSize == 0 || packetSize > DemoAudioProtocol::MaximumPacketSize)
		{
			vWarning() << "invalid Opus packet size from local Demo audio source:" << packetSize;
			m_audioSourceSocket->abort();
			return;
		}

		const auto frameSize = static_cast<qsizetype>(sizeof(quint16)) + packetSize;
		if (m_audioSourceBuffer.size() < frameSize)
		{
			return;
		}

		enqueueAudioFrame(m_audioSourceBuffer.mid(sizeof(quint16), packetSize));
		m_audioSourceBuffer.remove(0, frameSize);
	}
}
#endif



void DemoServer::start()
{
	vDebug();

	setVncServerPixelFormat();
	setVncServerEncodings(DefaultQuality);

	m_requestFullFramebufferUpdate = true;
	m_qualityAdjustTimer.restart();

	requestFramebufferUpdate();

	while (receiveVncServerMessage())
	{
	}

	acceptPendingConnections();
}



bool DemoServer::setVncServerPixelFormat()
{
	rfbPixelFormat format;

	format.bitsPerPixel = 32;
	format.depth = 24;
	format.bigEndian = qFromBigEndian<uint16_t>(1) == 1 ? true : false;
	format.trueColour = 1;
	format.redShift = 16;
	format.greenShift = 8;
	format.blueShift = 0;
	format.redMax = 0xff;
	format.greenMax = 0xff;
	format.blueMax = 0xff;
	format.pad1 = 0;
	format.pad2 = 0;

	m_vncClientProtocol->setPixelFormat(format);

	return m_vncClientProtocol->sendPixelFormat();
}



bool DemoServer::setVncServerEncodings(int quality)
{
	m_quality = quality;

	m_vncClientProtocol->setEncodings({rfbEncodingTight,
									   rfbEncodingZYWRLE,
									   rfbEncodingZRLE,
									   rfbEncodingUltra,
									   rfbEncodingCopyRect,
									   rfbEncodingHextile,
									   rfbEncodingCoRRE,
									   rfbEncodingRRE,
									   rfbEncodingRaw,
									   rfbEncodingCompressLevel9,
									   rfbEncodingQualityLevel0 + quality,
									   rfbEncodingNewFBSize,
									   rfbEncodingLastRect});

	return m_vncClientProtocol->sendEncodings();
}
