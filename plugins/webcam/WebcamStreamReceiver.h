#pragma once

#include "WebcamStreamProtocol.h"

#include <QElapsedTimer>
#include <QHash>
#include <QHostAddress>
#include <QNetworkInterface>
#include <QObject>
#include <QTimer>
#include <QUdpSocket>

class WebcamStreamReceiver final : public QObject
{
    Q_OBJECT

public:
    explicit WebcamStreamReceiver(QObject* parent = nullptr);

    bool start(const QHostAddress& groupAddress,
               quint16 port,
               const QUuid& sessionId,
               const QByteArray& authenticationKey,
               const QNetworkInterface& networkInterface = {});
    void stop();
    bool isRunning() const;
    QUuid sessionId() const { return m_sessionId; }
    quint64 rawDatagramCount() const { return m_rawDatagramCount; }
    quint64 validDatagramCount() const { return m_validDatagramCount; }
    quint64 rejectedDatagramCount() const { return m_rejectedDatagramCount; }
    quint64 sessionMismatchCount() const { return m_sessionMismatchCount; }
    quint64 expiredFrameCount() const { return m_expiredFrameCount; }
    quint64 completedFrameCount() const { return m_completedFrameCount; }
    quint64 completedKeyFrameCount() const { return m_completedKeyFrameCount; }

Q_SIGNALS:
    void accessUnitReceived(const QByteArray& accessUnit,
                            quint64 timestampUsec,
                            bool keyFrame);
    void receiverError(const QString& message);

private Q_SLOTS:
    void readPendingDatagrams();
    void discardExpiredFrames();

private:
    struct FrameBuffer
    {
        QList<QByteArray> packets;
        quint16 expectedPackets = 0;
        quint16 receivedPackets = 0;
        quint64 timestampUsec = 0;
        quint8 flags = 0;
        qsizetype totalBytes = 0;
        qint64 lastUpdateMs = 0;
    };

    static constexpr qsizetype MaxFrameSize = 8 * 1024 * 1024;
    static constexpr quint16 MaxPacketsPerFrame = 8192;
    static constexpr qsizetype MaxIncompleteFrames = 4;
    static constexpr qint64 FrameTimeoutMs = 250;

    QUdpSocket m_socket;
    QTimer m_expiryTimer;
    QElapsedTimer m_clock;
    QHostAddress m_groupAddress;
    QUuid m_sessionId;
    QByteArray m_authenticationKey;
    QNetworkInterface m_networkInterface;
    QHash<quint32, FrameBuffer> m_frames;
    bool m_hasCompletedFrame = false;
    quint32 m_lastCompletedSequence = 0;
    quint64 m_lastCompletedTimestampUsec = 0;
    quint64 m_rawDatagramCount = 0;
    quint64 m_validDatagramCount = 0;
    quint64 m_rejectedDatagramCount = 0;
    quint64 m_sessionMismatchCount = 0;
    quint64 m_expiredFrameCount = 0;
    quint64 m_completedFrameCount = 0;
    quint64 m_completedKeyFrameCount = 0;
};
