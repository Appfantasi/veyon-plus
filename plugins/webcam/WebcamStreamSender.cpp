#include "WebcamStreamSender.h"

#include <QAbstractSocket>

WebcamStreamSender::WebcamStreamSender(QObject* parent) :
    QObject(parent),
    m_socket()
{
}

bool WebcamStreamSender::start(const QHostAddress& groupAddress,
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
        Q_EMIT senderError(tr("Parametri multicast, chiave o identificativo sessione non validi."));
        return false;
    }

    m_groupAddress = groupAddress;
    m_port = port;
    m_sessionId = sessionId;
    m_authenticationKey = authenticationKey;
    m_networkInterface = networkInterface;

    if (m_networkInterface.isValid())
    {
        m_socket.setMulticastInterface(m_networkInterface);
    }

    // Keep multicast traffic on the local network segment.
    m_socket.setSocketOption(QAbstractSocket::MulticastTtlOption, 1);
    m_socket.setSocketOption(QAbstractSocket::MulticastLoopbackOption, 0);

    m_frameSequence = 0;
    m_clock.start();
    m_running = true;
    return true;
}

void WebcamStreamSender::stop()
{
    m_running = false;
    m_clock.invalidate();
    m_groupAddress.clear();
    m_port = 0;
    m_sessionId = QUuid();
    m_authenticationKey.clear();
    m_networkInterface = {};
    m_frameSequence = 0;
}

bool WebcamStreamSender::isRunning() const
{
    return m_running && m_clock.isValid() &&
           !m_groupAddress.isNull() && m_port != 0 &&
           m_authenticationKey.size() == WebcamStreamProtocol::AuthenticationKeySize;
}

bool WebcamStreamSender::sendAccessUnit(const QByteArray& accessUnit, bool keyFrame)
{
    if (!isRunning())
    {
        Q_EMIT senderError(tr("Il trasmettitore webcam non è avviato."));
        return false;
    }

    if (accessUnit.isEmpty() || accessUnit.size() > MaxFrameSize)
    {
        Q_EMIT senderError(tr("Frame video vuoto o superiore al limite di 8 MiB."));
        return false;
    }

    const qsizetype packetCount =
        (accessUnit.size() + WebcamStreamProtocol::MaxPayloadSize - 1) /
        WebcamStreamProtocol::MaxPayloadSize;
    if (packetCount == 0 || packetCount > MaxPacketsPerFrame)
    {
        Q_EMIT senderError(tr("Il frame video richiede un numero eccessivo di datagrammi."));
        return false;
    }

    const auto packets = WebcamStreamProtocol::fragmentAccessUnit(
        accessUnit, m_sessionId, m_frameSequence++,
        static_cast<quint64>(m_clock.nsecsElapsed() / 1000),
        keyFrame, m_authenticationKey);

    if (packets.size() != packetCount)
    {
        Q_EMIT senderError(tr("Impossibile frammentare il frame video."));
        return false;
    }

    for (const QByteArray& datagram : packets)
    {
        const qint64 written = m_socket.writeDatagram(datagram, m_groupAddress, m_port);
        if (written != datagram.size())
        {
            Q_EMIT senderError(tr("Errore di invio multicast UDP: %1").arg(m_socket.errorString()));
            return false;
        }
        Q_EMIT datagramSent(written);
    }

    return true;
}
