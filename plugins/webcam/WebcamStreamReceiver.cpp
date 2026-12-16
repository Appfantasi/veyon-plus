#include "WebcamStreamReceiver.h"

#include <QNetworkDatagram>

#include <utility>

WebcamStreamReceiver::WebcamStreamReceiver(QObject* parent) :
    QObject(parent),
    m_socket(),
    m_expiryTimer(),
    m_clock()
{
    connect(&m_socket, &QUdpSocket::readyRead,
            this, &WebcamStreamReceiver::readPendingDatagrams);
    connect(&m_expiryTimer, &QTimer::timeout,
            this, &WebcamStreamReceiver::discardExpiredFrames);
    m_expiryTimer.setInterval(100);
}

bool WebcamStreamReceiver::start(const QHostAddress& groupAddress,
                                 quint16 port,
                                 const QUuid& sessionId,
                                 const QByteArray& authenticationKey,
                                 const QNetworkInterface& networkInterface)
{
    stop();

    if (groupAddress.protocol() != QAbstractSocket::IPv4Protocol ||
        !groupAddress.isMulticast() ||
        port == 0 ||
        sessionId.isNull() ||
        authenticationKey.size() != WebcamStreamProtocol::AuthenticationKeySize)
    {
        Q_EMIT receiverError(tr("Parametri multicast, chiave o identificativo sessione non validi."));
        return false;
    }

    m_groupAddress = groupAddress;
    m_sessionId = sessionId;
    m_authenticationKey = authenticationKey;
    m_networkInterface = networkInterface;

    if (!m_socket.bind(QHostAddress::AnyIPv4, port,
                       QUdpSocket::ShareAddress | QUdpSocket::ReuseAddressHint))
    {
        Q_EMIT receiverError(tr("Impossibile aprire la porta UDP: %1").arg(m_socket.errorString()));
        m_authenticationKey.clear();
        return false;
    }

    const bool joined = m_networkInterface.isValid()
        ? m_socket.joinMulticastGroup(m_groupAddress, m_networkInterface)
        : m_socket.joinMulticastGroup(m_groupAddress);

    if (!joined)
    {
        const QString error = m_socket.errorString();
        m_socket.close();
        m_authenticationKey.clear();
        Q_EMIT receiverError(tr("Impossibile entrare nel gruppo multicast: %1").arg(error));
        return false;
    }

    qInfo().noquote() << "Veyon Plus webcam multicast receiver joined:"
                      << m_groupAddress.toString() << ":" << port
                      << "interface" << m_networkInterface.name()
                      << m_networkInterface.humanReadableName()
                      << "index" << m_networkInterface.index()
                      << "local port" << m_socket.localPort();

    // key frames arrive as bursts of hundreds of datagrams which overflow the
    // small default buffer and corrupt the video
    m_socket.setSocketOption(QAbstractSocket::ReceiveBufferSizeSocketOption, 8 * 1024 * 1024);

    m_frames.clear();
    m_hasCompletedFrame = false;
    m_lastCompletedSequence = 0;
    m_lastCompletedTimestampUsec = 0;
    m_rawDatagramCount = 0;
    m_validDatagramCount = 0;
    m_rejectedDatagramCount = 0;
    m_sessionMismatchCount = 0;
    m_expiredFrameCount = 0;
    m_completedFrameCount = 0;
    m_completedKeyFrameCount = 0;
    m_clock.start();
    m_expiryTimer.start();
    return true;
}

void WebcamStreamReceiver::stop()
{
    m_expiryTimer.stop();

    if (m_socket.state() == QAbstractSocket::BoundState)
    {
        if (m_groupAddress.isMulticast())
        {
            if (m_networkInterface.isValid())
            {
                m_socket.leaveMulticastGroup(m_groupAddress, m_networkInterface);
            }
            else
            {
                m_socket.leaveMulticastGroup(m_groupAddress);
            }
        }
        m_socket.close();
    }

    m_frames.clear();
    m_hasCompletedFrame = false;
    m_lastCompletedSequence = 0;
    m_lastCompletedTimestampUsec = 0;
    m_groupAddress.clear();
    m_sessionId = QUuid();
    m_authenticationKey.clear();
    m_networkInterface = {};
    m_clock.invalidate();
}

bool WebcamStreamReceiver::isRunning() const
{
    return m_socket.state() == QAbstractSocket::BoundState &&
           m_expiryTimer.isActive() &&
           m_clock.isValid();
}

