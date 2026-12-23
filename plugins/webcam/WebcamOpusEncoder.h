#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>

#include <opus/opus.h>

class WebcamOpusEncoder final : public QObject
{
    Q_OBJECT

public:
    explicit WebcamOpusEncoder(QObject* parent = nullptr);
    ~WebcamOpusEncoder() override;

    bool start(QString* errorMessage = nullptr);
    void stop();
    bool isRunning() const;
    bool encodePcm(const QByteArray& pcm);

Q_SIGNALS:
    void packetEncoded(const QByteArray& packet);
    void encoderError(const QString& message);

private:
    OpusEncoder* m_encoder = nullptr;
};
