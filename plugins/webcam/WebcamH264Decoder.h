#pragma once

#include <QByteArray>
#include <QImage>
#include <QObject>

struct AVCodecContext;
struct AVFrame;
struct AVPacket;
struct SwsContext;

class WebcamH264Decoder final : public QObject
{
    Q_OBJECT

public:
    explicit WebcamH264Decoder(QObject* parent = nullptr);
    ~WebcamH264Decoder() override;

    bool start(QString* errorMessage = nullptr);
    void stop();
    bool isRunning() const;
    bool decodeAccessUnit(const QByteArray& accessUnit, bool keyFrame);

Q_SIGNALS:
    void frameDecoded(const QImage& image);
    void decoderError(const QString& message);

private:
    bool drainFrames();

    AVCodecContext* m_context = nullptr;
    AVFrame* m_frame = nullptr;
    AVPacket* m_packet = nullptr;
    SwsContext* m_scaler = nullptr;
    bool m_waitingForKeyFrame = true;
};
