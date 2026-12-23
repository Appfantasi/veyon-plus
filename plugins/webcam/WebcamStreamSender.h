#pragma once

#include "WebcamStreamProtocol.h"

#include <QElapsedTimer>
#include <QHostAddress>
#include <QNetworkInterface>
#include <QObject>
#include <QUdpSocket>

class WebcamStreamSender final : public QObject
{
    Q_OBJECT

public:
    explicit WebcamStreamSender(QObject* parent = nullptr);

    bool start(const QHostAddress& groupAddress,
               quint16 port,
               const QUuid& sessionId,
               const QByteArray& authenticationKey,
               const QNetworkInterface& networkInterface = {});
    void stop();
    bool isRunning() const;

    bool sendAccessUnit(const QByteArray& accessUnit, bool keyFrame);

Q_SIGNALS:
    void senderError(const QString& message);
    void datagramSent(qsizetype bytes);
    void accessUnitSent(qsizetype bytes, qsizetype datagrams);

private:
    static constexpr qsizetype MaxFrameSize = 8 * 1024 * 1024;
    static constexpr quint16 MaxPacketsPerFrame = 8192;

    QUdpSocket m_socket;
    QHostAddress m_groupAddress;
    quint16 m_port = 0;
    QUuid m_sessionId;
    QByteArray m_authenticationKey;
    QNetworkInterface m_networkInterface;
    QElapsedTimer m_clock;
    quint32 m_frameSequence = 0;
    bool m_running = false;
};