void WebcamStreamReceiver::readPendingDatagrams()
{
    while (m_socket.hasPendingDatagrams())
    {
        const qint64 pendingSize = m_socket.pendingDatagramSize();
        ++m_rawDatagramCount;
        if (pendingSize <= 0 || pendingSize > WebcamStreamProtocol::MaxDatagramSize)
        {
            ++m_rejectedDatagramCount;
            m_socket.receiveDatagram();
            continue;
        }

        const QNetworkDatagram datagram = m_socket.receiveDatagram();
        WebcamStreamProtocol::PacketHeader header;
        QByteArray payload;

        if (!datagram.isValid() ||
            !WebcamStreamProtocol::parseDatagram(
                datagram.data(), m_authenticationKey, &header, &payload))
        {
            ++m_rejectedDatagramCount;
            continue;
        }

        if (header.sessionId != m_sessionId)
        {
            ++m_sessionMismatchCount;
            continue;
        }

        if (header.packetCount > MaxPacketsPerFrame ||
            (header.flags & ~WebcamStreamProtocol::Flag::KeyFrame) != 0)
        {
            ++m_rejectedDatagramCount;
            continue;
        }

        ++m_validDatagramCount;

        // Reject completed or stale frames. This prevents a captured, correctly
        // authenticated UDP datagram sequence from being replayed in the session.
        if (m_hasCompletedFrame)
        {
            const quint32 sequenceDelta = header.frameSequence - m_lastCompletedSequence;
            if (sequenceDelta == 0 || sequenceDelta >= 0x80000000u ||
                header.timestampUsec <= m_lastCompletedTimestampUsec)
            {
                continue;
            }
        }

        const qint64 nowMs = m_clock.elapsed();
        auto it = m_frames.find(header.frameSequence);
        if (it == m_frames.end())
        {
            if (m_frames.size() >= MaxIncompleteFrames)
            {
                auto oldest = m_frames.begin();
                for (auto candidate = m_frames.begin(); candidate != m_frames.end(); ++candidate)
                {
                    if (candidate->lastUpdateMs < oldest->lastUpdateMs)
                    {
                        oldest = candidate;
                    }
                }
                m_frames.erase(oldest);
                ++m_expiredFrameCount;
            }

            FrameBuffer frame;
            frame.expectedPackets = header.packetCount;
            frame.timestampUsec = header.timestampUsec;
            frame.flags = header.flags;
            frame.packets.resize(header.packetCount);
            frame.lastUpdateMs = nowMs;
            it = m_frames.insert(header.frameSequence, std::move(frame));
        }

        FrameBuffer& frame = it.value();
        if (frame.expectedPackets != header.packetCount ||
            frame.timestampUsec != header.timestampUsec ||
            frame.flags != header.flags)
        {
            m_frames.erase(it);
            ++m_rejectedDatagramCount;
            continue;
        }

        if (!frame.packets.at(header.packetIndex).isEmpty())
        {
            continue;
        }

        if (frame.totalBytes + payload.size() > MaxFrameSize)
        {
            m_frames.erase(it);
            ++m_expiredFrameCount;
            continue;
        }

        frame.packets[header.packetIndex] = std::move(payload);
        frame.totalBytes += frame.packets.at(header.packetIndex).size();
        ++frame.receivedPackets;
        frame.lastUpdateMs = nowMs;

        if (frame.receivedPackets == frame.expectedPackets)
        {
            QByteArray accessUnit;
            accessUnit.reserve(frame.totalBytes);
            for (const QByteArray& packet : std::as_const(frame.packets))
            {
                accessUnit.append(packet);
            }

            const quint64 timestamp = frame.timestampUsec;
            const quint32 completedSequence = header.frameSequence;
            const bool keyFrame = (frame.flags & WebcamStreamProtocol::Flag::KeyFrame) != 0;
            m_frames.erase(it);

            m_hasCompletedFrame = true;
            m_lastCompletedSequence = completedSequence;
            m_lastCompletedTimestampUsec = timestamp;
            ++m_completedFrameCount;
            if (keyFrame)
            {
                ++m_completedKeyFrameCount;
            }

            // A later frame may complete before an earlier one when UDP packets
            // are reordered. Discard any older incomplete frame instead of
            // displaying stale video after the newer frame.
            for (auto stale = m_frames.begin(); stale != m_frames.end(); )
            {
                const quint32 delta = stale.key() - m_lastCompletedSequence;
                if (delta == 0 || delta >= 0x80000000u)
                {
                    stale = m_frames.erase(stale);
                }
                else
                {
                    ++stale;
                }
            }

            Q_EMIT accessUnitReceived(accessUnit, timestamp, keyFrame);
        }
    }
}

void WebcamStreamReceiver::discardExpiredFrames()
{
    if (!m_clock.isValid())
    {
        return;
    }

    const qint64 nowMs = m_clock.elapsed();
    for (auto it = m_frames.begin(); it != m_frames.end(); )
    {
        if (nowMs - it->lastUpdateMs > FrameTimeoutMs)
        {
            ++m_expiredFrameCount;
            it = m_frames.erase(it);
        }
        else
        {
            ++it;
        }
    }
}
