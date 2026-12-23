#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>

#include <opus/opus.h>

class WebcamOpusDecoder final : public QObject
{
    Q_OBJECT

public:
    explicit WebcamOpusDecoder(QObject* parent = nullptr);
    ~WebcamOpusDecoder() override;

    bool start(QString* errorMessage = nullptr);
    void stop();
    bool isRunning() const;
    bool decodePacket(const QByteArray& packet);

Q_SIGNALS:
    void pcmDecoded(const QByteArray& pcm);
    void decoderError(const QString& message);

private:
    OpusDecoder* m_decoder = nullptr;
};
